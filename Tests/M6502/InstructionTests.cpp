// Single instructions against the bus: results, flags, cycle counts and the
// exact sequence of reads and writes, dummy accesses included.

#include "Common.h"

namespace M6502InstructionTests
{
using namespace nano;
using namespace M6502Testing;

auto tLoadFlags = test("M6502Instructions/LDA immediate sets N and Z") = []
{
    auto machine = Machine {0xA9, 0x00, 0xA9, 0x80};

    check(machine.step() == 2);
    check(machine.cpu.registers.a == 0x00);
    check(hasFlag(machine.cpu, Flags::zero));

    check(machine.step() == 2);
    check(machine.cpu.registers.a == 0x80);
    check(hasFlag(machine.cpu, Flags::negative));
    check(!hasFlag(machine.cpu, Flags::zero));
};

auto tImpliedDummyRead =
    test("M6502Instructions/one-byte instructions re-read the next opcode") = []
{
    auto machine = Machine {0xE8, 0xEA};

    check(machine.step() == 2);
    check(machine.bus.accesses
          == std::vector {readOf(0x0200, 0xE8), readOf(0x0201, 0xEA)});
    check(machine.cpu.registers.pc == 0x0201);
};

auto tBinaryAdd = test("M6502Instructions/ADC binary carry and overflow") = []
{
    auto machine = Machine {0x69, 0x50, 0x69, 0x90};
    machine.cpu.registers.a = 0x50;

    machine.step();
    check(machine.cpu.registers.a == 0xA0);
    check(hasFlag(machine.cpu, Flags::overflow));
    check(!hasFlag(machine.cpu, Flags::carry));

    machine.step();
    check(machine.cpu.registers.a == 0x30);
    check(hasFlag(machine.cpu, Flags::overflow));
    check(hasFlag(machine.cpu, Flags::carry));
};

auto tDecimalAdd = test("M6502Instructions/ADC decimal") = []
{
    auto machine = Machine {0xF8, 0x38, 0x69, 0x46, 0x69, 0x01};
    machine.cpu.registers.a = 0x58;

    machine.step();
    machine.step();
    machine.step();
    check(machine.cpu.registers.a == 0x05);
    check(hasFlag(machine.cpu, Flags::carry));

    machine.step();
    check(machine.cpu.registers.a == 0x07);
    check(!hasFlag(machine.cpu, Flags::carry));
};

auto tDecimalZeroFlag =
    test("M6502Instructions/NMOS decimal ADC takes Z from the binary sum") = []
{
    // 99 + 01 is 00 in BCD with carry, but the binary sum 9A is not zero.
    auto machine = Machine {0xF8, 0x69, 0x01};
    machine.cpu.registers.a = 0x99;

    machine.step();
    machine.step();
    check(machine.cpu.registers.a == 0x00);
    check(hasFlag(machine.cpu, Flags::carry));
    check(!hasFlag(machine.cpu, Flags::zero));
    check(hasFlag(machine.cpu, Flags::negative));
};

auto tDecimalSubtract = test("M6502Instructions/SBC decimal") = []
{
    auto machine = Machine {0xF8, 0x38, 0xE9, 0x12, 0xE9, 0x40};
    machine.cpu.registers.a = 0x46;

    machine.step();
    machine.step();
    machine.step();
    check(machine.cpu.registers.a == 0x34);
    check(hasFlag(machine.cpu, Flags::carry));

    machine.step();
    check(machine.cpu.registers.a == 0x94);
    check(!hasFlag(machine.cpu, Flags::carry));
};

auto tIndirectJumpBug =
    test("M6502Instructions/JMP ($xxFF) takes the high byte from $xx00") = []
{
    auto machine = Machine {0x6C, 0xFF, 0x10};
    machine.bus.memory[0x10FF] = 0x34;
    machine.bus.memory[0x1000] = 0x12;
    machine.bus.memory[0x1100] = 0x56;

    check(machine.step() == 5);
    check(machine.cpu.registers.pc == 0x1234);
    check(machine.bus.accesses[3] == readOf(0x10FF, 0x34));
    check(machine.bus.accesses[4] == readOf(0x1000, 0x12));
};

auto tIndexedReadPenalty =
    test("M6502Instructions/indexed reads pay a cycle only across a page") = []
{
    auto machine = Machine {0xBD, 0x80, 0x12, 0xBD, 0xF0, 0x12};
    machine.cpu.registers.x = 0x20;
    machine.bus.memory[0x12A0] = 0x11;
    machine.bus.memory[0x1310] = 0x22;

    check(machine.step() == 4);
    check(machine.cpu.registers.a == 0x11);

    check(machine.step() == 5);
    check(machine.cpu.registers.a == 0x22);
    check(machine.bus.accesses[3] == readOf(0x1210, 0x00));
    check(machine.bus.accesses[4] == readOf(0x1310, 0x22));
};

auto tIndexedStoreAlwaysDummy =
    test("M6502Instructions/indexed stores always read the unfixed address") = []
{
    auto machine = Machine {0x9D, 0x80, 0x12};
    machine.cpu.registers.a = 0x77;
    machine.cpu.registers.x = 0x01;

    check(machine.step() == 5);
    check(machine.bus.accesses[3] == readOf(0x1281, 0x00));
    check(machine.bus.accesses[4] == writeOf(0x1281, 0x77));
};

auto tReadModifyWrite =
    test("M6502Instructions/read-modify-write writes the old value back first") = []
{
    auto machine = Machine {0xEE, 0x00, 0x30};
    machine.bus.memory[0x3000] = 0x41;

    check(machine.step() == 6);
    check(machine.bus.accesses
          == std::vector {readOf(0x0200, 0xEE),
                          readOf(0x0201, 0x00),
                          readOf(0x0202, 0x30),
                          readOf(0x3000, 0x41),
                          writeOf(0x3000, 0x41),
                          writeOf(0x3000, 0x42)});
};

auto tZeroPageIndexWraps =
    test("M6502Instructions/zero page indexing wraps within the page") = []
{
    auto machine = Machine {0xB5, 0xF0};
    machine.cpu.registers.x = 0x20;
    machine.bus.memory[0x0010] = 0x5A;

    check(machine.step() == 4);
    check(machine.cpu.registers.a == 0x5A);
    check(machine.bus.accesses[2] == readOf(0x00F0, 0x00));
};

auto tBranches = test("M6502Instructions/branch timing") = []
{
    // BNE not taken, then BEQ taken twice within the page.
    auto machine = Machine {0xD0, 0x10, 0xF0, 0x02, 0x00, 0x00, 0xF0, 0x7F};
    machine.cpu.registers.p |= Flags::zero;

    check(machine.step() == 2);
    check(machine.cpu.registers.pc == 0x0202);

    check(machine.step() == 3);
    check(machine.cpu.registers.pc == 0x0206);
    check(machine.bus.accesses[2] == readOf(0x0204, 0x00));

    check(machine.step() == 3);
    check(machine.cpu.registers.pc == 0x0287);

    auto across = Machine {0xF0, 0xF0};
    across.cpu.registers.p |= Flags::zero;
    across.bus.memory[0x02F2] = 0x99;

    check(across.step() == 4);
    check(across.cpu.registers.pc == 0x01F2);
    check(across.bus.accesses[3] == readOf(0x02F2, 0x99));
};

auto tSubroutine = test("M6502Instructions/JSR and RTS") = []
{
    auto machine = Machine {0x20, 0x00, 0x30};
    machine.bus.memory[0x3000] = 0x60;

    check(machine.step() == 6);
    check(machine.cpu.registers.pc == 0x3000);
    check(machine.cpu.registers.s == 0xFB);
    check(machine.bus.accesses
          == std::vector {readOf(0x0200, 0x20),
                          readOf(0x0201, 0x00),
                          readOf(0x01FD, 0x00),
                          writeOf(0x01FD, 0x02),
                          writeOf(0x01FC, 0x02),
                          readOf(0x0202, 0x30)});

    check(machine.step() == 6);
    check(machine.cpu.registers.pc == 0x0203);
    check(machine.cpu.registers.s == 0xFD);
};

auto tStatusPush = test("M6502Instructions/PHP pushes B set, PLP drops it") = []
{
    auto machine = Machine {0x08, 0x28};

    machine.step();
    check(machine.bus.memory[0x01FD] == (Flags::unused | Flags::breakCommand));

    machine.bus.memory[0x01FD] = 0xFF;
    check(machine.step() == 4);
    check(machine.cpu.registers.p
          == static_cast<std::uint8_t>(~Flags::breakCommand));
};

auto tUndocumented = test("M6502Instructions/LAX, SAX and DCP") = []
{
    auto machine = Machine {0xA7, 0x10, 0x87, 0x11, 0xC7, 0x12};
    machine.bus.memory[0x0010] = 0xF3;
    machine.bus.memory[0x0012] = 0x01;

    machine.step();
    check(machine.cpu.registers.a == 0xF3);
    check(machine.cpu.registers.x == 0xF3);

    machine.cpu.registers.x = 0x3C;
    machine.step();
    check(machine.bus.memory[0x0011] == 0x30);

    machine.cpu.registers.a = 0x00;
    check(machine.step() == 5);
    check(machine.bus.memory[0x0012] == 0x00);
    check(hasFlag(machine.cpu, Flags::zero));
    check(hasFlag(machine.cpu, Flags::carry));
};

auto tJam = test("M6502Instructions/JAM stops the CPU until RESET") = []
{
    auto machine = Machine {0x02};
    machine.bus.setVector(TestCPU::resetVector, 0x0400);

    machine.step();
    check(machine.cpu.isJammed());
    check(machine.cpu.run(1000) == 1000);
    check(machine.cpu.registers.pc == 0x0201);

    machine.cpu.reset();
    check(machine.step() == 7);
    check(!machine.cpu.isJammed());
    check(machine.cpu.registers.pc == 0x0400);
};

auto tReset = test("M6502Instructions/RESET reads the stack and the vector") = []
{
    auto machine = Machine {};
    machine.bus.setVector(TestCPU::resetVector, 0x8000);
    machine.cpu.registers.s = 0x00;
    machine.cpu.registers.p = Flags::unused;
    machine.cpu.reset();

    check(machine.step() == 7);
    check(machine.cpu.registers.pc == 0x8000);
    check(machine.cpu.registers.s == 0xFD);
    check(hasFlag(machine.cpu, Flags::interruptDisable));

    for (auto& access: machine.bus.accesses)
        check(!access.isWrite);

    check(machine.bus.accesses[2].address == 0x0100);
    check(machine.bus.accesses[3].address == 0x01FF);
    check(machine.bus.accesses[4].address == 0x01FE);
};
} // namespace M6502InstructionTests
