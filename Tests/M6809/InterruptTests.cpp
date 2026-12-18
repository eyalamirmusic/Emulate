// Interrupts, software interrupts, RTI, CWAI, SYNC and reset: the stacked
// frames (entire state with E set, or FIRQ's fast PC and CC), the masks each
// one sets, priority, NMI's arming and edge, and the cycles of each sequence.

#include "Common.h"

namespace M6809InterruptTests
{
using namespace nano;
using namespace M6809Testing;
using namespace Emulate::CPU;

constexpr std::uint16_t handler = 0x4000;

// The stacked entire state, from the S it was pushed to.
struct Frame
{
    explicit Frame(const RamBus& bus, std::uint16_t s)
        : cc(bus.memory[s])
        , a(bus.memory[s + 1])
        , b(bus.memory[s + 2])
        , dp(bus.memory[s + 3])
        , x(bus.read16(static_cast<std::uint16_t>(s + 4)))
        , y(bus.read16(static_cast<std::uint16_t>(s + 6)))
        , u(bus.read16(static_cast<std::uint16_t>(s + 8)))
        , pc(bus.read16(static_cast<std::uint16_t>(s + 10)))
    {
    }

    std::uint8_t cc;
    std::uint8_t a;
    std::uint8_t b;
    std::uint8_t dp;
    std::uint16_t x;
    std::uint16_t y;
    std::uint16_t u;
    std::uint16_t pc;
};

// NOPs at the program, every vector pointing at the handler.
struct VectorMachine : Machine
{
    VectorMachine()
        : Machine {0x12, 0x12, 0x12, 0x12}
    {
        for (auto vector: {M6809Vectors::swi3,
                           M6809Vectors::swi2,
                           M6809Vectors::firq,
                           M6809Vectors::irq,
                           M6809Vectors::swi,
                           M6809Vectors::nmi})
            bus.setVector(vector, handler);

        auto& r = cpu.registers;
        r.a = 0x11;
        r.b = 0x22;
        r.dp = 0x33;
        r.x = 0x4455;
        r.y = 0x6677;
        r.u = 0x8899;
    }
};

auto tIrq = test("M6809/Interrupts/IRQ stacks the entire state with E") = []
{
    auto machine = VectorMachine {};
    machine.cpu.registers.cc = carry;
    machine.cpu.setIrqLine(true);

    check(machine.step() == 19);

    auto& r = machine.cpu.registers;
    check(r.pc == handler);
    check(r.s == stackTop - 12);
    check(r.cc == (carry | entire | irqMask));

    auto frame = Frame {machine.bus, r.s};
    check(frame.cc == (carry | entire));
    check(frame.a == 0x11);
    check(frame.b == 0x22);
    check(frame.dp == 0x33);
    check(frame.x == 0x4455);
    check(frame.y == 0x6677);
    check(frame.u == 0x8899);
    check(frame.pc == programStart);
};

auto tIrqMasked = test("M6809/Interrupts/IRQ is level-sensitive and maskable") = []
{
    auto machine = VectorMachine {};
    machine.cpu.registers.cc = irqMask;
    machine.cpu.setIrqLine(true);

    check(machine.step() == 2);
    check(machine.cpu.registers.pc == programStart + 1);

    // Still held when the mask clears: taken at the next boundary.
    machine.cpu.registers.cc = 0;
    check(machine.step() == 19);
    check(machine.cpu.registers.pc == handler);

    // Withdrawn before the boundary: not taken.
    auto withdrawn = VectorMachine {};
    withdrawn.cpu.setIrqLine(true);
    withdrawn.cpu.setIrqLine(false);
    check(withdrawn.step() == 2);
};

auto tFirq = test("M6809/Interrupts/FIRQ stacks only PC and CC, E clear") = []
{
    auto machine = VectorMachine {};
    machine.cpu.registers.cc = entire | carry;
    machine.cpu.setFirqLine(true);

    check(machine.step() == 10);

    auto& r = machine.cpu.registers;
    check(r.pc == handler);
    check(r.s == stackTop - 3);
    check(r.cc == (carry | irqMask | firqMask));
    check(machine.bus.memory[r.s] == carry);
    check(machine.bus.read16(static_cast<std::uint16_t>(r.s + 1)) == programStart);

    // RTI with E clear pulls just CC and PC.
    machine.bus.memory[handler] = 0x3B;
    r.a = 0;
    check(machine.step() == 6);
    check(r.pc == programStart);
    check(r.s == stackTop);
    check(r.cc == carry);
    check(r.a == 0);
};

auto tNmi = test("M6809/Interrupts/NMI is edge-triggered and masks both") = []
{
    auto machine = VectorMachine {};
    machine.bus.setVector(M6809Vectors::nmi, 0x4100);
    machine.cpu.registers.cc = irqMask | firqMask;
    machine.cpu.setNmiLine(true);

    check(machine.step() == 19);
    check(machine.cpu.registers.pc == 0x4100);
    check(machine.cpu.registers.cc == (entire | irqMask | firqMask));

    // Held high: no second NMI until a new rising edge.
    machine.bus.load(0x4100, {0x12, 0x12});
    check(machine.step() == 2);

    machine.cpu.setNmiLine(false);
    machine.cpu.setNmiLine(true);
    check(machine.step() == 19);
    check(machine.cpu.registers.pc == 0x4100);

    // An edge is latched even if the line drops before the boundary.
    auto pulsed = VectorMachine {};
    pulsed.cpu.setNmiLine(true);
    pulsed.cpu.setNmiLine(false);
    check(pulsed.step() == 19);
};

auto tNmiArming = test("M6809/Interrupts/NMI is ignored until S is loaded") = []
{
    // LDS #$7000, then NOPs.
    auto machine = Machine {0x10, 0xCE, 0x70, 0x00, 0x12, 0x12};
    machine.bus.setVector(M6809Vectors::nmi, handler);
    machine.cpu.registers.nmiArmed = false;

    // An edge before arming is lost, not deferred.
    machine.cpu.setNmiLine(true);
    machine.cpu.setNmiLine(false);
    check(machine.step() == 4);
    check(machine.cpu.registers.nmiArmed);
    check(machine.step() == 2);

    machine.cpu.setNmiLine(true);
    check(machine.step() == 19);
    check(machine.cpu.registers.pc == handler);
    check(machine.cpu.registers.s == 0x7000 - 12);
};

auto tPriority = test("M6809/Interrupts/NMI before FIRQ before IRQ") = []
{
    auto machine = VectorMachine {};
    machine.bus.setVector(M6809Vectors::nmi, 0x4100);
    machine.bus.setVector(M6809Vectors::firq, 0x4200);
    machine.bus.setVector(M6809Vectors::irq, 0x4300);
    machine.bus.load(0x4100, {0x12});
    machine.bus.load(0x4200, {0x12});

    machine.cpu.setIrqLine(true);
    machine.cpu.setFirqLine(true);
    machine.cpu.setNmiLine(true);

    machine.step();
    check(machine.cpu.registers.pc == 0x4100);

    // NMI masked FIRQ and IRQ: unmask F only, FIRQ wins over IRQ.
    machine.cpu.registers.cc = irqMask;
    machine.step();
    check(machine.cpu.registers.pc == 0x4200);

    machine.cpu.registers.cc = 0;
    machine.cpu.setFirqLine(false);
    machine.step();
    check(machine.cpu.registers.pc == 0x4300);
};

auto tSoftwareInterrupts = test("M6809/Interrupts/SWI, SWI2 and SWI3") = []
{
    auto swi = Machine {0x3F};
    swi.bus.setVector(M6809Vectors::swi, handler);
    check(swi.step() == 19);
    check(swi.cpu.registers.pc == handler);
    check(swi.cpu.registers.cc == (entire | irqMask | firqMask));
    check(Frame(swi.bus, swi.cpu.registers.s).pc == programStart + 1);
    check(Frame(swi.bus, swi.cpu.registers.s).cc == entire);

    auto swi2 = Machine {0x10, 0x3F};
    swi2.bus.setVector(M6809Vectors::swi2, 0x4400);
    check(swi2.step() == 20);
    check(swi2.cpu.registers.pc == 0x4400);
    check(swi2.cpu.registers.cc == entire);
    check(Frame(swi2.bus, swi2.cpu.registers.s).pc == programStart + 2);

    auto swi3 = Machine {0x11, 0x3F};
    swi3.bus.setVector(M6809Vectors::swi3, 0x4500);
    check(swi3.step() == 20);
    check(swi3.cpu.registers.pc == 0x4500);
    check(swi3.cpu.registers.cc == entire);
};

auto tReturnFromInterrupt =
    test("M6809/Interrupts/RTI restores the entire state") = []
{
    auto machine = VectorMachine {};
    machine.bus.memory[handler] = 0x3B;
    machine.cpu.setIrqLine(true);
    machine.step();
    machine.cpu.setIrqLine(false);

    auto& r = machine.cpu.registers;
    r.a = r.b = r.dp = 0;
    r.x = r.y = r.u = 0;

    check(machine.step() == 15);
    check(r.pc == programStart);
    check(r.s == stackTop);
    check(r.a == 0x11);
    check(r.b == 0x22);
    check(r.dp == 0x33);
    check(r.x == 0x4455);
    check(r.y == 0x6677);
    check(r.u == 0x8899);
    check(r.cc == entire);
};

auto tCwai = test("M6809/Interrupts/CWAI stacks first, then waits") = []
{
    auto machine = Machine {0x3C, 0xEF};
    machine.bus.setVector(M6809Vectors::irq, handler);
    auto& r = machine.cpu.registers;
    r.cc = irqMask | carry;

    check(machine.step() == 17);
    check(r.s == stackTop - 12);
    check(r.cc == (entire | carry));
    check(Frame(machine.bus, r.s).pc == programStart + 2);
    check(Frame(machine.bus, r.s).cc == (entire | carry));
    check(machine.cpu.isWaiting());

    check(machine.step() == 1);
    check(machine.cpu.run(100) == 100);

    machine.cpu.setIrqLine(true);
    check(!machine.cpu.isWaiting());
    check(machine.step() == 3);
    check(r.pc == handler);
    check(r.s == stackTop - 12);
    check(r.cc == (entire | carry | irqMask));
};

auto tCwaiFirq = test("M6809/Interrupts/FIRQ after CWAI keeps the entire frame") = []
{
    auto machine = Machine {0x3C, 0xBF};
    machine.bus.setVector(M6809Vectors::firq, handler);
    machine.bus.memory[handler] = 0x3B;
    auto& r = machine.cpu.registers;
    r.a = 0x5A;
    r.cc = firqMask;

    machine.step();
    check(r.cc == entire);

    machine.cpu.setFirqLine(true);
    check(machine.step() == 3);
    check(r.pc == handler);
    check(r.cc == (entire | irqMask | firqMask));

    machine.cpu.setFirqLine(false);
    r.a = 0;
    check(machine.step() == 15);
    check(r.a == 0x5A);
    check(r.pc == programStart + 2);
    check(r.s == stackTop);
};

auto tCwaiMasked = test("M6809/Interrupts/CWAI ignores masked lines") = []
{
    auto machine = Machine {0x3C, 0xFF};
    machine.cpu.registers.cc = irqMask;
    machine.step();

    machine.cpu.setIrqLine(true);
    check(machine.cpu.isWaiting());
    check(machine.step() == 1);
};

auto tSync = test("M6809/Interrupts/SYNC resumes on a masked line") = []
{
    auto machine = Machine {0x13, 0x12};
    auto& r = machine.cpu.registers;
    r.cc = irqMask | firqMask;

    check(machine.step() == 2);
    check(machine.cpu.isWaiting());
    check(machine.step() == 1);
    check(machine.cpu.run(50) == 50);

    machine.cpu.setIrqLine(true);
    check(!machine.cpu.isWaiting());
    check(machine.step() == 2);
    check(r.pc == programStart + 1);
    check(r.s == stackTop);

    check(machine.step() == 2);
    check(r.pc == programStart + 2);
};

auto tSyncInterrupt = test("M6809/Interrupts/SYNC takes an unmasked interrupt") = []
{
    auto machine = Machine {0x13, 0x12};
    machine.bus.setVector(M6809Vectors::firq, handler);

    machine.step();
    machine.cpu.setFirqLine(true);
    check(machine.step() == 2 + 10);
    check(machine.cpu.registers.pc == handler);
    check(machine.bus.read16(static_cast<std::uint16_t>(stackTop - 2))
          == programStart + 1);
};

auto tReset = test("M6809/Interrupts/RESET") = []
{
    auto machine = Machine {0x12};
    auto& r = machine.cpu.registers;
    machine.bus.setVector(M6809Vectors::reset, 0xC000);
    r.dp = 0x12;
    r.cc = 0;
    r.a = 0x42;
    r.waitingForInterrupt = true;

    machine.cpu.reset();
    check(r.pc == 0xC000);
    check(r.dp == 0);
    check(r.cc == (irqMask | firqMask));
    check(!r.nmiArmed);
    check(!r.waitingForInterrupt);
    check(r.a == 0x42);
};
} // namespace M6809InterruptTests
