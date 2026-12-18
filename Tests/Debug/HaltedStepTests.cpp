// Stepping a halted processor, the same on all five CPUs: stepping the
// instruction that halts stops as soon as it has halted; a step from halted
// waits for the wake, takes it and stops before the next instruction (the
// interrupt handler's first); with nothing to wake it the step gives up after
// the halted-step limit, still halted, and that limit carries across the end
// of a frame. None of it changes the run.

#include <Emulate/CPU/I8080Processor.h>
#include <Emulate/CPU/M6502Processor.h>
#include <Emulate/CPU/M68000Processor.h>
#include <Emulate/CPU/M6809Processor.h>
#include <Emulate/CPU/Z80Processor.h>
#include <Emulate/Emulate.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/Format.h>

#include <cstdint>
#include <initializer_list>
#include <source_location>
#include <string_view>
#include <type_traits>

namespace HaltedStepTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Clock;
using Emulate::Debugger;
using Emulate::Time;

namespace
{
constexpr auto cpuClock = Clock::fromHz(1'000'000);
constexpr auto wakeTime = Time::fromMilliseconds(5);

// How a CPU halts and what waking it does.
struct Scenario
{
    // The instruction that halts it, or for a 6502 the one before which RDY
    // is pulled low.
    std::uint32_t haltAt = 0;

    // Where a step from halted stops once woken.
    std::uint32_t wokenAt = 0;

    // The input line that wakes it, and the level that does.
    int wakeLine = 0;
    bool wakeLevel = true;

    // False for a 6502, which has no halting instruction: it idles with RDY
    // held low.
    bool haltsByInstruction = true;
};

template <typename Cpu>
Cpu makeCpu(AddressSpace& program, AddressSpace& io)
{
    if constexpr (std::is_constructible_v<Cpu,
                                          std::string_view,
                                          Clock,
                                          AddressSpace&,
                                          AddressSpace&>)
        return Cpu {"cpu", cpuClock, program, io};
    else
        return Cpu {"cpu", cpuClock, program};
}

// One CPU over 64K of RAM, and a timer that drives its wake line at 5 ms.
template <typename Cpu>
class HaltRig : public Emulate::Machine
{
public:
    explicit HaltRig(const Scenario& scenarioToUse)
        : Machine(makeInfo())
        , scenario(scenarioToUse)
    {
        space.mapRam({0x0000, 0xFFFF}, ram.getBytes());
        addProcessor(cpu);
        addDevice(ram);
    }

    void load(int address, std::initializer_list<std::uint8_t> bytes)
    {
        for (auto byte: bytes)
            ram[address++] = byte;
    }

    // Once the program is loaded: the 6809 reads its reset vector here.
    void start(bool shouldWake)
    {
        cpu.reset();

        if (shouldWake)
            wake.startAt(wakeTime);
    }

    Time now() { return getScheduler().getCurrentTime(); }

    Scenario scenario;
    Emulate::Ram ram {"ram", 0x10000};
    AddressSpace space {"program", 16};
    AddressSpace io {"io", 8};
    Cpu cpu = makeCpu<Cpu>(space, io);
    Emulate::Timer wake {getScheduler(),
                         "wake",
                         [this]
                         { cpu.setInputLine(scenario.wakeLine, scenario.wakeLevel); }};

private:
    static Emulate::MachineInfo makeInfo()
    {
        auto info = Emulate::MachineInfo {};
        info.name = "halt";
        info.width = 4;
        info.height = 4;
        return info;
    }
};

// 8080 and Z80: EI; HALT. The interrupt is RST 38h, whose handler spins.
template <typename Cpu>
void loadIntel(HaltRig<Cpu>& rig)
{
    rig.load(0x0000, {0xFB, 0x76});
    rig.load(0x0038, {0xC3, 0x38, 0x00});
}

// 6809: LDS #8000h, then CWAI #EFh (or SYNC with IRQ masked), then BRA *.
// IRQ's handler at 2000h spins too.
void load6809(HaltRig<Emulate::M6809Processor>& rig, std::uint8_t haltOpcode)
{
    rig.load(0x1000, {0x10, 0xCE, 0x80, 0x00});

    if (haltOpcode == 0x3C)
        rig.load(0x1004, {0x3C, 0xEF, 0x20, 0xFE});
    else
        rig.load(0x1004, {haltOpcode, 0x20, 0xFE});

    rig.load(0x2000, {0x20, 0xFE});
    rig.load(0xFFF8, {0x20, 0x00});
    rig.load(0xFFFE, {0x10, 0x00});
}

// 6502: NOP; NOP; JMP 1000h.
void load6502(HaltRig<Emulate::M6502Processor>& rig)
{
    rig.load(0x1000, {0xEA, 0xEA, 0x4C, 0x00, 0x10});
    rig.load(0xFFFC, {0x00, 0x10});
}

// 68000: reset to 1000h, STOP #2000h (interrupts unmasked), then BRA *.
// The level 4 autovector's handler at 2000h spins too.
void load68000(HaltRig<Emulate::M68000Processor>& rig)
{
    rig.load(0x0000, {0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x10, 0x00});
    rig.load(0x0070, {0x00, 0x00, 0x20, 0x00});
    rig.load(0x1000, {0x4E, 0x72, 0x20, 0x00, 0x60, 0xFE});
    rig.load(0x2000, {0x60, 0xFE});
}

// Runs to the halting instruction and halts the CPU there, stepping the
// instruction for those that halt by one. Returns where it sits halted.
template <typename Cpu>
std::uint32_t halt(HaltRig<Cpu>& rig, Debugger& debugger, std::source_location location)
{
    auto& scenario = rig.scenario;

    debugger.addBreakpoint(rig.cpu, scenario.haltAt);
    check(!debugger.runFrame(), "reaches the halt", location);
    check(rig.cpu.getProgramCounter() == scenario.haltAt, "stops at it", location);
    debugger.removeBreakpoint(rig.cpu, scenario.haltAt);

    if (!scenario.haltsByInstruction)
    {
        rig.cpu.setInputLine(scenario.wakeLine, !scenario.wakeLevel);
        return rig.cpu.getProgramCounter();
    }

    // Stepping the halting instruction stops as soon as it has halted.
    auto before = rig.now();
    debugger.step(rig.cpu);
    check(!debugger.runFrame(), "stepping the halt stops", location);
    check(debugger.isStopped() && !debugger.isStepping(), "step done", location);
    check(rig.now() - before < Time::fromMicroseconds(30),
          "stops right after halting",
          location);

    return rig.cpu.getProgramCounter();
}

// A step from halted waits for the wake, then stops in the handler.
template <typename Cpu>
void checkStepWakes(const Scenario& scenario,
                    void (*load)(HaltRig<Cpu>&),
                    std::source_location location = std::source_location::current())
{
    auto rig = HaltRig<Cpu> {scenario};
    load(rig);
    rig.start(false);

    auto debugger = Debugger {rig};
    halt(rig, debugger, location);

    // Armed while stopped: the paused slice still ends at the wake.
    rig.wake.startAt(wakeTime);
    debugger.step(rig.cpu);

    check(!debugger.runFrame(), "the step stops", location);
    check(debugger.getStoppedProcessor() == &rig.cpu, "on the CPU", location);
    check(rig.cpu.getProgramCounter() == scenario.wokenAt,
          eacp::Strings::format("woken at {:x}", rig.cpu.getProgramCounter()),
          location);
    check(rig.now() >= wakeTime && rig.now() - wakeTime < Time::fromMicroseconds(50),
          "stops at the wake",
          location);
    check(rig.getFrameNumber() == 0, "in the same frame", location);
}

// With nothing to wake it, a step gives up after the limit, still halted.
template <typename Cpu>
void checkStepGivesUp(const Scenario& scenario,
                      void (*load)(HaltRig<Cpu>&),
                      std::source_location location = std::source_location::current())
{
    auto rig = HaltRig<Cpu> {scenario};
    load(rig);
    rig.start(false);

    auto debugger = Debugger {rig};
    check(debugger.getHaltedStepLimit() == rig.getInfo().frameRate.timeOf(1),
          "a frame by default",
          location);

    auto haltedAt = halt(rig, debugger, location);
    auto limit = Time::fromMilliseconds(2);
    debugger.setHaltedStepLimit(limit);

    for (auto i = 0; i < 2; ++i)
    {
        auto before = rig.now();
        debugger.step(rig.cpu);

        check(!debugger.runFrame(), "the step stops", location);
        check(debugger.isStopped() && !debugger.isStepping(), "step done", location);
        check(rig.cpu.getProgramCounter() == haltedAt, "still halted", location);

        auto waited = rig.now() - before;
        check(waited >= limit && waited - limit < Time::fromMicroseconds(10),
              "after the limit",
              location);
    }

    // A frame's wait runs past the frame's end: the frame finishes with the
    // step still armed, and the next runFrame() finishes the step.
    debugger.setHaltedStepLimit(rig.getInfo().frameRate.timeOf(1));
    auto before = rig.now();
    debugger.step(rig.cpu);

    check(debugger.runFrame(), "the frame ends first", location);
    check(debugger.isStepping() && !debugger.isStopped(), "still stepping", location);
    check(!debugger.runFrame(), "then the step stops", location);
    check(rig.now() - before >= debugger.getHaltedStepLimit(), "a frame on", location);
    check(rig.getFrameNumber() == 1, "in the next frame", location);
}

// Halting, steps that give up and a step to the wake leave the run as it was.
template <typename Cpu>
void checkStepsChangeNothing(const Scenario& scenario,
                             void (*load)(HaltRig<Cpu>&),
                             std::source_location location =
                                 std::source_location::current())
{
    auto plain = HaltRig<Cpu> {scenario};
    auto watched = HaltRig<Cpu> {scenario};

    for (auto* rig: {&plain, &watched})
    {
        load(*rig);
        rig->start(true);
    }

    auto debugger = Debugger {watched};
    halt(watched, debugger, location);

    debugger.setHaltedStepLimit(Time::fromMilliseconds(1));

    for (auto i = 0; i < 2; ++i)
    {
        debugger.step(watched.cpu);
        debugger.runFrame();
    }

    debugger.setHaltedStepLimit(Time::fromMilliseconds(10));
    debugger.step(watched.cpu);
    check(!debugger.runFrame(), "the step stops", location);
    check(watched.cpu.getProgramCounter() == scenario.wokenAt, "woken", location);

    while (!debugger.runFrame())
    {
    }

    for (auto frame = 0; frame < 2; ++frame)
    {
        plain.runFrame();
        debugger.runFrame();
    }

    plain.runFrame();
    check(plain.getFrameNumber() == watched.getFrameNumber(), "frames", location);
    check(plain.saveState() == watched.saveState(), "same state", location);
}

constexpr auto i8080 = Scenario {.haltAt = 0x0001,
                                 .wokenAt = 0x0038,
                                 .wakeLine = Emulate::I8080Processor::interruptLine};

constexpr auto z80 = Scenario {.haltAt = 0x0001,
                               .wokenAt = 0x0038,
                               .wakeLine = Emulate::Z80Processor::interruptLine};

constexpr auto m6809Cwai = Scenario {
    .haltAt = 0x1004, .wokenAt = 0x2000, .wakeLine = Emulate::M6809Processor::irqLine};

// IRQ is masked: SYNC ends without taking it, at the next instruction.
constexpr auto m6809Sync = Scenario {
    .haltAt = 0x1004, .wokenAt = 0x1005, .wakeLine = Emulate::M6809Processor::irqLine};

// RDY low halts it from 1001h; raising it lets that NOP run.
constexpr auto m6502Ready = Scenario {.haltAt = 0x1001,
                                      .wokenAt = 0x1002,
                                      .wakeLine = Emulate::M6502Processor::readyLine,
                                      .wakeLevel = false,
                                      .haltsByInstruction = false};

constexpr auto m68000Stop =
    Scenario {.haltAt = 0x1000,
              .wokenAt = 0x2000,
              .wakeLine = Emulate::M68000Processor::interruptLine(4)};

void loadCwai(HaltRig<Emulate::M6809Processor>& rig)
{
    load6809(rig, 0x3C);
}

void loadSync(HaltRig<Emulate::M6809Processor>& rig)
{
    load6809(rig, 0x13);
}

auto tI8080 = test("HaltedStep/i8080Hlt") = []
{
    checkStepWakes<Emulate::I8080Processor>(i8080, loadIntel);
    checkStepGivesUp<Emulate::I8080Processor>(i8080, loadIntel);
    checkStepsChangeNothing<Emulate::I8080Processor>(i8080, loadIntel);
};

auto tZ80 = test("HaltedStep/z80Halt") = []
{
    checkStepWakes<Emulate::Z80Processor>(z80, loadIntel);
    checkStepGivesUp<Emulate::Z80Processor>(z80, loadIntel);
    checkStepsChangeNothing<Emulate::Z80Processor>(z80, loadIntel);
};

auto tM6809Cwai = test("HaltedStep/m6809Cwai") = []
{
    checkStepWakes<Emulate::M6809Processor>(m6809Cwai, loadCwai);
    checkStepGivesUp<Emulate::M6809Processor>(m6809Cwai, loadCwai);
    checkStepsChangeNothing<Emulate::M6809Processor>(m6809Cwai, loadCwai);
};

auto tM6809Sync = test("HaltedStep/m6809Sync") = []
{
    checkStepWakes<Emulate::M6809Processor>(m6809Sync, loadSync);
    checkStepGivesUp<Emulate::M6809Processor>(m6809Sync, loadSync);
    checkStepsChangeNothing<Emulate::M6809Processor>(m6809Sync, loadSync);
};

auto tM68000 = test("HaltedStep/m68000Stop") = []
{
    checkStepWakes<Emulate::M68000Processor>(m68000Stop, load68000);
    checkStepGivesUp<Emulate::M68000Processor>(m68000Stop, load68000);
    checkStepsChangeNothing<Emulate::M68000Processor>(m68000Stop, load68000);
};

// The 6502 cannot halt itself, so a run without the debugger has no RDY to
// match: only the step's stops are checked.
auto tM6502 = test("HaltedStep/m6502ReadyLow") = []
{
    checkStepWakes<Emulate::M6502Processor>(m6502Ready, load6502);
    checkStepGivesUp<Emulate::M6502Processor>(m6502Ready, load6502);
};
} // namespace
} // namespace HaltedStepTests
