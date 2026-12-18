#include "Common.h"

namespace Z80InstructionTests
{
using namespace nano;
using namespace Z80Testing;
using namespace Emulate::CPU;

int cyclesOf(std::initializer_list<std::uint8_t> program)
{
    auto machine = Machine {program};
    machine.cpu.registers.setHL(0x2000);
    machine.cpu.registers.ix = 0x2000;
    machine.cpu.registers.iy = 0x2000;
    machine.cpu.registers.setBC(0x0002);
    return machine.cpu.step();
}

int cyclesWithFlags(std::initializer_list<std::uint8_t> program, std::uint8_t flags)
{
    auto machine = Machine {program};
    machine.cpu.registers.f = flags;
    return machine.cpu.step();
}

auto tBasicCycles = test("Z80/Cycles/unprefixed counts") = []
{
    check(cyclesOf({0x00}) == 4);
    check(cyclesOf({0x41}) == 4);
    check(cyclesOf({0x46}) == 7);
    check(cyclesOf({0x36, 0x12}) == 10);
    check(cyclesOf({0x34}) == 11);
    check(cyclesOf({0x21, 0x00, 0x10}) == 10);
    check(cyclesOf({0x2A, 0x00, 0x10}) == 16);
    check(cyclesOf({0x3A, 0x00, 0x10}) == 13);
    check(cyclesOf({0x09}) == 11);
    check(cyclesOf({0x03}) == 6);
    check(cyclesOf({0xE3}) == 19);
    check(cyclesOf({0xF9}) == 6);
    check(cyclesOf({0xCD, 0x00, 0x10}) == 17);
    check(cyclesOf({0xC9}) == 10);
    check(cyclesOf({0xC5}) == 11);
    check(cyclesOf({0xC1}) == 10);
    check(cyclesOf({0xFF}) == 11);
    check(cyclesOf({0x18, 0x00}) == 12);
    check(cyclesOf({0xD3, 0x01}) == 11);
    check(cyclesOf({0xDB, 0x01}) == 11);
    check(cyclesOf({0xD9}) == 4);
    check(cyclesOf({0x08}) == 4);
};

auto tPrefixedCycles = test("Z80/Cycles/CB, ED, DD and DDCB counts") = []
{
    check(cyclesOf({0xCB, 0x00}) == 8);
    check(cyclesOf({0xCB, 0x06}) == 15);
    check(cyclesOf({0xCB, 0x46}) == 12);
    check(cyclesOf({0xCB, 0xC6}) == 15);

    check(cyclesOf({0xED, 0x44}) == 8);
    check(cyclesOf({0xED, 0x4A}) == 15);
    check(cyclesOf({0xED, 0x43, 0x00, 0x10}) == 20);
    check(cyclesOf({0xED, 0x57}) == 9);
    check(cyclesOf({0xED, 0x6F}) == 18);
    check(cyclesOf({0xED, 0x78}) == 12);
    check(cyclesOf({0xED, 0x45}) == 14);
    check(cyclesOf({0xED, 0x00}) == 8);
    check(cyclesOf({0xED, 0xA0}) == 16);
    check(cyclesOf({0xED, 0xB0}) == 21);

    check(cyclesOf({0xDD, 0x21, 0x00, 0x10}) == 14);
    check(cyclesOf({0xDD, 0x7E, 0x05}) == 19);
    check(cyclesOf({0xDD, 0x77, 0x05}) == 19);
    check(cyclesOf({0xDD, 0x36, 0x05, 0x99}) == 19);
    check(cyclesOf({0xDD, 0x34, 0x05}) == 23);
    check(cyclesOf({0xDD, 0x86, 0x05}) == 19);
    check(cyclesOf({0xDD, 0x09}) == 15);
    check(cyclesOf({0xDD, 0x23}) == 10);
    check(cyclesOf({0xDD, 0xE5}) == 15);
    check(cyclesOf({0xDD, 0xE1}) == 14);
    check(cyclesOf({0xDD, 0xE3}) == 23);
    check(cyclesOf({0xDD, 0xE9}) == 8);
    check(cyclesOf({0xDD, 0xF9}) == 10);
    check(cyclesOf({0xDD, 0x2A, 0x00, 0x10}) == 20);
    check(cyclesOf({0xDD, 0x26, 0x01}) == 11);
    check(cyclesOf({0xDD, 0x44}) == 8);
    check(cyclesOf({0xDD, 0x00}) == 8);
    check(cyclesOf({0xFD, 0xCB, 0x05, 0x46}) == 20);
    check(cyclesOf({0xFD, 0xCB, 0x05, 0x06}) == 23);
    check(cyclesOf({0xDD, 0xFD, 0x00}) == 12);
};

auto tConditionalCycles = test("Z80/Cycles/taken and not-taken branches") = []
{
    auto zero = Z80Flags::zero;
    auto none = std::uint8_t {0};

    check(cyclesWithFlags({0xCC, 0x00, 0x10}, zero) == 17);
    check(cyclesWithFlags({0xCC, 0x00, 0x10}, none) == 10);
    check(cyclesWithFlags({0xC8}, zero) == 11);
    check(cyclesWithFlags({0xC8}, none) == 5);
    check(cyclesWithFlags({0xCA, 0x00, 0x10}, zero) == 10);
    check(cyclesWithFlags({0xCA, 0x00, 0x10}, none) == 10);
    check(cyclesWithFlags({0x28, 0x10}, zero) == 12);
    check(cyclesWithFlags({0x28, 0x10}, none) == 7);

    auto loop = Machine {0x10, 0xFE};
    loop.cpu.registers.b = 2;
    check(loop.cpu.step() == 13);
    check(loop.cpu.registers.pc == 0);
    check(loop.cpu.step() == 8);
    check(loop.cpu.registers.pc == 2);
};

auto tAddFlags = test("Z80/Flags/ADD sets H, V, C and copies bits 3 and 5") = []
{
    auto machine = Machine {0xC6, 0x01, 0xC6, 0x28};
    machine.cpu.registers.a = 0x7F;
    machine.cpu.step();

    check(machine.cpu.registers.a == 0x80);
    check(machine.cpu.registers.f
          == (Z80Flags::sign | Z80Flags::halfCarry | Z80Flags::parityOverflow));

    machine.cpu.step();
    check(machine.cpu.registers.a == 0xA8);
    check(machine.cpu.registers.f == (Z80Flags::sign | Z80Flags::y | Z80Flags::x));
};

auto tCompareTakesXYFromOperand =
    test("Z80/Flags/CP takes bits 3 and 5 from the operand") = []
{
    auto machine = Machine {0xFE, 0x28};
    machine.cpu.registers.a = 0x28;
    machine.cpu.step();

    check(machine.cpu.registers.a == 0x28);
    check(machine.cpu.registers.f
          == (Z80Flags::zero | Z80Flags::subtract | Z80Flags::y | Z80Flags::x));

    auto other = Machine {0xFE, 0x00};
    other.cpu.registers.a = 0x28;
    other.cpu.step();
    check((other.cpu.registers.f & Z80Flags::undocumented) == 0);
};

auto tSubtractFlags = test("Z80/Flags/SUB borrows into C and H, sets N") = []
{
    auto machine = Machine {0xD6, 0x01};
    machine.cpu.registers.a = 0x80;
    machine.cpu.step();

    check(machine.cpu.registers.a == 0x7F);
    check(hasFlag(machine.cpu, Z80Flags::parityOverflow));
    check(hasFlag(machine.cpu, Z80Flags::halfCarry));
    check(hasFlag(machine.cpu, Z80Flags::subtract));
    check(!hasFlag(machine.cpu, Z80Flags::carry));
};

auto tIncrementDecrement =
    test("Z80/Flags/INC and DEC keep carry, flag overflow") = []
{
    auto machine = Machine {0x37, 0x04, 0x05};
    machine.cpu.registers.b = 0x7F;

    machine.cpu.step();
    machine.cpu.step();
    check(machine.cpu.registers.b == 0x80);
    check(hasFlag(machine.cpu, Z80Flags::parityOverflow));
    check(hasFlag(machine.cpu, Z80Flags::halfCarry));
    check(hasFlag(machine.cpu, Z80Flags::carry));
    check(!hasFlag(machine.cpu, Z80Flags::subtract));

    machine.cpu.step();
    check(machine.cpu.registers.b == 0x7F);
    check(hasFlag(machine.cpu, Z80Flags::parityOverflow));
    check(hasFlag(machine.cpu, Z80Flags::halfCarry));
    check(hasFlag(machine.cpu, Z80Flags::subtract));
    check(hasFlag(machine.cpu, Z80Flags::carry));
};

std::uint8_t adjust(std::uint8_t a, std::uint8_t flags, std::uint8_t& flagsOut)
{
    auto machine = Machine {0x27};
    machine.cpu.registers.a = a;
    machine.cpu.registers.f = flags;
    machine.cpu.step();
    flagsOut = machine.cpu.registers.f;
    return machine.cpu.registers.a;
}

auto tDecimalAdjust = test("Z80/DAA corrects after addition and subtraction") = []
{
    auto flags = std::uint8_t {0};

    // 0x09 + 0x08 = 0x11 with H set.
    check(adjust(0x11, Z80Flags::halfCarry, flags) == 0x17);
    check((flags & Z80Flags::carry) == 0);

    // 0x99 + 0x01 = 0x9A.
    check(adjust(0x9A, 0, flags) == 0x00);
    check((flags & (Z80Flags::carry | Z80Flags::zero))
          == (Z80Flags::carry | Z80Flags::zero));

    // 0x10 - 0x01 = 0x0F with H and N set.
    check(adjust(0x0F, Z80Flags::halfCarry | Z80Flags::subtract, flags) == 0x09);
    check((flags & Z80Flags::subtract) != 0);
    check((flags & Z80Flags::halfCarry) == 0);
};

auto tNegate = test("Z80/NEG and its ED mirrors") = []
{
    for (auto opcode: {0x44, 0x4C, 0x54, 0x5C, 0x64, 0x6C, 0x74, 0x7C})
    {
        auto machine = Machine {0xED, static_cast<std::uint8_t>(opcode)};
        machine.cpu.registers.a = 0x80;
        check(machine.cpu.step() == 8);
        check(machine.cpu.registers.a == 0x80);
        check(hasFlag(machine.cpu, Z80Flags::parityOverflow));
        check(hasFlag(machine.cpu, Z80Flags::carry));
        check(hasFlag(machine.cpu, Z80Flags::subtract));
    }
};

auto tScfUsesQ = test("Z80/Flags/SCF takes bits 3 and 5 through Q") = []
{
    // After a flag-writing instruction, bits 3 and 5 come from A alone.
    auto afterAlu = Machine {0xB7, 0x37};
    afterAlu.cpu.registers.a = 0x00;
    afterAlu.cpu.step();
    afterAlu.cpu.registers.a = 0x28;
    afterAlu.cpu.step();
    check((afterAlu.cpu.registers.f & Z80Flags::undocumented) == 0x28);

    // After one that left the flags alone, they are ORed with the old flags.
    auto afterLoad = Machine {0x00, 0x37};
    afterLoad.cpu.registers.f = Z80Flags::x;
    afterLoad.cpu.registers.a = 0x20;
    afterLoad.cpu.step();
    afterLoad.cpu.step();
    check((afterLoad.cpu.registers.f & Z80Flags::undocumented) == 0x28);

    // Whereas straight after OR A, the stale flag bit 3 is dropped.
    auto stale = Machine {0xF6, 0x00, 0x37};
    stale.cpu.registers.a = 0x08;
    stale.cpu.step();
    stale.cpu.registers.a = 0x20;
    stale.cpu.step();
    check((stale.cpu.registers.f & Z80Flags::undocumented) == 0x20);
};

auto tCcf = test("Z80/Flags/CCF moves the old carry into H") = []
{
    auto machine = Machine {0x37, 0x3F, 0x3F};
    machine.cpu.step();
    machine.cpu.step();
    check(!hasFlag(machine.cpu, Z80Flags::carry));
    check(hasFlag(machine.cpu, Z80Flags::halfCarry));

    machine.cpu.step();
    check(hasFlag(machine.cpu, Z80Flags::carry));
    check(!hasFlag(machine.cpu, Z80Flags::halfCarry));
};

auto tBitMemoryUsesMemptr =
    test("Z80/Flags/BIT n,(HL) takes bits 3 and 5 from MEMPTR") = []
{
    // LD A,(2800h) leaves MEMPTR at 2801h; BIT 0,(HL) then shows 28h.
    auto machine = Machine {0x3A, 0x00, 0x28, 0xCB, 0x46};
    machine.cpu.registers.setHL(0x1000);
    machine.cpu.step();
    check(machine.cpu.registers.memptr == 0x2801);

    machine.cpu.step();
    check((machine.cpu.registers.f & Z80Flags::undocumented) == 0x28);
    check(hasFlag(machine.cpu, Z80Flags::zero));
    check(hasFlag(machine.cpu, Z80Flags::halfCarry));

    // BIT n,r takes them from the register.
    auto reg = Machine {0xCB, 0x78};
    reg.cpu.registers.b = 0x88;
    reg.cpu.step();
    check((reg.cpu.registers.f & Z80Flags::undocumented) == 0x08);
    check(hasFlag(reg.cpu, Z80Flags::sign));
    check(!hasFlag(reg.cpu, Z80Flags::zero));
};

auto tIndexedBitUsesAddress =
    test("Z80/Flags/BIT n,(IX+d) takes bits 3 and 5 from the address") = []
{
    auto machine = Machine {0xDD, 0xCB, 0x02, 0x46};
    machine.cpu.registers.ix = 0x27FE;
    machine.cpu.step();

    check(machine.cpu.registers.memptr == 0x2800);
    check((machine.cpu.registers.f & Z80Flags::undocumented) == 0x28);
};

auto tMemptr = test("Z80/MEMPTR follows jumps, calls and port accesses") = []
{
    auto machine = Machine {0xC3, 0x00, 0x10};
    machine.bus.load(0x1000, {0xD3, 0x7F, 0x02, 0x09, 0xED, 0x78});
    machine.cpu.registers.a = 0x12;
    machine.cpu.registers.setBC(0x3456);
    machine.cpu.registers.setHL(0x4000);

    machine.cpu.step();
    check(machine.cpu.registers.memptr == 0x1000);

    machine.cpu.step();
    check(machine.bus.outputs.back() == PortWrite {0x127F, 0x12});
    check(machine.cpu.registers.memptr == 0x1280);

    machine.cpu.step();
    check(machine.cpu.registers.memptr == 0x1257);

    machine.cpu.step();
    check(machine.cpu.registers.memptr == 0x4001);

    machine.cpu.step();
    check(machine.bus.inputPorts.back() == 0x3456);
    check(machine.cpu.registers.memptr == 0x3457);
};

auto tRefreshRegister = test("Z80/R counts M1 cycles and keeps bit 7") = []
{
    // NOP; RLC B; LD IX,0; RLC (IX+0); LD R,A.
    auto machine = Machine {};
    machine.bus.load(0, {0x00, 0xCB, 0x00, 0xDD, 0x21, 0x00, 0x00});
    machine.bus.load(7, {0xDD, 0xCB, 0x00, 0x06, 0xED, 0x4F});
    machine.cpu.registers.r = 0xFE;

    machine.cpu.step();
    check(machine.cpu.registers.r == 0xFF);

    machine.cpu.step();
    check(machine.cpu.registers.r == 0x81);

    machine.cpu.step();
    check(machine.cpu.registers.r == 0x83);

    machine.cpu.step();
    check(machine.cpu.registers.r == 0x85);

    machine.cpu.registers.a = 0x7F;
    machine.cpu.step();
    check(machine.cpu.registers.r == 0x7F);
};

auto tLoadAFromRefresh = test("Z80/LD A,R and LD A,I copy IFF2 to P/V") = []
{
    auto machine = Machine {0xED, 0x5F, 0xED, 0x57};
    machine.cpu.registers.r = 0x40;
    machine.cpu.registers.i = 0x00;
    machine.cpu.registers.iff2 = true;

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x42);
    check(hasFlag(machine.cpu, Z80Flags::parityOverflow));

    machine.cpu.registers.iff2 = false;
    machine.cpu.step();
    check(machine.cpu.registers.a == 0x00);
    check(hasFlag(machine.cpu, Z80Flags::zero));
    check(!hasFlag(machine.cpu, Z80Flags::parityOverflow));
};

auto tIndexHalves = test("Z80/Undocumented/IXH, IXL, IYH and IYL") = []
{
    // LD IXH,12h; LD IXL,34h; LD A,IXH; ADD A,IXL; LD IYL,A; INC IYH.
    auto machine = Machine {};
    machine.bus.load(0, {0xDD, 0x26, 0x12, 0xDD, 0x2E, 0x34, 0xDD, 0x7C});
    machine.bus.load(8, {0xDD, 0x85, 0xFD, 0x6F, 0xFD, 0x24});
    machine.cpu.registers.iy = 0x0000;

    for (auto count = 0; count < 6; ++count)
        machine.cpu.step();

    check(machine.cpu.registers.ix == 0x1234);
    check(machine.cpu.registers.a == 0x46);
    check(machine.cpu.registers.iy == 0x0146);
    check(machine.cpu.registers.hl() == 0x0000);
};

auto tIndexedMemoryUsesPlainRegisters =
    test("Z80/Undocumented/LD H,(IX+d) loads H, not IXH") = []
{
    auto machine = Machine {0xDD, 0x66, 0x01, 0xDD, 0x75, 0x02};
    machine.cpu.registers.ix = 0x3000;
    machine.cpu.registers.l = 0x55;
    machine.bus.memory[0x3001] = 0xAB;

    machine.cpu.step();
    check(machine.cpu.registers.h == 0xAB);
    check(machine.cpu.registers.ix == 0x3000);

    machine.cpu.step();
    check(machine.bus.memory[0x3002] == 0x55);
};

auto tIndexedBitStoresRegister =
    test("Z80/Undocumented/DDCB forms also copy the result to a register") = []
{
    // RLC (IX-1),B and SET 7,(IY+0),A.
    auto machine = Machine {0xDD, 0xCB, 0xFF, 0x00, 0xFD, 0xCB, 0x00, 0xFF};
    machine.cpu.registers.ix = 0x3001;
    machine.cpu.registers.iy = 0x3002;
    machine.bus.memory[0x3000] = 0x81;
    machine.bus.memory[0x3002] = 0x01;

    machine.cpu.step();
    check(machine.bus.memory[0x3000] == 0x03);
    check(machine.cpu.registers.b == 0x03);
    check(hasFlag(machine.cpu, Z80Flags::carry));

    machine.cpu.step();
    check(machine.bus.memory[0x3002] == 0x81);
    check(machine.cpu.registers.a == 0x81);
};

auto tShiftLeftLogical = test("Z80/Undocumented/SLL shifts a 1 into bit 0") = []
{
    auto machine = Machine {0xCB, 0x37};
    machine.cpu.registers.a = 0x80;
    machine.cpu.step();

    check(machine.cpu.registers.a == 0x01);
    check(hasFlag(machine.cpu, Z80Flags::carry));
};

auto tInOutC = test("Z80/Undocumented/IN F,(C) and OUT (C),0") = []
{
    auto machine = Machine {0xED, 0x70, 0xED, 0x71};
    machine.cpu.registers.setBC(0x1234);
    machine.cpu.registers.a = 0x99;
    machine.bus.inputs[0x34] = 0x00;

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x99);
    check(hasFlag(machine.cpu, Z80Flags::zero));
    check(hasFlag(machine.cpu, Z80Flags::parityOverflow));

    machine.cpu.step();
    check(machine.bus.outputs.back() == PortWrite {0x1234, 0x00});
};

auto tPrefixBeforeOtherOpcodes =
    test("Z80/Undocumented/DD before a non-HL opcode") = []
{
    // DD LD B,n is LD B,n; DD EX DE,HL still swaps DE and HL; DD ED is ED.
    auto machine = Machine {0xDD, 0x06, 0x42, 0xDD, 0xEB, 0xDD, 0xED, 0x44};
    machine.cpu.registers.setHL(0x1111);
    machine.cpu.registers.setDE(0x2222);
    machine.cpu.registers.ix = 0x3333;
    machine.cpu.registers.a = 0x01;

    check(machine.cpu.step() == 11);
    check(machine.cpu.registers.b == 0x42);

    machine.cpu.step();
    check(machine.cpu.registers.hl() == 0x2222);
    check(machine.cpu.registers.ix == 0x3333);

    check(machine.cpu.step() == 12);
    check(machine.cpu.registers.a == 0xFF);
};

auto tExchanges = test("Z80/EX AF,AF', EXX and EX (SP),IX") = []
{
    auto machine = Machine {0x08, 0xD9, 0xDD, 0xE3};
    machine.cpu.registers.setAF(0x1234);
    machine.cpu.registers.afAlternate = 0x5678;
    machine.cpu.registers.setBC(0x1111);
    machine.cpu.registers.bcAlternate = 0x2222;
    machine.cpu.registers.ix = 0xABCD;
    machine.bus.memory[0xF000] = 0x34;
    machine.bus.memory[0xF001] = 0x12;

    machine.cpu.step();
    check(machine.cpu.registers.af() == 0x5678);
    check(machine.cpu.registers.afAlternate == 0x1234);

    machine.cpu.step();
    check(machine.cpu.registers.bc() == 0x2222);
    check(machine.cpu.registers.bcAlternate == 0x1111);

    machine.cpu.step();
    check(machine.cpu.registers.ix == 0x1234);
    check(machine.cpu.registers.memptr == 0x1234);
    check(machine.bus.memory[0xF000] == 0xCD);
    check(machine.bus.memory[0xF001] == 0xAB);
};

auto tSixteenBitArithmetic = test("Z80/ADC HL and SBC HL set all flags") = []
{
    auto machine = Machine {0xED, 0x5A, 0xED, 0x52};
    machine.cpu.registers.setHL(0x7FFF);
    machine.cpu.registers.setDE(0x0000);
    machine.cpu.registers.f = Z80Flags::carry;

    machine.cpu.step();
    check(machine.cpu.registers.hl() == 0x8000);
    check(hasFlag(machine.cpu, Z80Flags::sign));
    check(hasFlag(machine.cpu, Z80Flags::parityOverflow));
    check(hasFlag(machine.cpu, Z80Flags::halfCarry));
    check(!hasFlag(machine.cpu, Z80Flags::carry));
    check(machine.cpu.registers.memptr == 0x8000);

    machine.cpu.registers.setDE(0x8000);
    machine.cpu.step();
    check(machine.cpu.registers.hl() == 0x0000);
    check(hasFlag(machine.cpu, Z80Flags::zero));
    check(hasFlag(machine.cpu, Z80Flags::subtract));
};

auto tRotateDigits = test("Z80/RLD and RRD rotate nibbles through A") = []
{
    auto machine = Machine {0xED, 0x6F, 0xED, 0x67};
    machine.cpu.registers.setHL(0x3000);
    machine.cpu.registers.a = 0x7A;
    machine.bus.memory[0x3000] = 0x31;

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x73);
    check(machine.bus.memory[0x3000] == 0x1A);

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x7A);
    check(machine.bus.memory[0x3000] == 0x31);
};

auto tLoadRepeat = test("Z80/Block/LDIR repeats one byte per step") = []
{
    auto machine = Machine {0xED, 0xB0};
    machine.bus.load(0x3000, {0x11, 0x22, 0x33});
    machine.cpu.registers.setHL(0x3000);
    machine.cpu.registers.setDE(0x4000);
    machine.cpu.registers.setBC(3);

    check(machine.cpu.step() == 21);
    check(machine.cpu.registers.pc == 0);
    check(machine.cpu.registers.memptr == 1);
    check(hasFlag(machine.cpu, Z80Flags::parityOverflow));

    check(machine.cpu.step() == 21);
    check(machine.cpu.step() == 16);
    check(machine.cpu.registers.pc == 2);
    check(machine.cpu.registers.bc() == 0);
    check(!hasFlag(machine.cpu, Z80Flags::parityOverflow));
    check(machine.bus.memory[0x4000] == 0x11);
    check(machine.bus.memory[0x4002] == 0x33);
    check(machine.cpu.registers.hl() == 0x3003);
    check(machine.cpu.registers.de() == 0x4003);
};

auto tLoadFlags = test("Z80/Block/LDI bits 3 and 5 come from A plus the byte") = []
{
    auto machine = Machine {0xED, 0xA0};
    machine.bus.memory[0x3000] = 0x06;
    machine.cpu.registers.setHL(0x3000);
    machine.cpu.registers.setDE(0x4000);
    machine.cpu.registers.setBC(1);
    machine.cpu.registers.a = 0x04;

    machine.cpu.step();

    // 04 + 06 = 0A: bit 3 gives X, bit 1 gives Y.
    check((machine.cpu.registers.f & Z80Flags::undocumented)
          == (Z80Flags::x | Z80Flags::y));
    check(!hasFlag(machine.cpu, Z80Flags::parityOverflow));
};

auto tRepeatFlagsFromPc = test("Z80/Block/repeating takes bits 3 and 5 from PC") = []
{
    auto machine = Machine {};
    machine.bus.load(0x2800, {0xED, 0xB0});
    machine.cpu.registers.pc = 0x2800;
    machine.cpu.registers.setHL(0x3000);
    machine.cpu.registers.setDE(0x4000);
    machine.cpu.registers.setBC(2);

    machine.cpu.step();
    check(machine.cpu.registers.pc == 0x2800);
    check((machine.cpu.registers.f & Z80Flags::undocumented) == 0x28);
    check(machine.cpu.registers.memptr == 0x2801);
};

auto tCompareRepeat = test("Z80/Block/CPIR stops on a match") = []
{
    auto machine = Machine {0xED, 0xB1};
    machine.bus.load(0x3000, {0x01, 0x02, 0x03, 0x04});
    machine.cpu.registers.setHL(0x3000);
    machine.cpu.registers.setBC(4);
    machine.cpu.registers.a = 0x03;

    check(machine.cpu.step() == 21);
    check(machine.cpu.step() == 21);
    check(machine.cpu.step() == 16);
    check(machine.cpu.registers.pc == 2);
    check(machine.cpu.registers.hl() == 0x3003);
    check(machine.cpu.registers.bc() == 1);
    check(hasFlag(machine.cpu, Z80Flags::zero));
    check(hasFlag(machine.cpu, Z80Flags::parityOverflow));
    check(hasFlag(machine.cpu, Z80Flags::subtract));
};

auto tInputRepeat = test("Z80/Block/INIR reads ports with B on the high byte") = []
{
    auto machine = Machine {0xED, 0xB2};
    machine.bus.inputs[0x10] = 0x5A;
    machine.cpu.registers.setBC(0x0210);
    machine.cpu.registers.setHL(0x3000);

    check(machine.cpu.step() == 21);
    check(machine.cpu.step() == 16);
    check(machine.bus.inputPorts.size() == 2);
    check(machine.bus.inputPorts[0] == 0x0210);
    check(machine.bus.inputPorts[1] == 0x0110);
    check(machine.bus.memory[0x3001] == 0x5A);
    check(machine.cpu.registers.b == 0);
    check(hasFlag(machine.cpu, Z80Flags::zero));
};

auto tOutputRepeat = test("Z80/Block/OTIR decrements B before the port write") = []
{
    auto machine = Machine {0xED, 0xB3};
    machine.bus.load(0x3000, {0xAA, 0xBB});
    machine.cpu.registers.setBC(0x0220);
    machine.cpu.registers.setHL(0x3000);

    machine.cpu.step();
    machine.cpu.step();
    check(machine.bus.outputs.size() == 2);
    check(machine.bus.outputs[0] == PortWrite {0x0120, 0xAA});
    check(machine.bus.outputs[1] == PortWrite {0x0020, 0xBB});
    check(machine.cpu.registers.pc == 2);
};

auto tBlockOutputFlags = test("Z80/Block/OUTI flags from the byte and L") = []
{
    auto machine = Machine {0xED, 0xA3};
    machine.bus.memory[0x30FF] = 0x81;
    machine.cpu.registers.setBC(0x0120);
    machine.cpu.registers.setHL(0x30FF);

    machine.cpu.step();

    // B 00; byte 81 + new L 00 = 81, no carry; parity of (1 ^ 0) is odd.
    check(machine.cpu.registers.f == (Z80Flags::zero | Z80Flags::subtract));
};

auto tInputOutputPorts =
    test("Z80/IN A,(n) and OUT (n),A put A on the high byte") = []
{
    auto machine = Machine {0xDB, 0x03, 0xD3, 0x07};
    machine.cpu.registers.a = 0x40;
    machine.bus.inputs[0x03] = 0x5A;

    machine.cpu.step();
    check(machine.bus.inputPorts.back() == 0x4003);
    check(machine.cpu.registers.a == 0x5A);

    machine.cpu.step();
    check(machine.bus.outputs.back() == PortWrite {0x5A07, 0x5A});
};

auto tRunUsesWholeInstructions = test("Z80/run executes whole instructions") = []
{
    auto machine = Machine {0x00, 0x00, 0xCD, 0x00, 0x10};
    machine.bus.memory[0x1000] = 0x00;

    check(machine.cpu.run(9) == 25);
    check(machine.cpu.registers.pc == 0x1000);
    check(machine.cpu.run(1) == 4);
    check(machine.cpu.run(0) == 0);
};

auto tReset = test("Z80/reset clears PC, I, R, IFFs and the mode") = []
{
    auto machine = Machine {0xFB, 0xED, 0x5E, 0x3E, 0x42, 0x76};
    machine.cpu.run(30);
    check(machine.cpu.isHalted());
    check(machine.cpu.registers.interruptMode == 2);

    machine.cpu.reset();
    check(machine.cpu.registers.pc == 0);
    check(!machine.cpu.isHalted());
    check(!machine.cpu.registers.iff1);
    check(machine.cpu.registers.interruptMode == 0);
    check(machine.cpu.registers.r == 0);
    check(machine.cpu.registers.a == 0x42);
};

auto tRegistersRoundTrip = test("Z80/Registers restore to an identical run") = []
{
    auto program = {std::uint8_t {0x3C},
                    std::uint8_t {0x87},
                    std::uint8_t {0x37},
                    std::uint8_t {0xC3},
                    std::uint8_t {0x00},
                    std::uint8_t {0x00}};
    auto first = Machine {program};
    first.cpu.run(100);

    auto second = Machine {program};
    second.cpu.registers = first.cpu.registers;
    second.bus.memory = first.bus.memory;

    first.cpu.run(1000);
    second.cpu.run(1000);
    check(first.cpu.registers == second.cpu.registers);
};

struct CountingBus : Emulate::CPU::Z80VirtualBus
{
    std::uint8_t read8(std::uint16_t address) override
    {
        ++reads;
        return memory[address];
    }

    void write8(std::uint16_t address, std::uint8_t value) override
    {
        memory[address] = value;
    }

    std::uint8_t in(std::uint16_t) override { return 0; }
    void out(std::uint16_t, std::uint8_t) override {}

    std::array<std::uint8_t, 0x10000> memory {};
    int reads = 0;
};

auto tVirtualBus = test("Z80/Works over the virtual bus") = []
{
    auto bus = CountingBus {};
    auto cpu = Z80<Z80VirtualBus> {bus};
    bus.memory[0] = 0x3E;
    bus.memory[1] = 0x07;

    check(cpu.step() == 7);
    check(cpu.registers.a == 0x07);
    check(bus.reads == 2);
};
} // namespace Z80InstructionTests
