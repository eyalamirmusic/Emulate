// Every indexed addressing form of the 6809: the effective address, the
// register side effects and the datasheet's extra cycles, direct and
// indirect, through LDA (4 cycles plus the postbyte's) and LEA.

#include "Common.h"

#include <vector>

namespace M6809IndexedTests
{
using namespace nano;
using namespace M6809Testing;

constexpr std::uint16_t xBase = 0x2000;
constexpr std::uint16_t yBase = 0x3000;
constexpr std::uint16_t uBase = 0x4000;
constexpr std::uint16_t sBase = 0x5000;
constexpr std::uint16_t indirectTarget = 0x6000;
constexpr std::uint8_t marker = 0x77;
constexpr int ldaBaseCycles = 4;

struct Load
{
    int cycles = 0;
    std::uint8_t loaded = 0;
    Emulate::CPU::M6809Registers registers;
};

// Runs LDA with the given postbyte and operand bytes; memory at `address`
// holds the marker, and for an indirect form it holds the pointer instead.
Load loadThrough(std::vector<std::uint8_t> postbyteAndOperands,
                 std::uint16_t address,
                 bool indirect,
                 std::uint8_t a = 0x10,
                 std::uint8_t b = 0xFE)
{
    auto machine = Machine {0xA6};
    auto at = static_cast<std::uint16_t>(programStart + 1);

    for (auto byte: postbyteAndOperands)
        machine.bus.memory[at++] = byte;

    auto& r = machine.cpu.registers;
    r.x = xBase;
    r.y = yBase;
    r.u = uBase;
    r.s = sBase;
    r.a = a;
    r.b = b;

    if (indirect)
    {
        machine.bus.setVector(address, indirectTarget);
        machine.bus.memory[indirectTarget] = marker;
    }
    else
    {
        machine.bus.memory[address] = marker;
    }

    auto load = Load {};
    load.cycles = machine.step();
    load.loaded = r.a;
    load.registers = r;
    return load;
}

auto tFiveBitOffsets = test("M6809/Indexed/5-bit offsets on every register") = []
{
    struct Case
    {
        std::uint8_t postbyte;
        std::uint16_t address;
    };

    auto cases = std::initializer_list<Case> {
        {0x05, xBase + 5},
        {0x0F, xBase + 15},
        {0x10, xBase - 16},
        {0x1F, xBase - 1},
        {0x00, xBase},
        {0x25, yBase + 5},
        {0x45, uBase + 5},
        {0x7E, sBase - 2},
    };

    for (auto& c: cases)
    {
        auto load = loadThrough({c.postbyte}, c.address, false);
        check(load.loaded == marker);
        check(load.cycles == ldaBaseCycles + 1);
    }
};

auto tAutoIncrement = test("M6809/Indexed/auto increment and decrement") = []
{
    auto plusOne = loadThrough({0x80}, xBase, false);
    check(plusOne.loaded == marker);
    check(plusOne.cycles == ldaBaseCycles + 2);
    check(plusOne.registers.x == xBase + 1);

    auto plusTwo = loadThrough({0xA1}, yBase, false);
    check(plusTwo.loaded == marker);
    check(plusTwo.cycles == ldaBaseCycles + 3);
    check(plusTwo.registers.y == yBase + 2);

    auto minusOne = loadThrough({0xC2}, uBase - 1, false);
    check(minusOne.loaded == marker);
    check(minusOne.cycles == ldaBaseCycles + 2);
    check(minusOne.registers.u == uBase - 1);

    auto minusTwo = loadThrough({0xE3}, sBase - 2, false);
    check(minusTwo.loaded == marker);
    check(minusTwo.cycles == ldaBaseCycles + 3);
    check(minusTwo.registers.s == sBase - 2);
};

auto tOffsets = test("M6809/Indexed/register, accumulator and constant offsets") = []
{
    struct Case
    {
        std::vector<std::uint8_t> bytes;
        std::uint16_t address;
        int extraCycles;
    };

    auto cases = std::vector<Case> {
        {{0x84}, xBase, 0},
        {{0xA4}, yBase, 0},
        {{0xC4}, uBase, 0},
        {{0xE4}, sBase, 0},
        // B,X with B = FE (signed: -2), A,X with A = 10.
        {{0x85}, xBase - 2, 1},
        {{0x86}, xBase + 0x10, 1},
        {{0x88, 0xF0}, xBase - 16, 1},
        {{0x88, 0x7F}, xBase + 127, 1},
        {{0x89, 0x01, 0x00}, xBase + 0x100, 4},
        {{0x89, 0xFF, 0x00}, xBase - 0x100, 4},
        // D,X with D = 10FE.
        {{0x8B}, xBase + 0x10FE, 4},
        // PC-relative: from the address after the operand.
        {{0x8C, 0x10}, programStart + 3 + 0x10, 1},
        {{0x8C, 0xF0}, programStart + 3 - 0x10, 1},
        {{0x8D, 0x01, 0x00}, programStart + 4 + 0x100, 5},
    };

    for (auto& c: cases)
    {
        auto load = loadThrough(c.bytes, c.address, false);
        check(load.loaded == marker);
        check(load.cycles == ldaBaseCycles + c.extraCycles);
    }
};

auto tIndirect = test("M6809/Indexed/indirect forms add three cycles") = []
{
    struct Case
    {
        std::vector<std::uint8_t> bytes;
        std::uint16_t pointer;
        int extraCycles;
    };

    auto cases = std::vector<Case> {
        {{0x91}, xBase, 6},
        {{0x93}, xBase - 2, 6},
        {{0x94}, xBase, 3},
        {{0x95}, xBase - 2, 4},
        {{0x96}, xBase + 0x10, 4},
        {{0x98, 0x04}, xBase + 4, 4},
        {{0x99, 0x10, 0x00}, xBase + 0x1000, 7},
        {{0x9B}, xBase + 0x10FE, 7},
        {{0x9C, 0x20}, programStart + 3 + 0x20, 4},
        {{0x9D, 0x02, 0x00}, programStart + 4 + 0x200, 8},
        {{0x9F, 0x70, 0x00}, 0x7000, 5},
        {{0xB4}, yBase, 3},
        {{0xD4}, uBase, 3},
        {{0xF4}, sBase, 3},
    };

    for (auto& c: cases)
    {
        auto load = loadThrough(c.bytes, c.pointer, true);
        check(load.loaded == marker);
        check(load.cycles == ldaBaseCycles + c.extraCycles);
    }

    auto increment = loadThrough({0xB1}, yBase, true);
    check(increment.registers.y == yBase + 2);

    auto decrement = loadThrough({0xD3}, uBase - 2, true);
    check(decrement.registers.u == uBase - 2);
};

auto tExtendedIndirectIgnoresRegister =
    test("M6809/Indexed/extended indirect ignores the register bits") = []
{
    for (auto postbyte: {0x9F, 0xBF, 0xDF, 0xFF})
    {
        auto load = loadThrough(
            {static_cast<std::uint8_t>(postbyte), 0x70, 0x00}, 0x7000, true);
        check(load.loaded == marker);
        check(load.cycles == ldaBaseCycles + 5);
    }
};

auto tLoadEffective = test("M6809/Indexed/LEA through every register") = []
{
    auto machine =
        Machine {0x30, 0xA9, 0x10, 0x00, 0x31, 0xC6, 0x33, 0xE1, 0x32, 0x8B};
    auto& r = machine.cpu.registers;
    r.y = 0x1000;
    r.u = 0x2000;
    r.s = 0x3000;
    r.x = 0x4000;
    r.setD(0x0100);

    check(machine.step() == 4 + 4);
    check(r.x == 0x2000);

    r.a = 0x80;
    check(machine.step() == 4 + 1);
    check(r.y == 0x2000 - 0x80);

    check(machine.step() == 4 + 3);
    check(r.u == 0x3000);
    check(r.s == 0x3002);

    r.setD(0xFFFF);
    check(machine.step() == 4 + 4);
    check(r.s == 0x1FFF);
};

auto tAutoIncrementOnStack = test("M6809/Indexed/LDX ,S++ pops") = []
{
    auto machine = Machine {0xAE, 0xE1};
    machine.bus.setVector(stackTop, 0xBEEF);
    check(machine.step() == 5 + 3);
    check(machine.cpu.registers.x == 0xBEEF);
    check(machine.cpu.registers.s == stackTop + 2);
};
} // namespace M6809IndexedTests
