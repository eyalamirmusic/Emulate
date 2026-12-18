// Z80Processor: the Z80 core on the scheduler, through address spaces. Memory
// and port accesses land in the mapped RAM and handlers (ports with B or A on
// the high byte, masked by the I/O space), a port handler sees the exact
// machine time of its OUT, HALT burns the slice, INT raised by a timer wakes
// it through each interrupt mode, NMI is edge triggered, and the CPU's state
// survives a save state.

#include <Emulate/CPU/Z80Processor.h>
#include <Emulate/Emulate.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <array>
#include <cstdint>

namespace Z80ProcessorTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Clock;
using Emulate::InterruptLine;
using Emulate::Ram;
using Emulate::Scheduler;
using Emulate::Time;
using Emulate::Timer;
using Emulate::Z80Processor;

namespace
{
constexpr std::uint8_t ldA = 0x3E;
constexpr std::uint8_t ldMemoryA = 0x32;
constexpr std::uint8_t outA = 0xD3;
constexpr std::uint8_t halt = 0x76;
constexpr std::uint8_t ei = 0xFB;
constexpr std::uint8_t ed = 0xED;
constexpr std::uint8_t im1 = 0x56;
constexpr std::uint8_t im2 = 0x5E;
constexpr std::uint8_t ldIA = 0x47;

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

    template <std::size_t Size>
    void load(std::size_t address, const std::array<std::uint8_t, Size>& code)
    {
        std::copy(code.begin(), code.end(), rom.begin() + address);
    }

    std::array<std::uint8_t, 256> rom {};
    Ram ram {"ram", 0x100};
    AddressSpace program {"program", 16};
    AddressSpace io {"io", 8};
    Scheduler scheduler;
    Z80Processor cpu {"maincpu", Clock::fromHz(1'000'000), program, io};

    std::uint8_t outValue = 0;
    Time outTime = Time::never();
};

auto tRunsThroughTheBus =
    test("Z80Processor/runsAProgramThroughTheAddressSpaces") = []
{
    auto board = Board {};
    board.load(0,
               std::array<std::uint8_t, 8> {
                   ldA, 0x42, ldMemoryA, 0x00, 0x20, outA, 0x10, halt});

    board.scheduler.runUntil(Time::fromMicroseconds(100));

    check(board.ram[0] == 0x42);
    check(board.outValue == 0x42);

    // LD A,n (7 states) and LD (nn),A (13) run before OUT: its handler sees
    // 20 us, though the port it drove was 4210h.
    check(board.outTime == Time::fromMicroseconds(20));

    // Halted from 35 us on, the CPU burns its budget rather than stalling.
    check(board.cpu.getRegisters().halted);
    check(board.cpu.getLocalTime() >= Time::fromMicroseconds(100));
};

auto tModeOneInterrupt = test("Z80Processor/timerRaisedInterruptWakesHalt") = []
{
    auto board = Board {};
    board.load(0, std::array<std::uint8_t, 4> {ed, im1, ei, halt});
    board.load(0x38,
               std::array<std::uint8_t, 6> {ldA, 0x99, ldMemoryA, 0x01, 0x20, halt});

    auto irq =
        InterruptLine {board.scheduler, board.cpu, Z80Processor::interruptLine};
    auto vblank = Timer {board.scheduler, "vblank", [&] { irq.raise(); }};
    vblank.start(Time::fromMicroseconds(100));

    board.scheduler.runUntil(Time::fromMicroseconds(99));
    check(board.ram[1] == 0x00);

    board.scheduler.runUntil(Time::fromMicroseconds(200));
    check(board.ram[1] == 0x99);
};

auto tModeTwoInterrupt = test("Z80Processor/modeTwoUsesTheDataBusVector") = []
{
    auto board = Board {};
    board.load(0,
               std::array<std::uint8_t, 8> {ldA, 0x00, ed, ldIA, ed, im2, ei, halt});
    board.load(0x80, std::array<std::uint8_t, 2> {0x90, 0x00});
    board.load(0x90,
               std::array<std::uint8_t, 6> {ldA, 0x77, ldMemoryA, 0x02, 0x20, halt});

    board.cpu.setInterruptVector(0x80);
    auto irq =
        InterruptLine {board.scheduler, board.cpu, Z80Processor::interruptLine};
    auto vblank = Timer {board.scheduler, "vblank", [&] { irq.raise(); }};
    vblank.start(Time::fromMicroseconds(100));

    board.scheduler.runUntil(Time::fromMicroseconds(200));
    check(board.ram[2] == 0x77);
};

auto tNmiIsEdgeTriggered = test("Z80Processor/nmiTriggersOncePerRisingEdge") = []
{
    auto board = Board {};
    board.load(0, std::array<std::uint8_t, 1> {halt});

    // The NMI handler counts in RAM and halts again.
    board.load(0x66,
               std::array<std::uint8_t, 8> {
                   0x21, 0x03, 0x20, 0x34, halt, 0x00, 0x00, 0x00});

    board.scheduler.runUntil(Time::fromMicroseconds(10));
    board.cpu.setInputLine(Z80Processor::nmiLine, true);
    board.scheduler.runUntil(Time::fromMicroseconds(50));
    board.cpu.setInputLine(Z80Processor::nmiLine, true);
    board.scheduler.runUntil(Time::fromMicroseconds(100));
    check(board.ram[3] == 1);

    board.cpu.setInputLine(Z80Processor::nmiLine, false);
    board.cpu.setInputLine(Z80Processor::nmiLine, true);
    board.scheduler.runUntil(Time::fromMicroseconds(150));
    check(board.ram[3] == 2);
};

auto tSaveState = test("Z80Processor/registersRoundTripThroughMiro") = []
{
    auto board = Board {};
    board.load(0, std::array<std::uint8_t, 6> {0xDD, 0x21, 0x34, 0x12, ldA, 0x5C});
    board.load(6, std::array<std::uint8_t, 1> {halt});
    board.scheduler.runUntil(Time::fromMicroseconds(50));

    auto text = Miro::toJSONString(board.cpu);

    auto other = Board {};
    Miro::fromJSONString(other.cpu, text);

    check(other.cpu.getRegisters() == board.cpu.getRegisters());
    check(other.cpu.getTotalCycles() == board.cpu.getTotalCycles());
    check(other.cpu.getRegisters().a == 0x5C);
    check(other.cpu.getRegisters().ix == 0x1234);
};
} // namespace
} // namespace Z80ProcessorTests
