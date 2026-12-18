// M6809Processor: the 6809 core on the scheduler, through an address space.
// Reset fetches the vector through the map, a write handler sees the exact
// machine time of its store, a waiting CPU burns its slice, IRQ, FIRQ and NMI
// lines raised by a timer reach it, and its state survives a save state.

#include <Emulate/CPU/M6809Processor.h>
#include <Emulate/Emulate.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <initializer_list>

namespace M6809ProcessorTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Clock;
using Emulate::InterruptLine;
using Emulate::M6809Processor;
using Emulate::Ram;
using Emulate::Scheduler;
using Emulate::Time;
using Emulate::Timer;

namespace
{
constexpr std::uint16_t romBase = 0xF000;

constexpr std::uint8_t ldaImmediate = 0x86;
constexpr std::uint8_t staExtended = 0xB7;
constexpr std::uint8_t ldsImmediate[] = {0x10, 0xCE};
constexpr std::uint8_t cwai = 0x3C;
constexpr std::uint8_t sync = 0x13;
constexpr std::uint8_t braSelf[] = {0x20, 0xFE};
constexpr std::uint8_t rti = 0x3B;

struct Board
{
    Board()
    {
        program.mapRam({0x0000, 0x00FF}, ram.getBytes());
        program.mapWrite({0xE000, 0xE000},
                         [this](std::uint32_t, std::uint8_t value)
                         {
                             portValue = value;
                             portTime = scheduler.getCurrentTime();
                         });
        program.mapRom({romBase, 0xFFFF}, rom);
        scheduler.addProcessor(cpu);
        setVector(0xFFFE, romBase);
    }

    void load(std::uint16_t address, std::initializer_list<std::uint8_t> bytes)
    {
        for (auto byte: bytes)
            rom[static_cast<std::size_t>(address++ - romBase)] = byte;
    }

    void setVector(std::uint16_t vector, std::uint16_t target)
    {
        load(vector,
             {static_cast<std::uint8_t>(target >> 8),
              static_cast<std::uint8_t>(target)});
    }

    std::array<std::uint8_t, 0x1000> rom {};
    Ram ram {"ram", 0x100};
    AddressSpace program {"program", 16};
    Scheduler scheduler;
    M6809Processor cpu {"maincpu", Clock::fromHz(1'000'000), program};

    std::uint8_t portValue = 0;
    Time portTime = Time::never();
};

auto tRunsThroughTheBus =
    test("M6809Processor/resetsAndRunsThroughTheAddressSpace") = []
{
    auto board = Board {};
    board.load(romBase,
               {ldaImmediate,
                0x42,
                staExtended,
                0x00,
                0x10,
                staExtended,
                0xE0,
                0x00,
                braSelf[0],
                braSelf[1]});
    board.cpu.reset();
    check(board.cpu.getRegisters().pc == romBase);

    board.scheduler.runUntil(Time::fromMicroseconds(100));

    check(board.ram[0x10] == 0x42);
    check(board.portValue == 0x42);

    // LDA # (2 cycles) and STA > (5) run before the store the handler sees.
    check(board.portTime == Time::fromMicroseconds(7));
};

auto tCwaiAndIrq = test("M6809Processor/timerRaisedIrqEndsCwai") = []
{
    auto board = Board {};
    board.load(romBase,
               {ldsImmediate[0],
                ldsImmediate[1],
                0x01,
                0x00,
                cwai,
                0xEF,
                braSelf[0],
                braSelf[1]});
    board.load(0xF100, {ldaImmediate, 0x99, staExtended, 0x00, 0x01, rti});
    board.setVector(0xFFF8, 0xF100);
    board.cpu.reset();

    auto irq = InterruptLine {board.scheduler, board.cpu, M6809Processor::irqLine};
    auto timer = Timer {board.scheduler, "irq", [&] { irq.raise(); }};
    timer.start(Time::fromMicroseconds(100));

    board.scheduler.runUntil(Time::fromMicroseconds(99));
    check(board.cpu.getRegisters().waitingForInterrupt);
    check(board.ram[1] == 0x00);
    check(board.cpu.getLocalTime() == Time::fromMicroseconds(99));

    board.scheduler.runUntil(Time::fromMicroseconds(200));
    check(board.ram[1] == 0x99);
};

auto tSyncAndFirq = test("M6809Processor/firqLineEndsSync") = []
{
    auto board = Board {};
    board.load(romBase,
               {ldsImmediate[0],
                ldsImmediate[1],
                0x01,
                0x00,
                0x1C,
                0xBF,
                sync,
                braSelf[0],
                braSelf[1]});
    board.load(0xF100, {ldaImmediate, 0x55, staExtended, 0x00, 0x02, rti});
    board.setVector(0xFFF6, 0xF100);
    board.cpu.reset();

    auto firq = InterruptLine {board.scheduler, board.cpu, M6809Processor::firqLine};
    auto timer = Timer {board.scheduler, "firq", [&] { firq.raise(); }};
    timer.start(Time::fromMicroseconds(50));

    board.scheduler.runUntil(Time::fromMicroseconds(40));
    check(board.cpu.getRegisters().synchronizing);

    // Woken at 50 us: SYNC's 2 cycles, FIRQ's 10 and LDA's 2 before the
    // store, which is complete by 100 us.
    board.scheduler.runUntil(Time::fromMicroseconds(100));
    check(board.ram[2] == 0x55);
};

auto tNmiNeedsS = test("M6809Processor/nmiIsArmedByLoadingS") = []
{
    auto board = Board {};
    board.load(romBase, {braSelf[0], braSelf[1]});
    board.load(0xF010, {ldsImmediate[0], ldsImmediate[1], 0x01, 0x00, 0x20, 0xFE});
    board.load(0xF100, {ldaImmediate, 0x77, staExtended, 0x00, 0x03, rti});
    board.setVector(0xFFFC, 0xF100);
    board.cpu.reset();

    board.cpu.setInputLine(M6809Processor::nmiLine, true);
    board.scheduler.runUntil(Time::fromMicroseconds(20));
    check(board.ram[3] == 0x00);

    // Load S, then a new edge is taken.
    board.cpu.setInputLine(M6809Processor::nmiLine, false);
    board.cpu.getRegisters().pc = 0xF010;
    board.scheduler.runUntil(Time::fromMicroseconds(40));
    board.cpu.setInputLine(M6809Processor::nmiLine, true);
    board.scheduler.runUntil(Time::fromMicroseconds(80));
    check(board.ram[3] == 0x77);
};

auto tSaveState = test("M6809Processor/registersRoundTripThroughMiro") = []
{
    auto board = Board {};
    board.load(romBase, {ldaImmediate, 0x5C, 0x8E, 0x12, 0x34, cwai, 0xFF});
    board.cpu.reset();
    board.scheduler.runUntil(Time::fromMicroseconds(50));

    auto text = Miro::toJSONString(board.cpu);

    auto other = Board {};
    Miro::fromJSONString(other.cpu, text);

    check(other.cpu.getRegisters() == board.cpu.getRegisters());
    check(other.cpu.getTotalCycles() == board.cpu.getTotalCycles());
    check(other.cpu.getRegisters().a == 0x5C);
    check(other.cpu.getRegisters().x == 0x1234);
    check(other.cpu.getRegisters().waitingForInterrupt);
};
} // namespace
} // namespace M6809ProcessorTests
