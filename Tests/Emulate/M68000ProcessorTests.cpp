// M68000Processor: the 68000 core on the scheduler, through a 24-bit address
// space. Reset fetches the vectors through the map, a word handler sees the
// exact machine time of its store and the lanes written, a stopped CPU burns
// its slice until an interrupt wakes it, the interrupt lines go through a
// priority encoder with the mask and the level 7 edge, acknowledge answers
// vectored, autovectored or spurious, the RESET instruction reaches the
// board, HALT and RESET hold the CPU, and its state survives a save state.

#include <Emulate/CPU/M68000Processor.h>
#include <Emulate/Emulate.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <initializer_list>

namespace M68000ProcessorTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Clock;
using Emulate::InterruptLine;
using Emulate::M68000Processor;
using Emulate::Ram;
using Emulate::Scheduler;
using Emulate::Time;
using Emulate::Timer;

namespace
{
constexpr std::uint32_t start = 0x000400;
constexpr std::uint32_t ramBase = 0xFF0000;

// Each autovector's handler: 0x600 + level * 0x10.
constexpr std::uint32_t autovectorHandler(int level)
{
    return 0x600 + static_cast<std::uint32_t>(level) * 0x10;
}

constexpr std::uint16_t nop = 0x4E71;
constexpr std::uint16_t braSelf = 0x60FE;
constexpr std::uint16_t rte = 0x4E73;
constexpr std::uint16_t stop = 0x4E72;
constexpr std::uint16_t moveToSr = 0x46FC;

struct Board
{
    Board()
    {
        program.mapRom({0x000000, 0x00FFFF}, rom);
        program.mapRam({ramBase, 0xFFFFFF}, ram.getBytes());
        program.mapWrite16({0x800000, 0x800001},
                           [this](std::uint32_t, std::uint16_t value, std::uint16_t lanes)
                           {
                               portValue = value;
                               portLanes = lanes;
                               portTime = scheduler.getCurrentTime();
                           });
        scheduler.addProcessor(cpu);

        setLong(0, 0x00FFFF00);
        setLong(4, start);

        // Every autovector's handler stores its level at ramBase and stops
        // with everything below 7 masked.
        for (auto level = 1; level <= 7; ++level)
        {
            setLong(static_cast<std::uint32_t>(24 + level) * 4, autovectorHandler(level));
            load(autovectorHandler(level),
                 {0x33FC,
                  static_cast<std::uint16_t>(level),
                  0x00FF,
                  0x0000,
                  stop,
                  0x2700});
        }
    }

    void load(std::uint32_t address, std::initializer_list<std::uint16_t> words)
    {
        for (auto word: words)
        {
            rom[address++] = static_cast<std::uint8_t>(word >> 8);
            rom[address++] = static_cast<std::uint8_t>(word);
        }
    }

    void setLong(std::uint32_t address, std::uint32_t value)
    {
        load(address,
             {static_cast<std::uint16_t>(value >> 16), static_cast<std::uint16_t>(value)});
    }

    std::uint16_t ramWord(int offset) const
    {
        return static_cast<std::uint16_t>((ram[offset] << 8) | ram[offset + 1]);
    }

    void runFor(Time time) { scheduler.runUntil(scheduler.getCurrentTime() + time); }

    std::array<std::uint8_t, 0x10000> rom {};
    Ram ram {"ram", 0x10000};
    AddressSpace program {"program", 24};
    Scheduler scheduler;
    M68000Processor cpu {"maincpu", Clock::fromHz(8'000'000), program};

    std::uint16_t portValue = 0;
    std::uint16_t portLanes = 0;
    Time portTime = Time::never();
};

auto tRunsThroughTheBus =
    test("M68000Processor/resetsAndRunsThroughTheAddressSpace") = []
{
    auto board = Board {};
    board.load(start,
               {0x303C, 0x1234,          // MOVE.W #$1234,D0
                0x33C0, 0x0080, 0x0000,  // MOVE.W D0,($800000).L
                0x33C0, 0x00FF, 0x0010,  // MOVE.W D0,($FF0010).L
                braSelf});
    board.cpu.reset();
    check(board.cpu.getRegisters().pc == start);
    check(board.cpu.getRegisters().a[7] == 0x00FFFF00);

    board.scheduler.runUntil(Time::fromMicroseconds(100));

    check(board.ramWord(0x10) == 0x1234);
    check(board.portValue == 0x1234);
    check(board.portLanes == Emulate::ByteLanes::both);

    // MOVE.W # (8 cycles at 8 MHz) runs before the store the handler sees.
    check(board.portTime == Time::fromMicroseconds(1));
};

auto tByteLanes = test("M68000Processor/byteStoreReachesOneLane") = []
{
    auto board = Board {};
    board.load(start,
               {0x103C, 0x00AB,          // MOVE.B #$AB,D0
                0x13C0, 0x0080, 0x0001,  // MOVE.B D0,($800001).L
                braSelf});
    board.cpu.reset();
    board.scheduler.runUntil(Time::fromMicroseconds(20));

    check(board.portLanes == Emulate::ByteLanes::lower);
    check((board.portValue & 0xFF) == 0xAB);
};

auto tStopAndInterrupt = test("M68000Processor/timerRaisedInterruptEndsStop") = []
{
    auto board = Board {};
    board.load(start, {stop, 0x2000, braSelf});
    board.cpu.reset();

    auto irq = InterruptLine {
        board.scheduler, board.cpu, M68000Processor::interruptLine(3)};
    auto timer = Timer {board.scheduler, "irq", [&] { irq.raise(); }};
    timer.start(Time::fromMicroseconds(100));

    board.scheduler.runUntil(Time::fromMicroseconds(99));
    check(board.cpu.isStopped());
    check(board.ramWord(0) == 0);
    check(board.cpu.getLocalTime() == Time::fromMicroseconds(99));

    board.scheduler.runUntil(Time::fromMicroseconds(200));
    check(board.ramWord(0) == 3);
};

auto tMasking = test("M68000Processor/maskHoldsLowerLevels") = []
{
    auto board = Board {};
    board.load(start, {moveToSr, 0x2300, braSelf});
    board.cpu.reset();
    board.runFor(Time::fromMicroseconds(10));

    board.cpu.setInputLine(M68000Processor::interruptLine(3), true);
    board.runFor(Time::fromMicroseconds(50));
    check(board.ramWord(0) == 0);
    check(board.cpu.getRegisters().pc == start + 4);

    board.cpu.setInputLine(M68000Processor::interruptLine(4), true);
    board.runFor(Time::fromMicroseconds(50));
    check(board.ramWord(0) == 4);
};

auto tPriority = test("M68000Processor/highestHeldLevelWins") = []
{
    auto board = Board {};
    board.load(start, {moveToSr, 0x2000, braSelf});
    board.cpu.reset();

    board.cpu.setInputLine(M68000Processor::interruptLine(2), true);
    board.cpu.setInputLine(M68000Processor::interruptLine(5), true);
    board.cpu.setInputLine(M68000Processor::interruptLine(1), true);
    check(board.cpu.getInterruptLevel() == 5);

    board.runFor(Time::fromMicroseconds(50));
    check(board.ramWord(0) == 5);

    board.cpu.setInputLine(M68000Processor::interruptLine(5), false);
    check(board.cpu.getInterruptLevel() == 2);
    board.cpu.setInputLine(M68000Processor::interruptLine(2), false);
    check(board.cpu.getInterruptLevel() == 1);
    board.cpu.setInputLine(M68000Processor::interruptLine(1), false);
    check(board.cpu.getInterruptLevel() == 0);
};

auto tLevel7Edge = test("M68000Processor/level7IsTakenOncePerRise") = []
{
    auto board = Board {};
    board.load(start, {stop, 0x2700, braSelf});

    // Level 7 counts in ram[2] and returns.
    board.load(autovectorHandler(7), {0x5279, 0x00FF, 0x0002, rte});
    board.cpu.reset();
    board.runFor(Time::fromMicroseconds(10));
    check(board.cpu.isStopped());

    board.cpu.setInputLine(M68000Processor::interruptLine(7), true);
    board.runFor(Time::fromMicroseconds(100));
    check(board.ramWord(2) == 1);
    check(board.cpu.getRegisters().pc == start + 4);

    board.cpu.setInputLine(M68000Processor::interruptLine(7), false);
    board.runFor(Time::fromMicroseconds(10));
    board.cpu.setInputLine(M68000Processor::interruptLine(7), true);
    board.runFor(Time::fromMicroseconds(100));
    check(board.ramWord(2) == 2);

    // A lower level held under 7 does not make another edge.
    board.cpu.setInputLine(M68000Processor::interruptLine(4), true);
    board.cpu.setInputLine(M68000Processor::interruptLine(4), false);
    board.runFor(Time::fromMicroseconds(100));
    check(board.ramWord(2) == 2);
};

auto tAcknowledge = test("M68000Processor/acknowledgeVectorsOrAutovectors") = []
{
    auto board = Board {};
    board.load(start, {moveToSr, 0x2000, braSelf});

    // Vector 64 stores 0x40; the spurious vector (24) stores 0x18.
    board.setLong(64 * 4, 0x000700);
    board.load(0x000700, {0x33FC, 0x0040, 0x00FF, 0x0000, stop, 0x2700});
    board.setLong(24 * 4, 0x000720);
    board.load(0x000720, {0x33FC, 0x0018, 0x00FF, 0x0000, stop, 0x2700});

    auto acknowledged = 0;
    board.cpu.setAcknowledgeHandler(
        [&](int level)
        {
            acknowledged = level;

            if (level == 4)
                return 64;

            if (level == 1)
                return Emulate::CPU::M68000Acknowledge::spurious;

            return Emulate::CPU::M68000Acknowledge::autovector;
        });

    auto run = [&](int level)
    {
        board.cpu.reset();
        board.ram.fill(0);
        board.cpu.setInputLine(M68000Processor::interruptLine(level), true);
        board.runFor(Time::fromMicroseconds(50));
        board.cpu.setInputLine(M68000Processor::interruptLine(level), false);
        return board.ramWord(0);
    };

    check(run(4) == 0x40);
    check(acknowledged == 4);
    check(run(1) == 0x18);
    check(run(6) == 6);
    check(acknowledged == 6);
};

auto tResetInstruction = test("M68000Processor/resetInstructionResetsTheBoard") = []
{
    auto board = Board {};
    board.load(start, {0x4E70, nop, braSelf});

    auto resets = 0;
    board.cpu.setResetHandler([&] { ++resets; });
    board.cpu.reset();
    board.runFor(Time::fromMicroseconds(50));

    check(resets == 1);
    check(board.cpu.getRegisters().pc == start + 4);
};

auto tHaltAndResetLines = test("M68000Processor/haltAndResetLinesHoldTheCpu") = []
{
    auto board = Board {};
    board.load(start, {0x5280, braSelf}); // ADDQ.L #1,D0
    board.load(start + 0x100, {0x5281, braSelf}); // ADDQ.L #1,D1
    board.cpu.reset();

    board.cpu.setInputLine(M68000Processor::haltLine, true);
    board.runFor(Time::fromMicroseconds(50));
    check(board.cpu.getRegisters().d[0] == 0);
    check(board.cpu.getLocalTime() == Time::fromMicroseconds(50));

    board.cpu.setInputLine(M68000Processor::haltLine, false);
    board.runFor(Time::fromMicroseconds(10));
    check(board.cpu.getRegisters().d[0] == 1);

    // Held in reset nothing runs; released, it starts from the vectors.
    board.cpu.getRegisters().pc = start + 0x100;
    board.cpu.setInputLine(M68000Processor::resetLine, true);
    board.runFor(Time::fromMicroseconds(50));
    check(board.cpu.getRegisters().d[1] == 0);

    board.cpu.setInputLine(M68000Processor::resetLine, false);
    check(board.cpu.getRegisters().pc == start);
};

auto tSaveState = test("M68000Processor/stateRoundTripsThroughMiro") = []
{
    auto load = [](Board& board)
    {
        board.load(start,
                   {0x203C, 0x1234, 0x5678, // MOVE.L #$12345678,D0
                    0x207C, 0x00FF, 0x0100, // MOVEA.L #$00FF0100,A0
                    0x4E60,                 // MOVE A0,USP
                    stop, 0x2200,
                    braSelf});
        board.cpu.reset();
    };

    auto board = Board {};
    load(board);
    board.cpu.setInputLine(M68000Processor::interruptLine(2), true);
    board.scheduler.runUntil(Time::fromMicroseconds(50));
    check(board.cpu.isStopped());

    auto text = Miro::toJSONString(board.cpu);

    auto other = Board {};
    load(other);
    Miro::fromJSONString(other.cpu, text);

    check(other.cpu.getRegisters() == board.cpu.getRegisters());
    check(other.cpu.getTotalCycles() == board.cpu.getTotalCycles());
    check(other.cpu.getRegisters().d[0] == 0x12345678);
    check(other.cpu.getRegisters().usp() == 0x00FF0100);
    check(other.cpu.isStopped());
    check(other.cpu.getInterruptLevel() == 2);

    // Both carry on the same way: level 3 wakes each from STOP. The restored
    // CPU's clock is already at 50 us, so both run to the same time.
    for (auto* each: {&board, &other})
    {
        each->cpu.setInputLine(M68000Processor::interruptLine(3), true);
        each->scheduler.runUntil(Time::fromMicroseconds(100));
    }

    check(board.ramWord(0) == 3 && other.ramWord(0) == 3);
    check(other.cpu.getRegisters() == board.cpu.getRegisters());
};
} // namespace
} // namespace M68000ProcessorTests
