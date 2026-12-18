// Hand-written checks of the 68000 core that do not need the downloaded
// vectors: reset, a small loop with its cycle count, the stack instructions,
// STOP's stopped state and the RESET instruction's hook. Exceptions have
// their own file.

#include "Common.h"

namespace M68000InstructionTests
{
using namespace nano;
using namespace M68000Testing;

auto tReset = test("M68000/reset loads SSP and PC from the vectors") = []
{
    auto machine = Machine {0x4E71};
    machine.bus.writeLong(0, 0x00012340);
    machine.bus.writeLong(4, 0x00000400);
    machine.cpu.registers.sr = 0;
    machine.cpu.registers.a[7] = 0x500;

    machine.cpu.reset();

    auto& r = machine.cpu.registers;
    check(r.isSupervisor());
    check((r.sr & 0x0700) == 0x0700);
    check(r.ssp() == 0x00012340);
    check(r.usp() == 0x500);
    check(r.pc == 0x400);
};

auto tLoop = test("M68000/DBRA loop with its cycle count") = []
{
    auto machine = Machine {
        0x7003, // MOVEQ #3,D0
        0x7200, // MOVEQ #0,D1
        0x5481, // loop: ADDQ.L #2,D1
        0x51C8, // DBRA D0,loop
        0xFFFC,
        0x4E71, // NOP
    };

    auto cycles = 0;

    while (machine.cpu.registers.pc != programStart + 10)
        cycles += machine.step();

    check(machine.cpu.registers.d[1] == 8);
    check((machine.cpu.registers.d[0] & 0xFFFF) == 0xFFFF);
    check(cycles == 4 + 4 + 3 * (8 + 10) + 8 + 14);
};

auto tSubroutine = test("M68000/BSR and RTS") = []
{
    auto machine = Machine {
        0x6102, // BSR.S +2
        0x4E71, // NOP
        0x4E75, // RTS
    };

    check(machine.step() == 18);
    check(machine.cpu.registers.pc == programStart + 4);
    check(machine.cpu.registers.a[7] == stackTop - 4);
    check(machine.bus.longWord(stackTop - 4) == programStart + 2);

    check(machine.step() == 16);
    check(machine.cpu.registers.pc == programStart + 2);
    check(machine.cpu.registers.a[7] == stackTop);
};

auto tFrame = test("M68000/LINK and UNLK build and drop a frame") = []
{
    auto machine = Machine {
        0x4E56, // LINK A6,#-8
        0xFFF8,
        0x4E5E, // UNLK A6
    };

    machine.cpu.registers.a[6] = 0x12345678;

    check(machine.step() == 16);
    check(machine.cpu.registers.a[6] == stackTop - 4);
    check(machine.cpu.registers.a[7] == stackTop - 12);
    check(machine.bus.longWord(stackTop - 4) == 0x12345678);

    check(machine.step() == 12);
    check(machine.cpu.registers.a[6] == 0x12345678);
    check(machine.cpu.registers.a[7] == stackTop);
};

auto tExtendedZero = test("M68000/ADDX only ever clears Z") = []
{
    auto machine = Machine {
        0xD181, // ADDX.L D1,D0
        0xD181, // ADDX.L D1,D0
    };

    machine.cpu.registers.sr |= zero;
    machine.step();
    check(hasFlag(machine.cpu, zero));

    machine.cpu.registers.d[1] = 1;
    machine.step();
    check(!hasFlag(machine.cpu, zero));
    check(machine.cpu.registers.d[0] == 1);
};

auto tStop = test("M68000/STOP waits for an interrupt above its mask") = []
{
    auto machine = Machine {
        0x4E72, // STOP #$2200
        0x2200,
        0x4E71, // NOP
    };

    constexpr std::uint32_t handler = 0x2000;
    machine.bus.writeLong(27 * 4, handler); // level 3 autovector

    check(machine.step() == 4);
    check(machine.cpu.isStopped());
    check(machine.cpu.registers.sr == 0x2200);
    check(machine.cpu.registers.pc == programStart + 4);

    // Level 2 is masked: it stays stopped.
    machine.cpu.setInterruptLevel(2);
    machine.step();
    check(machine.cpu.isStopped());
    check(machine.cpu.registers.pc == programStart + 4);

    machine.cpu.setInterruptLevel(3);
    check(machine.step() == 44);
    check(!machine.cpu.isStopped());
    check(machine.cpu.registers.pc == handler);
    check(machine.bus.longWord(stackTop - 4) == programStart + 4);
};

auto tTracedStop = test("M68000/a traced STOP takes the trace instead") = []
{
    auto machine = Machine {
        0x4E72, // STOP #$2000
        0x2000,
    };

    constexpr std::uint32_t handler = 0x3000;
    machine.bus.writeLong(9 * 4, handler);
    machine.cpu.registers.sr |= 0x8000;

    check(machine.step() == 4 + 34);
    check(!machine.cpu.isStopped());
    check(machine.cpu.registers.pc == handler);
    check(machine.bus.longWord(stackTop - 4) == programStart + 4);
};

struct ResettingBus : FlatBus
{
    void resetDevices() { ++resets; }

    int resets = 0;
};

auto tResetInstruction = test("M68000/RESET resets the devices, not the CPU") = []
{
    auto bus = ResettingBus {};
    bus.load(programStart, {0x4E70}); // RESET

    auto cpu = Emulate::CPU::M68000<ResettingBus> {bus};
    cpu.registers.pc = programStart;
    cpu.registers.sr = supervisor;
    cpu.registers.d[0] = 0x1234;

    check(cpu.step() == 132);
    check(bus.resets == 1);
    check(cpu.registers.pc == programStart + 2);
    check(cpu.registers.d[0] == 0x1234);
};
} // namespace M68000InstructionTests
