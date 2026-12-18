// I8080Processor: the 8080 core on the scheduler, through address spaces.
// Memory and port accesses land in the mapped RAM and handlers, a port handler
// sees the exact machine time of its OUT, HLT burns the slice, an interrupt
// line raised by a timer wakes it, and the CPU's state survives a save state.

#include <Emulate/CPU/I8080Processor.h>
#include <Emulate/Emulate.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>

namespace I8080ProcessorTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Clock;
using Emulate::I8080Processor;
using Emulate::InterruptLine;
using Emulate::Ram;
using Emulate::Scheduler;
using Emulate::Time;
using Emulate::Timer;

namespace
{
constexpr std::uint8_t mviA = 0x3E;
constexpr std::uint8_t sta = 0x32;
constexpr std::uint8_t out = 0xD3;
constexpr std::uint8_t hlt = 0x76;
constexpr std::uint8_t ei = 0xFB;

struct Board
{
    Board()
    {
        program.mapRom({0x0000, 0x00FF}, rom);
        program.mapRam({0x2000, 0x20FF}, ram.getBytes());
        io.mapWrite({0x10, 0x10},
                    [this](std::uint32_t, std::uint8_t value)
                    {
                        outValue = value;
                        outTime = scheduler.getCurrentTime();
                    });
        scheduler.addProcessor(cpu);
    }

    std::array<std::uint8_t, 256> rom {};
    Ram ram {"ram", 0x100};
    AddressSpace program {"program", 16};
    AddressSpace io {"io", 8};
    Scheduler scheduler;
    I8080Processor cpu {"maincpu", Clock::fromHz(1'000'000), program, io};

    std::uint8_t outValue = 0;
    Time outTime = Time::never();
};

auto tRunsThroughTheBus =
    test("I8080Processor/runsAProgramThroughTheAddressSpaces") = []
{
    auto board = Board {};
    auto code =
        std::array<std::uint8_t, 8> {mviA, 0x42, sta, 0x00, 0x20, out, 0x10, hlt};
    std::copy(code.begin(), code.end(), board.rom.begin());

    board.scheduler.runUntil(Time::fromMicroseconds(100));

    check(board.ram[0] == 0x42);
    check(board.outValue == 0x42);

    // MVI (7 states) and STA (13) run before OUT: its handler sees 20 us.
    check(board.outTime == Time::fromMicroseconds(20));

    // Halted from 37 us on, the CPU burns its budget rather than stalling.
    check(board.cpu.getRegisters().halted);
    check(board.cpu.getLocalTime() == Time::fromMicroseconds(100));
};

auto tInterrupt = test("I8080Processor/timerRaisedInterruptWakesHalt") = []
{
    auto board = Board {};
    board.rom[0] = ei;
    board.rom[1] = hlt;

    auto handler = std::array<std::uint8_t, 6> {mviA, 0x99, sta, 0x01, 0x20, hlt};
    std::copy(handler.begin(), handler.end(), board.rom.begin() + 0x38);

    auto irq =
        InterruptLine {board.scheduler, board.cpu, I8080Processor::interruptLine};
    auto vblank = Timer {board.scheduler, "vblank", [&] { irq.raise(); }};
    vblank.start(Time::fromMicroseconds(100));

    board.scheduler.runUntil(Time::fromMicroseconds(99));
    check(board.ram[1] == 0x00);

    board.scheduler.runUntil(Time::fromMicroseconds(200));
    check(board.ram[1] == 0x99);
};

auto tSaveState = test("I8080Processor/registersRoundTripThroughMiro") = []
{
    auto board = Board {};
    auto code = std::array<std::uint8_t, 4> {mviA, 0x5C, hlt, 0x00};
    std::copy(code.begin(), code.end(), board.rom.begin());
    board.scheduler.runUntil(Time::fromMicroseconds(50));

    auto text = Miro::toJSONString(board.cpu);

    auto other = Board {};
    Miro::fromJSONString(other.cpu, text);

    check(other.cpu.getRegisters() == board.cpu.getRegisters());
    check(other.cpu.getTotalCycles() == board.cpu.getTotalCycles());
    check(other.cpu.getRegisters().a == 0x5C);
};
} // namespace
} // namespace I8080ProcessorTests
