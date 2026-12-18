// IRQ, NMI and SO: when the CPU polls, which vector a sequence takes, and
// what it pushes. Lines raised from a bus hook change mid-instruction, at
// the cycle of that access.

#include "Common.h"

namespace M6502InterruptTests
{
using namespace nano;
using namespace M6502Testing;

namespace
{
constexpr std::uint8_t nop = 0xEA;
constexpr std::uint16_t irqHandler = 0x3000;
constexpr std::uint16_t nmiHandler = 0x4000;

struct InterruptMachine : Machine
{
    explicit InterruptMachine(std::initializer_list<std::uint8_t> program)
        : Machine(program)
    {
        bus.setVector(TestCPU::irqVector, irqHandler);
        bus.setVector(TestCPU::nmiVector, nmiHandler);
        bus.load(irqHandler, {nop, nop, nop});
        bus.load(nmiHandler, {nop, nop, nop});
    }

    // Runs `action` during the n-th bus access from now (1 is the next).
    void during(int access, std::function<void()> action)
    {
        auto target = bus.accessCount + access;
        bus.onAccess = [target, action](std::int64_t count)
        {
            if (count == target)
                action();
        };
    }

    std::uint16_t pushedReturnAddress() const
    {
        auto low = bus.memory[0x01FC];
        auto high = bus.memory[0x01FD];
        return static_cast<std::uint16_t>(low | (high << 8));
    }

    std::uint8_t pushedStatus() const { return bus.memory[0x01FB]; }
};
} // namespace

auto tIrqSequence = test("M6502Interrupts/IRQ runs the seven-cycle sequence") = []
{
    auto machine = InterruptMachine {nop, nop};
    machine.cpu.setIrqLine(true);

    check(machine.step() == 2);
    check(machine.step() == 7);
    check(machine.cpu.registers.pc == irqHandler);
    check(hasFlag(machine.cpu, Flags::interruptDisable));
    check(machine.bus.accesses
          == std::vector {readOf(0x0201, nop),
                          readOf(0x0201, nop),
                          writeOf(0x01FD, 0x02),
                          writeOf(0x01FC, 0x01),
                          writeOf(0x01FB, Flags::unused),
                          readOf(0xFFFE, 0x00),
                          readOf(0xFFFF, 0x30)});

    // The handler's first instruction runs: I is now set.
    check(machine.step() == 2);
    check(machine.cpu.registers.pc == irqHandler + 1);
};

auto tIrqMasked = test("M6502Interrupts/IRQ waits while I is set") = []
{
    auto machine = InterruptMachine {nop, nop};
    machine.cpu.registers.p |= Flags::interruptDisable;
    machine.cpu.setIrqLine(true);

    machine.step();
    machine.step();
    check(machine.cpu.registers.pc == 0x0202);
};

auto tCliDelay = test("M6502Interrupts/CLI lets one more instruction run") = []
{
    auto machine = InterruptMachine {0x58, nop, nop};
    machine.cpu.registers.p |= Flags::interruptDisable;
    machine.cpu.setIrqLine(true);

    machine.step();
    check(machine.step() == 2);
    check(machine.cpu.registers.pc == 0x0202);

    check(machine.step() == 7);
    check(machine.pushedReturnAddress() == 0x0202);
};

auto tSeiLate = test("M6502Interrupts/an IRQ still lands right after SEI") = []
{
    auto machine = InterruptMachine {0x78, nop};
    machine.cpu.setIrqLine(true);

    machine.step();
    check(machine.step() == 7);
    check(machine.pushedReturnAddress() == 0x0201);
    check((machine.pushedStatus() & Flags::interruptDisable) != 0);
};

auto tPollBeforeLastCycle =
    test("M6502Interrupts/a line raised before the last cycle is taken at once") = []
{
    // LDA zp: the IRQ goes up during cycle 2, before the poll.
    auto machine = InterruptMachine {0xA5, 0x10, nop};
    machine.during(2, [&] { machine.cpu.setIrqLine(true); });

    check(machine.step() == 3);
    check(machine.step() == 7);
    check(machine.pushedReturnAddress() == 0x0202);
};

auto tPollMissesLastCycle =
    test("M6502Interrupts/a line raised during the last cycle waits") = []
{
    auto machine = InterruptMachine {0xA5, 0x10, nop};
    machine.during(3, [&] { machine.cpu.setIrqLine(true); });

    machine.step();
    check(machine.step() == 2);
    check(machine.step() == 7);
    check(machine.pushedReturnAddress() == 0x0203);
};

auto tBranchQuirk =
    test("M6502Interrupts/a taken branch in its page delays the IRQ") = []
{
    auto machine = InterruptMachine {0xF0, 0x00, nop, nop};
    machine.cpu.registers.p |= Flags::zero;
    machine.during(2, [&] { machine.cpu.setIrqLine(true); });

    check(machine.step() == 3);
    check(machine.step() == 2);
    check(machine.cpu.registers.pc == 0x0203);
    check(machine.step() == 7);
    check(machine.pushedReturnAddress() == 0x0203);
};

auto tBranchAcrossPage =
    test("M6502Interrupts/a taken branch across a page polls again") = []
{
    auto machine = InterruptMachine {0xF0, 0x7F};
    machine.cpu.registers.pc = 0x02F0;
    machine.bus.load(0x02F0, {0xF0, 0x7F});
    machine.cpu.registers.p |= Flags::zero;
    machine.during(3, [&] { machine.cpu.setIrqLine(true); });

    check(machine.step() == 4);
    check(machine.cpu.registers.pc == 0x0371);
    check(machine.step() == 7);
    check(machine.pushedReturnAddress() == 0x0371);
};

auto tNmiEdge = test("M6502Interrupts/NMI is taken once per edge") = []
{
    auto machine = InterruptMachine {nop, nop, nop, nop, nop, nop};
    machine.cpu.registers.p |= Flags::interruptDisable;
    machine.cpu.setNmiLine(true);

    machine.step();
    check(machine.step() == 7);
    check(machine.cpu.registers.pc == nmiHandler);

    // Still held: no second interrupt.
    machine.cpu.registers.pc = 0x0202;
    machine.step();
    machine.step();
    check(machine.cpu.registers.pc == 0x0204);

    machine.cpu.setNmiLine(false);
    machine.cpu.setNmiLine(true);
    machine.step();
    check(machine.step() == 7);
    check(machine.cpu.registers.pc == nmiHandler);
};

auto tNmiHijacksBrk =
    test("M6502Interrupts/an NMI early in BRK takes its vector, B stays set") = []
{
    auto machine = InterruptMachine {0x00, 0x00};
    machine.during(4, [&] { machine.cpu.setNmiLine(true); });

    check(machine.step() == 7);
    check(machine.cpu.registers.pc == nmiHandler);
    check(machine.pushedReturnAddress() == 0x0202);
    check((machine.pushedStatus() & Flags::breakCommand) != 0);

    // The NMI was consumed by the hijack.
    check(machine.step() == 2);
    check(machine.step() == 2);
};

auto tLateNmiAfterBrk = test(
    "M6502Interrupts/an NMI late in BRK follows the handler's first instruction") =
    []
{
    auto machine = InterruptMachine {0x00, 0x00};
    machine.during(5, [&] { machine.cpu.setNmiLine(true); });

    check(machine.step() == 7);
    check(machine.cpu.registers.pc == irqHandler);

    check(machine.step() == 2);
    check(machine.step() == 7);
    check(machine.cpu.registers.pc == nmiHandler);
};

auto tNmiHijacksIrq =
    test("M6502Interrupts/an NMI during an IRQ sequence takes it over") = []
{
    auto machine = InterruptMachine {nop, nop};
    machine.cpu.setIrqLine(true);
    machine.step();

    machine.during(2, [&] { machine.cpu.setNmiLine(true); });
    check(machine.step() == 7);
    check(machine.cpu.registers.pc == nmiHandler);
    check((machine.pushedStatus() & Flags::breakCommand) == 0);
};

auto tRtiRestoresAtOnce =
    test("M6502Interrupts/RTI's I flag applies to its own poll") = []
{
    // RTI pulls P with I clear while IRQ is held: the IRQ is taken again
    // straight after it.
    auto machine = InterruptMachine {0x40};
    machine.cpu.registers.s = 0xFA;
    machine.cpu.registers.p |= Flags::interruptDisable;
    machine.bus.load(0x01FB, {Flags::unused, 0x00, 0x05});
    machine.cpu.setIrqLine(true);

    check(machine.step() == 6);
    check(machine.cpu.registers.pc == 0x0500);
    check(machine.step() == 7);
    check(machine.cpu.registers.pc == irqHandler);
};

auto tSetOverflow = test("M6502Interrupts/SO sets V on its edge") = []
{
    auto machine = InterruptMachine {0xB8, nop};

    machine.cpu.setOverflowLine(true);
    check(hasFlag(machine.cpu, Flags::overflow));

    machine.step();
    check(!hasFlag(machine.cpu, Flags::overflow));

    machine.cpu.setOverflowLine(true);
    check(!hasFlag(machine.cpu, Flags::overflow));
};
} // namespace M6502InterruptTests
