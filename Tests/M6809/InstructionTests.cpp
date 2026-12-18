// Instruction groups of the 6809 against the MC6809 datasheet and programming
// manual: results, every defined flag and cycle counts.

#include "Common.h"

namespace M6809InstructionTests
{
using namespace nano;
using namespace M6809Testing;

int cyclesOf(std::initializer_list<std::uint8_t> program)
{
    auto machine = Machine {program};
    machine.cpu.registers.x = 0x2000;
    return machine.step();
}

auto tInherentAndImmediateCycles = test("M6809/Cycles/inherent and immediate") = []
{
    check(cyclesOf({0x12}) == 2); // NOP
    check(cyclesOf({0x19}) == 2); // DAA
    check(cyclesOf({0x1A, 0x00}) == 3); // ORCC
    check(cyclesOf({0x1C, 0xFF}) == 3); // ANDCC
    check(cyclesOf({0x1D}) == 2); // SEX
    check(cyclesOf({0x1E, 0x89}) == 8); // EXG
    check(cyclesOf({0x1F, 0x89}) == 6); // TFR
    check(cyclesOf({0x3A}) == 3); // ABX
    check(cyclesOf({0x3D}) == 11); // MUL
    check(cyclesOf({0x39}) == 5); // RTS
    check(cyclesOf({0x3F}) == 19); // SWI
    check(cyclesOf({0x4F}) == 2); // CLRA
    check(cyclesOf({0x5C}) == 2); // INCB
    check(cyclesOf({0x86, 0x01}) == 2); // LDA #
    check(cyclesOf({0x83, 0x00, 0x01}) == 4); // SUBD #
    check(cyclesOf({0x8C, 0x00, 0x01}) == 4); // CMPX #
    check(cyclesOf({0x8E, 0x00, 0x01}) == 3); // LDX #
    check(cyclesOf({0xC3, 0x00, 0x01}) == 4); // ADDD #
    check(cyclesOf({0xCC, 0x00, 0x01}) == 3); // LDD #
    check(cyclesOf({0xCE, 0x00, 0x01}) == 3); // LDU #
};

auto tMemoryCycles = test("M6809/Cycles/direct and extended") = []
{
    check(cyclesOf({0x00, 0x10}) == 6); // NEG <
    check(cyclesOf({0x0D, 0x10}) == 6); // TST <
    check(cyclesOf({0x0E, 0x10}) == 3); // JMP <
    check(cyclesOf({0x70, 0x20, 0x00}) == 7); // NEG >
    check(cyclesOf({0x7E, 0x20, 0x00}) == 4); // JMP >
    check(cyclesOf({0x96, 0x10}) == 4); // LDA <
    check(cyclesOf({0x97, 0x10}) == 4); // STA <
    check(cyclesOf({0x93, 0x10}) == 6); // SUBD <
    check(cyclesOf({0x9D, 0x10}) == 7); // JSR <
    check(cyclesOf({0x9E, 0x10}) == 5); // LDX <
    check(cyclesOf({0x9F, 0x10}) == 5); // STX <
    check(cyclesOf({0xB6, 0x20, 0x00}) == 5); // LDA >
    check(cyclesOf({0xB3, 0x20, 0x00}) == 7); // SUBD >
    check(cyclesOf({0xBD, 0x20, 0x00}) == 8); // JSR >
    check(cyclesOf({0xBE, 0x20, 0x00}) == 6); // LDX >
    check(cyclesOf({0xDC, 0x10}) == 5); // LDD <
    check(cyclesOf({0xDD, 0x10}) == 5); // STD <
    check(cyclesOf({0xFC, 0x20, 0x00}) == 6); // LDD >
    check(cyclesOf({0xFF, 0x20, 0x00}) == 6); // STU >
};

auto tPagedCycles = test("M6809/Cycles/page 2 and page 3") = []
{
    check(cyclesOf({0x10, 0x83, 0x00, 0x01}) == 5); // CMPD #
    check(cyclesOf({0x10, 0x93, 0x10}) == 7); // CMPD <
    check(cyclesOf({0x10, 0xB3, 0x20, 0x00}) == 8); // CMPD >
    check(cyclesOf({0x10, 0x8C, 0x00, 0x01}) == 5); // CMPY #
    check(cyclesOf({0x10, 0x8E, 0x00, 0x01}) == 4); // LDY #
    check(cyclesOf({0x10, 0x9E, 0x10}) == 6); // LDY <
    check(cyclesOf({0x10, 0xBF, 0x20, 0x00}) == 7); // STY >
    check(cyclesOf({0x10, 0xCE, 0x00, 0x01}) == 4); // LDS #
    check(cyclesOf({0x10, 0xDF, 0x10}) == 6); // STS <
    check(cyclesOf({0x10, 0xFE, 0x20, 0x00}) == 7); // LDS >
    check(cyclesOf({0x10, 0x3F}) == 20); // SWI2
    check(cyclesOf({0x11, 0x3F}) == 20); // SWI3
    check(cyclesOf({0x11, 0x83, 0x00, 0x01}) == 5); // CMPU #
    check(cyclesOf({0x11, 0x9C, 0x10}) == 7); // CMPS <
    check(cyclesOf({0x11, 0xBC, 0x20, 0x00}) == 8); // CMPS >
    check(cyclesOf({0x10, 0xAE, 0x84}) == 6); // LDY ,X
    check(cyclesOf({0x11, 0xA3, 0x84}) == 7); // CMPU ,X
};

auto tLoadsAndStores = test("M6809/Load and store flags") = []
{
    // clang-format off
    auto machine = Machine {0x86, 0x00,         // LDA #$00
                            0x86, 0x80,         // LDA #$80
                            0xB7, 0x20, 0x00,   // STA $2000
                            0xCC, 0x80, 0x01,   // LDD #$8001
                            0xFD, 0x20, 0x10};  // STD $2010
    // clang-format on
    machine.cpu.registers.cc = overflow | carry;

    machine.step();
    check(machine.cpu.registers.a == 0x00);
    check(hasFlag(machine.cpu, zero));
    check(!hasFlag(machine.cpu, overflow));
    check(hasFlag(machine.cpu, carry));

    machine.step();
    check(hasFlag(machine.cpu, negative));
    check(!hasFlag(machine.cpu, zero));

    machine.step();
    check(machine.bus.memory[0x2000] == 0x80);
    check(hasFlag(machine.cpu, negative));

    machine.step();
    check(machine.cpu.registers.d() == 0x8001);
    check(hasFlag(machine.cpu, negative));

    machine.step();
    check(machine.bus.read16(0x2010) == 0x8001);
};

auto tDirectPage = test("M6809/Direct page addressing") = []
{
    auto machine = Machine {0x96, 0x34};
    machine.cpu.registers.dp = 0x12;
    machine.bus.memory[0x1234] = 0x5A;

    machine.step();
    check(machine.cpu.registers.a == 0x5A);
};

auto tAddition = test("M6809/ADD and ADC flags") = []
{
    auto machine = Machine {0x8B, 0x01, 0x8B, 0x80, 0x89, 0x00, 0x8B, 0x0F};
    auto& r = machine.cpu.registers;

    r.a = 0x7F;
    machine.step();
    check(r.a == 0x80);
    check(hasFlag(machine.cpu, overflow));
    check(hasFlag(machine.cpu, negative));
    check(hasFlag(machine.cpu, halfCarry));
    check(!hasFlag(machine.cpu, carry));

    machine.step();
    check(r.a == 0x00);
    check(hasFlag(machine.cpu, carry));
    check(hasFlag(machine.cpu, zero));
    check(hasFlag(machine.cpu, overflow));
    check(!hasFlag(machine.cpu, halfCarry));

    machine.step();
    check(r.a == 0x01);
    check(!hasFlag(machine.cpu, carry));

    machine.step();
    check(r.a == 0x10);
    check(hasFlag(machine.cpu, halfCarry));
};

auto tSubtraction = test("M6809/SUB, SBC and CMP flags") = []
{
    auto machine = Machine {0x80, 0x01, 0xC1, 0x01, 0x82, 0x00, 0x80, 0x01};
    auto& r = machine.cpu.registers;

    r.a = 0x80;
    r.b = 0x00;
    machine.step();
    check(r.a == 0x7F);
    check(hasFlag(machine.cpu, overflow));
    check(!hasFlag(machine.cpu, carry));

    machine.step();
    check(r.b == 0x00);
    check(hasFlag(machine.cpu, carry));
    check(hasFlag(machine.cpu, negative));

    machine.step();
    check(r.a == 0x7E);
    check(!hasFlag(machine.cpu, carry));

    r.a = 0x01;
    machine.step();
    check(r.a == 0x00);
    check(hasFlag(machine.cpu, zero));
};

auto tLogic = test("M6809/AND, OR, EOR and BIT") = []
{
    auto machine = Machine {0x84, 0x0F, 0x8A, 0x80, 0x88, 0xFF, 0x85, 0x80};
    auto& r = machine.cpu.registers;
    r.a = 0xF0;
    r.cc = overflow | carry;

    machine.step();
    check(r.a == 0x00);
    check(hasFlag(machine.cpu, zero));
    check(!hasFlag(machine.cpu, overflow));
    check(hasFlag(machine.cpu, carry));

    machine.step();
    check(r.a == 0x80);
    check(hasFlag(machine.cpu, negative));

    machine.step();
    check(r.a == 0x7F);

    machine.step();
    check(r.a == 0x7F);
    check(hasFlag(machine.cpu, zero));
};

auto tSixteenBit = test("M6809/16-bit arithmetic and compares") = []
{
    // clang-format off
    auto machine = Machine {0xC3, 0x00, 0x01,         // ADDD #$0001
                            0x83, 0x80, 0x00,         // SUBD #$8000
                            0x8C, 0x12, 0x34,         // CMPX #$1234
                            0x10, 0x83, 0x00, 0x00,   // CMPD #$0000
                            0x11, 0x8C, 0x80, 0x00};  // CMPS #$8000
    // clang-format on
    auto& r = machine.cpu.registers;
    r.setD(0x7FFF);
    r.x = 0x1234;
    r.s = 0x7000;

    machine.step();
    check(r.d() == 0x8000);
    check(hasFlag(machine.cpu, overflow));
    check(hasFlag(machine.cpu, negative));

    machine.step();
    check(r.d() == 0x0000);
    check(hasFlag(machine.cpu, zero));
    check(!hasFlag(machine.cpu, carry));

    machine.step();
    check(hasFlag(machine.cpu, zero));
    check(r.x == 0x1234);

    machine.step();
    check(hasFlag(machine.cpu, zero));

    machine.step();
    check(hasFlag(machine.cpu, carry));
    check(hasFlag(machine.cpu, overflow));
};

auto tPagedLoads = test("M6809/Page 2 loads and stores") = []
{
    // clang-format off
    auto machine = Machine {0x10, 0x8E, 0x12, 0x34,   // LDY #$1234
                            0x10, 0xBF, 0x20, 0x00,   // STY $2000
                            0x10, 0xCE, 0x60, 0x00,   // LDS #$6000
                            0x10, 0xFF, 0x20, 0x02};  // STS $2002
    // clang-format on
    auto& r = machine.cpu.registers;
    r.nmiArmed = false;

    machine.step();
    check(r.y == 0x1234);
    machine.step();
    check(machine.bus.read16(0x2000) == 0x1234);
    machine.step();
    check(r.s == 0x6000);
    check(r.nmiArmed);
    machine.step();
    check(machine.bus.read16(0x2002) == 0x6000);
};

auto tReadModifyWrite = test("M6809/NEG, COM, INC, DEC, CLR and TST") = []
{
    auto machine = Machine {0x40, 0x40, 0x43, 0x4C, 0x4A, 0x4F, 0x4D};
    auto& r = machine.cpu.registers;

    r.a = 0x80;
    machine.step();
    check(r.a == 0x80);
    check(hasFlag(machine.cpu, overflow));
    check(hasFlag(machine.cpu, carry));

    r.a = 0x00;
    machine.step();
    check(r.a == 0x00);
    check(!hasFlag(machine.cpu, carry));
    check(hasFlag(machine.cpu, zero));

    r.a = 0x0F;
    machine.step();
    check(r.a == 0xF0);
    check(hasFlag(machine.cpu, carry));
    check(!hasFlag(machine.cpu, overflow));

    r.a = 0x7F;
    machine.step();
    check(r.a == 0x80);
    check(hasFlag(machine.cpu, overflow));

    machine.step();
    check(r.a == 0x7F);
    check(hasFlag(machine.cpu, overflow));

    r.cc = negative | overflow | carry;
    machine.step();
    check(r.a == 0x00);
    check(r.cc == zero);

    r.a = 0x80;
    r.cc = overflow | carry;
    machine.step();
    check(r.cc == (negative | carry));
};

auto tMemoryModify = test("M6809/Read-modify-write on memory") = []
{
    auto machine = Machine {0x7C, 0x20, 0x00, 0x0D, 0x10, 0x6F, 0x84};
    auto& r = machine.cpu.registers;
    machine.bus.memory[0x2000] = 0x41;
    machine.bus.memory[0x0010] = 0x00;
    r.x = 0x2001;
    machine.bus.memory[0x2001] = 0x99;

    check(machine.step() == 7);
    check(machine.bus.memory[0x2000] == 0x42);

    check(machine.step() == 6);
    check(hasFlag(machine.cpu, zero));

    check(machine.step() == 6);
    check(machine.bus.memory[0x2001] == 0x00);
};

auto tShifts = test("M6809/Shifts and rotates") = []
{
    auto machine = Machine {0x48, 0x49, 0x44, 0x46, 0x47, 0x58};
    auto& r = machine.cpu.registers;

    r.a = 0x40;
    machine.step();
    check(r.a == 0x80);
    check(hasFlag(machine.cpu, overflow));
    check(!hasFlag(machine.cpu, carry));

    r.a = 0x81;
    r.cc = carry;
    machine.step();
    check(r.a == 0x03);
    check(hasFlag(machine.cpu, carry));
    check(hasFlag(machine.cpu, overflow));

    r.a = 0x01;
    machine.step();
    check(r.a == 0x00);
    check(hasFlag(machine.cpu, carry));
    check(hasFlag(machine.cpu, zero));
    check(!hasFlag(machine.cpu, negative));

    r.a = 0x02;
    r.cc = carry;
    machine.step();
    check(r.a == 0x81);
    check(!hasFlag(machine.cpu, carry));
    check(hasFlag(machine.cpu, negative));

    r.a = 0x81;
    machine.step();
    check(r.a == 0xC0);
    check(hasFlag(machine.cpu, carry));

    r.b = 0x80;
    machine.step();
    check(r.b == 0x00);
    check(hasFlag(machine.cpu, carry));
    check(hasFlag(machine.cpu, overflow));
    check(hasFlag(machine.cpu, zero));
};

auto tDecimalAdjust = test("M6809/DAA") = []
{
    auto run = [](std::uint8_t a, std::uint8_t addend, std::uint8_t cc)
    {
        auto machine = Machine {0x8B, addend, 0x19};
        machine.cpu.registers.a = a;
        machine.cpu.registers.cc = cc;
        machine.step();
        machine.step();
        return machine.cpu.registers;
    };

    auto sum = run(0x09, 0x08, 0);
    check(sum.a == 0x17);
    check(!sum.flag(carry));

    auto overflowed = run(0x99, 0x01, 0);
    check(overflowed.a == 0x00);
    check(overflowed.flag(carry));
    check(overflowed.flag(zero));

    auto large = run(0x50, 0x50, 0);
    check(large.a == 0x00);
    check(large.flag(carry));

    auto carried = run(0x90, 0x90, 0);
    check(carried.a == 0x80);
    check(carried.flag(carry));
    check(carried.flag(negative));
};

auto tMultiplyAndExtend = test("M6809/MUL, SEX and ABX") = []
{
    auto machine = Machine {0x3D, 0x3D, 0x3D, 0x1D, 0x1D, 0x3A};
    auto& r = machine.cpu.registers;

    r.a = 0x0C;
    r.b = 0x0C;
    machine.step();
    check(r.d() == 0x0090);
    check(hasFlag(machine.cpu, carry));
    check(!hasFlag(machine.cpu, zero));

    r.a = 0x10;
    r.b = 0x10;
    machine.step();
    check(r.d() == 0x0100);
    check(!hasFlag(machine.cpu, carry));

    r.a = 0x00;
    machine.step();
    check(hasFlag(machine.cpu, zero));

    r.b = 0x80;
    machine.step();
    check(r.d() == 0xFF80);
    check(hasFlag(machine.cpu, negative));

    r.b = 0x00;
    r.a = 0x55;
    machine.step();
    check(r.d() == 0x0000);
    check(hasFlag(machine.cpu, zero));

    r.b = 0xFF;
    r.x = 0x1000;
    machine.step();
    check(r.x == 0x10FF);
};

auto tCcOperations = test("M6809/ANDCC and ORCC") = []
{
    auto machine = Machine {0x1A, 0x50, 0x1C, 0xEF};
    machine.step();
    check(machine.cpu.registers.cc == (irqMask | firqMask));
    machine.step();
    check(machine.cpu.registers.cc == firqMask);
};

auto tTransfer = test("M6809/TFR and EXG between same-size registers") = []
{
    auto machine =
        Machine {0x1F, 0x12, 0x1F, 0x89, 0x1E, 0x01, 0x1F, 0x8A, 0x1F, 0x05};
    auto& r = machine.cpu.registers;
    r.x = 0x1234;
    r.a = 0x55;
    r.b = 0x66;

    machine.step();
    check(r.y == 0x1234);

    machine.step();
    check(r.b == 0x55);

    r.setD(0xABCD);
    machine.step();
    check(r.x == 0xABCD);
    check(r.d() == 0x1234);

    r.a = 0x0F;
    machine.step();
    check(r.cc == 0x0F);

    r.setD(0x3000);
    machine.step();
    check(r.pc == 0x3000);
};

auto tMixedTransfer = test("M6809/TFR and EXG between mixed-size registers") = []
{
    auto machine = Machine {
        0x1F, 0x81, 0x1F, 0x19, 0x1E, 0x18, 0x1F, 0xB2, 0x1F, 0xC1, 0x1F, 0x1C};
    auto& r = machine.cpu.registers;
    r.a = 0x42;
    r.x = 0x9876;

    machine.step();
    check(r.x == 0xFF42);

    r.x = 0x9876;
    machine.step();
    check(r.b == 0x76);

    r.a = 0x11;
    machine.step();
    check(r.x == 0xFF11);
    check(r.a == 0x76);

    r.dp = 0x22;
    machine.step();
    check(r.y == 0xFF22);

    machine.step();
    check(r.x == 0xFFFF);

    auto before = r;
    machine.step();
    before.pc = r.pc;
    check(r == before);
};

auto tExchangeWithD = test("M6809/EXG between D and an accumulator") = []
{
    auto dFirst = Machine {0x1E, 0x08};
    dFirst.cpu.registers.setD(0x1FFB);
    check(dFirst.step() == 8);
    check(dFirst.cpu.registers.d() == 0xFF1F);

    auto aFirst = Machine {0x1E, 0x80};
    aFirst.cpu.registers.setD(0x7A09);
    aFirst.step();
    check(aFirst.cpu.registers.d() == 0x097A);
};

auto tTransferToS = test("M6809/TFR to S arms NMI") = []
{
    auto machine = Machine {0x1F, 0x14};
    machine.cpu.registers.nmiArmed = false;
    machine.cpu.registers.x = 0x4000;
    machine.step();
    check(machine.cpu.registers.s == 0x4000);
    check(machine.cpu.registers.nmiArmed);
};

auto tPushPull = test("M6809/PSHS and PULS order and cycles") = []
{
    auto machine = Machine {0x34, 0xFF, 0x35, 0x7F};
    auto& r = machine.cpu.registers;
    r.a = 0x01;
    r.b = 0x02;
    r.dp = 0x03;
    r.x = 0x0405;
    r.y = 0x0607;
    r.u = 0x0809;
    r.cc = 0x0A;

    check(machine.step() == 5 + 12);
    check(r.s == stackTop - 12);

    auto& memory = machine.bus.memory;
    auto at = r.s;
    check(memory[at] == 0x0A);
    check(memory[at + 1] == 0x01);
    check(memory[at + 2] == 0x02);
    check(memory[at + 3] == 0x03);
    check(machine.bus.read16(static_cast<std::uint16_t>(at + 4)) == 0x0405);
    check(machine.bus.read16(static_cast<std::uint16_t>(at + 6)) == 0x0607);
    check(machine.bus.read16(static_cast<std::uint16_t>(at + 8)) == 0x0809);
    check(machine.bus.read16(static_cast<std::uint16_t>(at + 10)) == 0x1002);

    r.a = 0;
    r.b = 0;
    r.x = 0;
    r.u = 0;
    check(machine.step() == 5 + 10);
    check(r.a == 0x01);
    check(r.b == 0x02);
    check(r.x == 0x0405);
    check(r.u == 0x0809);
    check(r.s == stackTop - 2);
};

auto tUserStack = test("M6809/PSHU and PULU, PULU S arms NMI") = []
{
    auto machine = Machine {0x36, 0x46, 0x37, 0x46};
    auto& r = machine.cpu.registers;
    r.nmiArmed = false;
    r.a = 0x12;
    r.b = 0x34;
    r.s = 0x5678;

    check(machine.step() == 5 + 4);
    check(r.u == 0x7000 - 4);
    check(machine.bus.read16(static_cast<std::uint16_t>(r.u + 2)) == 0x5678);

    r.s = 0;
    check(machine.step() == 5 + 4);
    check(r.s == 0x5678);
    check(r.nmiArmed);
};

auto tBranches = test("M6809/Short branches") = []
{
    struct Case
    {
        std::uint8_t opcode;
        std::uint8_t flags;
        bool taken;
    };

    // clang-format off
    auto cases = std::initializer_list<Case> {
        {0x20, 0, true},
        {0x21, 0, false},
        {0x22, 0, true},
        {0x22, zero, false},
        {0x23, carry, true},
        {0x24, carry, false},
        {0x25, carry, true},
        {0x26, zero, false},
        {0x27, zero, true},
        {0x28, overflow, false},
        {0x29, overflow, true},
        {0x2A, negative, false},
        {0x2B, negative, true},
        {0x2C, negative | overflow, true},
        {0x2C, negative, false},
        {0x2D, overflow, true},
        {0x2E, 0, true},
        {0x2E, zero, false},
        {0x2F, zero, true},
        {0x2F, negative, true},
        {0x2F, 0, false},
    };
    // clang-format on

    for (auto& c: cases)
    {
        auto machine = Machine {c.opcode, 0xFC};
        machine.cpu.registers.cc = c.flags;
        check(machine.step() == 3);
        auto expected = c.taken ? programStart - 2 : programStart + 2;
        check(machine.cpu.registers.pc == expected);
    }
};

auto tLongBranches = test("M6809/Long branches and subroutines") = []
{
    auto taken = Machine {0x10, 0x27, 0x10, 0x00};
    taken.cpu.registers.cc = zero;
    check(taken.step() == 6);
    check(taken.cpu.registers.pc == programStart + 4 + 0x1000);

    auto notTaken = Machine {0x10, 0x27, 0x10, 0x00};
    check(notTaken.step() == 5);
    check(notTaken.cpu.registers.pc == programStart + 4);

    auto never = Machine {0x10, 0x21, 0x10, 0x00};
    check(never.step() == 5);

    auto always = Machine {0x16, 0xFF, 0xFD};
    check(always.step() == 5);
    check(always.cpu.registers.pc == programStart);

    auto subroutine = Machine {0x17, 0x00, 0x10};
    check(subroutine.step() == 9);
    check(subroutine.cpu.registers.pc == programStart + 3 + 0x10);
    check(subroutine.bus.read16(stackTop - 2) == programStart + 3);

    auto shortCall = Machine {0x8D, 0x10};
    check(shortCall.step() == 7);
    check(shortCall.cpu.registers.pc == programStart + 2 + 0x10);
    shortCall.bus.memory[programStart + 0x12] = 0x39;
    check(shortCall.step() == 5);
    check(shortCall.cpu.registers.pc == programStart + 2);
    check(shortCall.cpu.registers.s == stackTop);
};

auto tJumps = test("M6809/JMP and JSR addressing") = []
{
    auto jump = Machine {0x6E, 0x84};
    jump.cpu.registers.x = 0x3000;
    check(jump.step() == 3);
    check(jump.cpu.registers.pc == 0x3000);

    auto call = Machine {0xAD, 0x98, 0x02};
    call.cpu.registers.x = 0x3000;
    call.bus.setVector(0x3002, 0x4000);
    check(call.step() == 7 + 1 + 3);
    check(call.cpu.registers.pc == 0x4000);
    check(call.bus.read16(stackTop - 2) == programStart + 3);
};

auto tLoadEffectiveAddress = test("M6809/LEA flags") = []
{
    auto machine = Machine {0x30, 0x1F, 0x31, 0x21, 0x32, 0x7F, 0x33, 0x61};
    auto& r = machine.cpu.registers;
    r.x = 0x0001;
    r.y = 0x1000;
    r.nmiArmed = false;

    check(machine.step() == 5);
    check(r.x == 0x0000);
    check(hasFlag(machine.cpu, zero));

    machine.step();
    check(r.y == 0x1001);
    check(!hasFlag(machine.cpu, zero));

    r.cc = 0;
    machine.step();
    check(r.s == stackTop - 1);
    check(r.cc == 0);
    check(r.nmiArmed);

    machine.step();
    check(r.u == stackTop);
    check(r.cc == 0);
};

auto tUndocumentedAliases = test("M6809/Undocumented opcodes") = []
{
    auto negate = Machine {0x41};
    negate.cpu.registers.a = 0x01;
    check(negate.step() == 2);
    check(negate.cpu.registers.a == 0xFF);

    // 42: NEG with carry clear, COM with carry set.
    auto negateOrComplement = Machine {0x42, 0x42};
    negateOrComplement.cpu.registers.a = 0x01;
    negateOrComplement.step();
    check(negateOrComplement.cpu.registers.a == 0xFF);
    check(hasFlag(negateOrComplement.cpu, carry));
    negateOrComplement.step();
    check(negateOrComplement.cpu.registers.a == 0x00);

    // 4E: CLR that keeps C.
    auto clearA = Machine {0x4E};
    clearA.cpu.registers.a = 0x12;
    clearA.cpu.registers.cc = carry | negative;
    clearA.step();
    check(clearA.cpu.registers.a == 0x00);
    check(clearA.cpu.registers.cc == (zero | carry));

    // 4B: DEC that sets C unless the value was 0.
    auto decrementA = Machine {0x4B, 0x4B};
    decrementA.cpu.registers.a = 0x01;
    decrementA.step();
    check(decrementA.cpu.registers.a == 0x00);
    check(hasFlag(decrementA.cpu, carry));
    check(hasFlag(decrementA.cpu, zero));
    decrementA.step();
    check(decrementA.cpu.registers.a == 0xFF);
    check(!hasFlag(decrementA.cpu, carry));

    auto storeImmediate = Machine {0x87, 0x00, 0x8F, 0x00, 0x00};
    storeImmediate.cpu.registers.a = 0x99;
    storeImmediate.cpu.registers.x = 0x1234;
    check(storeImmediate.step() == 2);
    check(storeImmediate.bus.memory[programStart + 1] == 0x00);
    check(storeImmediate.cpu.registers.pc == programStart + 2);
    check(hasFlag(storeImmediate.cpu, negative));
    check(storeImmediate.step() == 3);
    check(storeImmediate.bus.memory[programStart + 4] == 0x34);
    check(storeImmediate.cpu.registers.pc == programStart + 5);

    auto andCc = Machine {0x38, 0x0F};
    andCc.cpu.registers.cc = 0xFF;
    check(andCc.step() == 4);
    check(andCc.cpu.registers.cc == 0x0F);

    auto shiftCc = Machine {0x18, 0xFF};
    shiftCc.cpu.registers.cc = 0x15;
    check(shiftCc.step() == 2);
    check(shiftCc.cpu.registers.cc == 0x2A);
    check(shiftCc.cpu.registers.pc == programStart + 1);

    // 3E stacks everything as it is and jumps through the reset vector.
    auto resetTrap = Machine {0x3E};
    resetTrap.bus.setVector(0xFFFE, 0x4000);
    resetTrap.cpu.registers.cc = carry;
    check(resetTrap.step() == 19);
    check(resetTrap.cpu.registers.pc == 0x4000);
    check(resetTrap.cpu.registers.cc == carry);
    check(resetTrap.cpu.registers.s == stackTop - 12);

    // A page prefix on a page-1 opcode just adds its cycle.
    auto prefixed = Machine {0x10, 0x12};
    check(prefixed.step() == 3);
    check(prefixed.cpu.registers.pc == programStart + 2);

    auto stuck = Machine {0x14};
    stuck.step();
    check(stuck.cpu.isWaiting());
    check(stuck.cpu.run(1000) == 1000);
    check(stuck.cpu.registers.pc == programStart + 1);
};
} // namespace M6809InstructionTests
