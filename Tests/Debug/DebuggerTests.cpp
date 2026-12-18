// Debugger: breakpoints stop the machine before the instruction at their
// address, part way into a frame, and the next runFrame() carries on from
// there; a step runs exactly one instruction; run-to stops once at its
// address. With nothing to watch the processors run with no monitor, and a
// run that stops at breakpoints ends in exactly the state of one that never
// stopped.

#include <Emulate/CPU/I8080Processor.h>
#include <Emulate/Emulate.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>

namespace DebuggerTests
{
using namespace nano;
using Emulate::Clock;
using Emulate::Debugger;

namespace
{
// An 8080 counting in a loop, storing the count, with a timer that writes a
// marker into RAM every millisecond so the timing of slices shows in the
// state too:
//
//   0000  MVI A,00h      3E 00
//   0002  INR A          3C        <- loop
//   0003  STA 8000h      32 00 80
//   0006  JMP 0002h      C3 02 00
class LoopMachine : public Emulate::Machine
{
public:
    static constexpr std::uint32_t loop = 0x0002;
    static constexpr std::uint32_t store = 0x0003;
    static constexpr std::uint32_t jump = 0x0006;

    LoopMachine()
        : Machine(makeInfo())
    {
        auto program = std::array<std::uint8_t, 9> {
            0x3E, 0x00, 0x3C, 0x32, 0x00, 0x80, 0xC3, 0x02, 0x00};

        for (auto i = 0; i < static_cast<int>(program.size()); ++i)
            ram[i] = program[static_cast<std::size_t>(i)];

        space.mapRam({0x0000, 0xFFFF}, ram.getBytes());

        addProcessor(cpu);
        addDevice(ram);

        tick.startPeriodic(Emulate::Time::fromMicroseconds(1000),
                           Emulate::Time::fromMicroseconds(1000));
    }

    std::uint8_t count() const { return ram[0x8000]; }

    Emulate::Ram ram {"ram", 0x10000};
    Emulate::AddressSpace space {"program", 16};
    Emulate::AddressSpace io {"io", 8};
    Emulate::I8080Processor cpu {"cpu", Clock::fromHz(2'000'000), space, io};
    Emulate::Timer tick {getScheduler(),
                         "tick",
                         [this]
                         {
                             ram[0x9000] = static_cast<std::uint8_t>(
                                 ram[0x9000] + ram[0x8000]);
                         }};

private:
    static Emulate::MachineInfo makeInfo()
    {
        auto info = Emulate::MachineInfo {};
        info.name = "loop";
        info.width = 4;
        info.height = 4;
        return info;
    }
};

auto tNoMonitor = test("Debugger/watchesNothingWithoutBreakpoints") = []
{
    auto machine = LoopMachine {};
    auto debugger = Debugger {machine};

    check(machine.cpu.getMonitor() == nullptr);
    check(debugger.runFrame());
    check(!debugger.isStopped());

    debugger.addBreakpoint(machine.cpu, LoopMachine::store);
    check(machine.cpu.getMonitor() == &debugger);

    debugger.removeBreakpoint(machine.cpu, LoopMachine::store);
    check(machine.cpu.getMonitor() == nullptr);
};

auto tSameFrames = test("Debugger/attachedWithoutBreakpointsChangesNothing") = []
{
    auto plain = LoopMachine {};
    auto watched = LoopMachine {};
    auto debugger = Debugger {watched};

    for (auto frame = 0; frame < 5; ++frame)
    {
        plain.runFrame();
        check(debugger.runFrame());
    }

    check(plain.saveState() == watched.saveState());
};

auto tBreakpoint = test("Debugger/breakpointStopsBeforeItsInstruction") = []
{
    auto machine = LoopMachine {};
    auto debugger = Debugger {machine};
    debugger.addBreakpoint(machine.cpu, LoopMachine::store);

    check(!debugger.runFrame());
    check(debugger.isStopped());
    check(debugger.isMidFrame());
    check(debugger.getStoppedProcessor() == &machine.cpu);
    check(debugger.getStoppedAddress() == LoopMachine::store);
    check(machine.cpu.getProgramCounter() == LoopMachine::store);
    check(machine.cpu.getRegisters().a == 1);
    check(machine.count() == 0);
    check(machine.getFrameNumber() == 0);

    // Carrying on runs the stopped instruction, then stops at the next pass.
    check(!debugger.runFrame());
    check(machine.cpu.getProgramCounter() == LoopMachine::store);
    check(machine.cpu.getRegisters().a == 2);
    check(machine.count() == 1);
};

auto tStep = test("Debugger/stepRunsOneInstruction") = []
{
    auto machine = LoopMachine {};
    auto debugger = Debugger {machine};
    debugger.addBreakpoint(machine.cpu, LoopMachine::store);
    debugger.runFrame();

    debugger.step(machine.cpu);
    check(!debugger.runFrame());
    check(debugger.getStoppedAddress() == LoopMachine::jump);
    check(machine.cpu.getProgramCounter() == LoopMachine::jump);
    check(machine.count() == 1);

    debugger.step(machine.cpu);
    check(!debugger.runFrame());
    check(machine.cpu.getProgramCounter() == LoopMachine::loop);

    // A step over a breakpoint runs it.
    debugger.step(machine.cpu);
    debugger.runFrame();
    debugger.step(machine.cpu);
    check(!debugger.runFrame());
    check(machine.cpu.getProgramCounter() == LoopMachine::jump);
    check(machine.count() == 2);
};

auto tRunTo = test("Debugger/runToStopsOnceAtItsAddress") = []
{
    auto machine = LoopMachine {};
    auto debugger = Debugger {machine};

    debugger.runTo(machine.cpu, LoopMachine::jump);
    check(!debugger.runFrame());
    check(machine.cpu.getProgramCounter() == LoopMachine::jump);
    check(machine.count() == 1);

    // Disarmed by the stop: the rest of the frame runs.
    check(debugger.runFrame());
    check(!debugger.isStopped());
    check(machine.cpu.getMonitor() == nullptr);
    check(machine.getFrameNumber() == 1);
};

auto tDeterministic = test("Debugger/stoppingChangesNoResult") = []
{
    auto plain = LoopMachine {};
    auto watched = LoopMachine {};
    auto debugger = Debugger {watched};

    // Stop at a few hundred passes, then clear and run on.
    debugger.addBreakpoint(watched.cpu, LoopMachine::jump);

    auto stops = 0;

    for (auto frame = 0; frame < 3; ++frame)
    {
        plain.runFrame();

        while (!debugger.runFrame())
            ++stops;
    }

    debugger.clearBreakpoints();

    for (auto frame = 0; frame < 3; ++frame)
    {
        plain.runFrame();
        debugger.runFrame();
    }

    check(stops > 100);
    check(plain.saveState() == watched.saveState());
    check(plain.getFrame().picture.hash() == watched.getFrame().picture.hash());
};

auto tRunFrameRunsThrough = test("Debugger/machineRunFrameRunsThroughBreaks") = []
{
    auto plain = LoopMachine {};
    auto watched = LoopMachine {};
    auto debugger = Debugger {watched};
    debugger.addBreakpoint(watched.cpu, LoopMachine::loop);

    plain.runFrame();
    watched.runFrame();

    check(watched.getFrameNumber() == 1);
    check(plain.saveState() == watched.saveState());
};
} // namespace
} // namespace DebuggerTests
