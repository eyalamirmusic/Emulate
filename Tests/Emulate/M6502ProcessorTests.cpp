// M6502Processor: the 6502 core on the scheduler, through an address space.
// RESET loads the vector, a write handler sees the machine time of its own
// bus cycle, IRQ and NMI lines raised by timers are taken, RDY holds the CPU,
// and the CPU's state survives a save state.

#include <Emulate/CPU/M6502Processor.h>
#include <Emulate/Emulate.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <initializer_list>

namespace M6502ProcessorTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Clock;
using Emulate::InterruptLine;
using Emulate::M6502Processor;
using Emulate::Ram;
using Emulate::Scheduler;
using Emulate::Time;
using Emulate::Timer;

namespace
{
constexpr std::uint8_t ldaImmediate = 0xA9;
constexpr std::uint8_t staAbsolute = 0x8D;
constexpr std::uint8_t jmpAbsolute = 0x4C;
constexpr std::uint8_t cli = 0x58;
constexpr std::uint8_t inx = 0xE8;

constexpr std::uint16_t romStart = 0xFF00;

// RAM at 0000-07FF, a port at 4000, and 256 bytes of ROM at FF00 holding the
// program and the vectors: RESET to FF00, IRQ to FF40, NMI to FF80.
struct Board
{
    Board()
    {
        program.mapRam({0x0000, 0x07FF}, ram.getBytes());
        program.mapRom({romStart, 0xFFFF}, rom);
        program.mapWrite({0x4000, 0x4000},
                         [this](std::uint32_t, std::uint8_t value)
                         {
                             portValue = value;
                             portTime = scheduler.getCurrentTime();
                         });

        setVector(0xFFFA, 0xFF80);
        setVector(0xFFFC, romStart);
        setVector(0xFFFE, 0xFF40);

        scheduler.addProcessor(cpu);
        cpu.reset();
    }

    void setVector(std::uint16_t vector, std::uint16_t target)
    {
        rom[vector - romStart] = static_cast<std::uint8_t>(target);
        rom[vector - romStart + 1] = static_cast<std::uint8_t>(target >> 8);
    }

    // Writes code at `address` followed by a jump to itself.
    void load(std::uint16_t address, std::initializer_list<std::uint8_t> code)
    {
        auto offset = address - romStart;

        for (auto byte: code)
            rom[static_cast<std::size_t>(offset++)] = byte;

        auto loop = static_cast<std::uint16_t>(romStart + offset);
        rom[static_cast<std::size_t>(offset++)] = jmpAbsolute;
        rom[static_cast<std::size_t>(offset++)] = static_cast<std::uint8_t>(loop);
        rom[static_cast<std::size_t>(offset)] = static_cast<std::uint8_t>(loop >> 8);
    }

    std::array<std::uint8_t, 256> rom {};
    Ram ram {"ram", 0x800};
    AddressSpace program {"program", 16};
    Scheduler scheduler;
    M6502Processor cpu {"maincpu", Clock::fromHz(1'000'000), program};

    std::uint8_t portValue = 0;
    Time portTime = Time::never();
};

auto tRunsThroughTheBus = test("M6502Processor/runsFromTheResetVector") = []
{
    auto board = Board {};
    board.load(romStart, {ldaImmediate, 0x42, staAbsolute, 0x00, 0x40});

    board.scheduler.runUntil(Time::fromMicroseconds(100));

    check(board.portValue == 0x42);

    // RESET (7 cycles), LDA (2) and STA's three cycles before its write: the
    // handler runs in cycle 12.
    check(board.portTime == Time::fromMicroseconds(12));
    check(board.cpu.getRegisters().pc == romStart + 5);
    check(board.cpu.getLocalTime() >= Time::fromMicroseconds(100));
};

auto tIrq = test("M6502Processor/timerRaisedIrqIsTaken") = []
{
    auto board = Board {};
    board.load(romStart, {cli});
    board.load(0xFF40, {ldaImmediate, 0x99, staAbsolute, 0x01, 0x00});

    auto irq = InterruptLine {board.scheduler, board.cpu, M6502Processor::irqLine};
    auto timer = Timer {board.scheduler, "irq", [&] { irq.raise(); }};
    timer.start(Time::fromMicroseconds(100));

    board.scheduler.runUntil(Time::fromMicroseconds(99));
    check(board.ram[1] == 0x00);

    board.scheduler.runUntil(Time::fromMicroseconds(200));
    check(board.ram[1] == 0x99);
    check(board.cpu.getRegisters().flag(Emulate::CPU::M6502Flags::interruptDisable));
};

auto tNmi = test("M6502Processor/nmiIsTakenOncePerEdge") = []
{
    auto board = Board {};
    board.load(romStart, {});

    // The NMI handler counts its entries in X and in 0002.
    board.load(0xFF80, {inx, 0x86, 0x02});
    board.rom[0xFF83 - romStart] = 0x40;

    auto nmi = InterruptLine {board.scheduler, board.cpu, M6502Processor::nmiLine};
    auto raise = Timer {board.scheduler, "raise", [&] { nmi.raise(); }};
    raise.start(Time::fromMicroseconds(50));

    board.scheduler.runUntil(Time::fromMicroseconds(300));
    check(board.ram[2] == 1);
};

auto tReady = test("M6502Processor/rdyHoldsTheCpu") = []
{
    auto board = Board {};
    board.load(romStart, {inx, 0x86, 0x03, jmpAbsolute, 0x00, 0xFF});

    board.cpu.setInputLine(M6502Processor::readyLine, true);
    board.scheduler.runUntil(Time::fromMicroseconds(100));
    check(board.cpu.getRegisters().x == 0);
    check(board.cpu.getLocalTime() >= Time::fromMicroseconds(100));

    board.cpu.setInputLine(M6502Processor::readyLine, false);
    board.scheduler.runUntil(Time::fromMicroseconds(200));
    check(board.cpu.getRegisters().x != 0);
};

auto tSaveState = test("M6502Processor/registersRoundTripThroughMiro") = []
{
    auto board = Board {};
    board.load(romStart, {ldaImmediate, 0x5C});
    board.scheduler.runUntil(Time::fromMicroseconds(50));

    auto text = Miro::toJSONString(board.cpu);

    auto other = Board {};
    Miro::fromJSONString(other.cpu, text);

    check(other.cpu.getRegisters() == board.cpu.getRegisters());
    check(other.cpu.getTotalCycles() == board.cpu.getTotalCycles());
    check(other.cpu.getRegisters().a == 0x5C);
};
} // namespace
} // namespace M6502ProcessorTests
