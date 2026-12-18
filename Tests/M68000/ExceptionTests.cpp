// Hand-written checks of 68000 exception processing: the frames, vectors and
// cycle counts of the group 0 and 1 exceptions, trace, interrupts (mask,
// level 7, autovectored, vectored and spurious acknowledge) and reset. The
// single-step vectors cover address errors in depth, but never interrupts,
// trace or user mode.

#include "Common.h"

namespace M68000ExceptionTests
{
using namespace nano;
using namespace M68000Testing;

using Emulate::CPU::M68000Acknowledge::autovector;
using Emulate::CPU::M68000Acknowledge::spurious;
using Emulate::CPU::M68000Flags::interruptMask;
using Emulate::CPU::M68000Flags::trace;

// Each vector's handler at its own address, so the PC shows which was taken.
// The handlers are NOPs.
constexpr std::uint32_t handlerFor(int vector)
{
    return 0x4000 + static_cast<std::uint32_t>(vector) * 0x10;
}

void installVectors(FlatBus& bus)
{
    for (auto vector = 2; vector < 64; ++vector)
    {
        bus.writeLong(static_cast<std::uint32_t>(vector) * 4, handlerFor(vector));
        bus.load(handlerFor(vector),
                 {0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x4E71});
    }
}

struct ExceptionMachine : Machine
{
    explicit ExceptionMachine(std::initializer_list<std::uint16_t> program)
        : Machine(program)
    {
        installVectors(bus);
    }
};

// A board that answers interrupt acknowledge cycles itself.
struct AcknowledgingBus : FlatBus
{
    int acknowledgeInterrupt(int level)
    {
        acknowledgedLevel = level;
        return answer;
    }

    int answer = autovector;
    int acknowledgedLevel = 0;
};

using AcknowledgingCPU = Emulate::CPU::M68000<AcknowledgingBus>;

static_assert(Emulate::CPU::M68000AcknowledgingBus<AcknowledgingBus>);
static_assert(!Emulate::CPU::M68000AcknowledgingBus<FlatBus>);

// The three-word frame at the active (supervisor) stack pointer.
void checkShortFrame(const FlatBus& bus,
                     std::uint32_t sp,
                     std::uint16_t sr,
                     std::uint32_t pc)
{
    check(bus.word(sp) == sr);
    check(bus.longWord(sp + 2) == pc);
}

auto tIllegal = test("M68000/ILLEGAL stacks its own address and takes vector 4") = []
{
    auto machine = ExceptionMachine {0x4AFC};
    machine.cpu.registers.sr = supervisor | carry;

    check(machine.step() == 34);

    auto& r = machine.cpu.registers;
    check(r.pc == handlerFor(4));
    check(r.a[7] == stackTop - 6);
    checkShortFrame(machine.bus, r.a[7], supervisor | carry, programStart);
};

auto tLineAF = test("M68000/line A and line F take vectors 10 and 11") = []
{
    auto lineA = ExceptionMachine {0xA123};
    check(lineA.step() == 34);
    check(lineA.cpu.registers.pc == handlerFor(10));
    check(lineA.bus.longWord(stackTop - 4) == programStart);

    auto lineF = ExceptionMachine {0xF123};
    check(lineF.step() == 34);
    check(lineF.cpu.registers.pc == handlerFor(11));
};

auto tUserMode = test("M68000/an exception in user mode switches to the SSP") = []
{
    auto machine = ExceptionMachine {0x4AFC};
    auto& r = machine.cpu.registers;
    r.sr = trace | zero;
    r.a[7] = 0x7000;
    r.otherStackPointer = stackTop;

    machine.step();

    check(r.isSupervisor());
    check(!r.flag(trace));
    check(r.flag(zero));
    check(r.ssp() == stackTop - 6);
    check(r.usp() == 0x7000);
    checkShortFrame(machine.bus, r.a[7], trace | zero, programStart);
};

auto tAddressError = test("M68000/an odd operand address stacks the long frame") = []
{
    auto machine = ExceptionMachine {
        0x3028, // MOVE.W (8,A0),D0
        0x0008,
    };

    auto& r = machine.cpu.registers;
    r.sr = negative;
    r.a[7] = 0x7000;
    r.otherStackPointer = stackTop;
    r.a[0] = 0x12002001;
    r.d[0] = 0x55555555;

    // The displacement fetch, then 50 for the exception.
    check(machine.step() == 4 + 50);

    auto sp = stackTop - 14;
    check(r.pc == handlerFor(3));
    check(r.a[7] == sp);
    check(r.d[0] == 0x55555555);

    // Read, operand (not program), user data space; IR above.
    check(machine.bus.word(sp) == ((0x3028 & 0xFFE0) | 0x10 | 1));
    check(machine.bus.longWord(sp + 2) == 0x12002009);
    check(machine.bus.word(sp + 6) == 0x3028);
    check(machine.bus.word(sp + 8) == negative);
    check(machine.bus.longWord(sp + 10) == programStart + 2);
};

auto tOddJump = test("M68000/a jump to an odd address faults on the fetch") = []
{
    auto machine = ExceptionMachine {
        0x4ED0, // JMP (A0)
    };

    machine.cpu.registers.a[0] = 0x2001;

    check(machine.step() == 50);

    auto sp = stackTop - 14;
    check(machine.cpu.registers.pc == handlerFor(3));

    // Read, program fetch, supervisor program space.
    check(machine.bus.word(sp) == ((0x4ED0 & 0xFFE0) | 0x10 | 0x08 | 6));
    check(machine.bus.longWord(sp + 2) == 0x2001);
    check(machine.bus.longWord(sp + 10) == 0x2001 - 4);
};

auto tDoubleFault = test("M68000/an address error while stacking one halts") = []
{
    auto machine = ExceptionMachine {
        0x3010, // MOVE.W (A0),D0
    };

    machine.cpu.registers.a[0] = 0x2001;
    machine.cpu.registers.a[7] = 0x7FFF;

    machine.step();
    check(machine.cpu.isHalted());
    check(machine.cpu.fault == M68000Fault::doubleFault);
    check(machine.step() == 4);
};

auto tMask = test("M68000/an interrupt waits until its level is above the mask") = []
{
    auto machine = ExceptionMachine {0x4E71, 0x4E71};
    auto& r = machine.cpu.registers;
    r.sr = supervisor | 0x0300 | carry;

    machine.cpu.setInterruptLevel(3);
    check(machine.step() == 4);
    check(r.pc == programStart + 2);

    machine.cpu.setInterruptLevel(4);
    check(machine.step() == 44);

    // Autovector 4 is vector 28. The mask rises to the level taken.
    check(r.pc == handlerFor(28));
    check((r.sr & interruptMask) == 0x0400);
    check(r.flag(carry));
    checkShortFrame(
        machine.bus, r.a[7], supervisor | 0x0300 | carry, programStart + 2);

    // Held at 4, it is not taken again with the mask at 4.
    machine.step();
    check(r.pc == handlerFor(28) + 2);
};

auto tLevel7 = test("M68000/level 7 is taken on each rise, whatever the mask") = []
{
    auto machine = ExceptionMachine {0x4E71};
    auto& r = machine.cpu.registers;
    r.sr = supervisor | interruptMask;

    machine.cpu.setInterruptLevel(7);
    check(machine.step() == 44);
    check(r.pc == handlerFor(31));

    // Still held at 7: the handler runs.
    machine.step();
    check(r.pc == handlerFor(31) + 2);

    // A fresh rise is taken again, even from inside the handler.
    machine.cpu.setInterruptLevel(0);
    machine.cpu.setInterruptLevel(7);
    check(machine.step() == 44);
    check(r.a[7] == stackTop - 12);

    // With the mask lowered, a held level 7 is taken by comparison too.
    r.sr = supervisor | 0x0600;
    check(machine.step() == 44);
    check(r.a[7] == stackTop - 18);
};

auto tVectored = test("M68000/a device can supply the vector, or none") = []
{
    auto bus = AcknowledgingBus {};
    auto cpu = AcknowledgingCPU {bus};
    installVectors(bus);
    bus.writeLong(0x40 * 4, 0x6000);
    bus.load(programStart, {0x4E71});

    auto& r = cpu.registers;
    r.pc = programStart;
    r.sr = supervisor;
    r.a[7] = stackTop;

    bus.answer = 0x40;
    cpu.setInterruptLevel(2);
    check(cpu.step() == 44);
    check(bus.acknowledgedLevel == 2);
    check(r.pc == 0x6000);

    bus.answer = autovector;
    cpu.setInterruptLevel(5);
    cpu.step();
    check(bus.acknowledgedLevel == 5);
    check(r.pc == handlerFor(29));

    bus.answer = spurious;
    cpu.setInterruptLevel(6);
    cpu.step();
    check(r.pc == handlerFor(24));
};

auto tTrace = test("M68000/trace runs after each instruction with T set") = []
{
    auto machine = ExceptionMachine {
        0x7005, // MOVEQ #5,D0
        0x4E71,
    };

    auto& r = machine.cpu.registers;
    r.sr = supervisor | trace;

    check(machine.step() == 4 + 34);
    check(r.d[0] == 5);
    check(r.pc == handlerFor(9));
    check(!r.flag(trace));
    checkShortFrame(machine.bus, r.a[7], supervisor | trace, programStart + 2);

    // The handler runs untraced.
    check(machine.step() == 4);
};

auto tTraceIllegal = test("M68000/an illegal instruction is not traced") = []
{
    auto machine = ExceptionMachine {0x4AFC};
    machine.cpu.registers.sr = supervisor | trace;

    check(machine.step() == 34);
    check(machine.cpu.registers.pc == handlerFor(4));
};

auto tTraceThenInterrupt = test("M68000/a pending interrupt follows the trace") = []
{
    auto machine = ExceptionMachine {0x4E71};
    auto& r = machine.cpu.registers;
    r.sr = supervisor | trace | 0x0700;

    machine.step();
    check(r.pc == handlerFor(9));

    // Taken before the trace handler's first instruction, stacking its
    // address.
    r.sr = static_cast<std::uint16_t>(r.sr & ~interruptMask);
    machine.cpu.setInterruptLevel(1);
    check(machine.step() == 44);
    check(r.pc == handlerFor(25));
    check(machine.bus.longWord(r.a[7] + 2) == handlerFor(9));
};

auto tResetCycles = test("M68000/reset takes 40 cycles and clears a halt") = []
{
    auto machine = ExceptionMachine {0x4E71};
    machine.bus.writeLong(0, stackTop);
    machine.bus.writeLong(4, programStart);
    machine.cpu.registers.a[7] = 0x7FFF;
    machine.cpu.registers.a[0] = 1;
    machine.bus.load(programStart, {0x3010});

    machine.step();
    check(machine.cpu.isHalted());

    check(machine.cpu.reset() == 40);
    check(!machine.cpu.isHalted());
    check(machine.cpu.registers.a[7] == stackTop);
    check(machine.cpu.registers.pc == programStart);
};

auto tResetOddPC = test("M68000/reset to an odd PC halts") = []
{
    auto machine = ExceptionMachine {0x4E71};
    machine.bus.writeLong(0, stackTop);
    machine.bus.writeLong(4, programStart + 1);

    machine.cpu.reset();
    check(machine.cpu.fault == M68000Fault::doubleFault);
};
} // namespace M68000ExceptionTests
