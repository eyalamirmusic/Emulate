#pragma once

#include "Z80Registers.h"

#include <array>
#include <bit>
#include <cstdint>

namespace Emulate::CPU::Z80Tables
{
// T-states per unprefixed opcode, from the Zilog Z80 CPU User Manual.
// Conditional JR, DJNZ, CALL and RET list the not-taken count; the extras
// below are added when the branch is taken. CB, DD, ED and FD are prefixes,
// timed with the instruction they introduce.
constexpr std::array<std::uint8_t, 256> cycles {
    // clang-format off
    4,  10, 7,  6,  4,  4,  7,  4,  4,  11, 7,  6,  4,  4,  7,  4,  // 0x00
    8,  10, 7,  6,  4,  4,  7,  4,  12, 11, 7,  6,  4,  4,  7,  4,  // 0x10
    7,  10, 16, 6,  4,  4,  7,  4,  7,  11, 16, 6,  4,  4,  7,  4,  // 0x20
    7,  10, 13, 6,  11, 11, 10, 4,  7,  11, 13, 6,  4,  4,  7,  4,  // 0x30
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0x40
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0x50
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0x60
    7,  7,  7,  7,  7,  7,  4,  7,  4,  4,  4,  4,  4,  4,  7,  4,  // 0x70
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0x80
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0x90
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0xA0
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0xB0
    5,  10, 10, 10, 10, 11, 7,  11, 5,  10, 10, 0,  10, 17, 7,  11, // 0xC0
    5,  10, 10, 11, 10, 11, 7,  11, 5,  4,  10, 11, 10, 0,  7,  11, // 0xD0
    5,  10, 10, 19, 10, 11, 7,  11, 5,  4,  10, 4,  10, 0,  7,  11, // 0xE0
    5,  10, 10, 4,  10, 11, 7,  11, 5,  6,  10, 4,  10, 0,  7,  11, // 0xF0
    // clang-format on
};

constexpr int extraCyclesForRelativeJump = 5;
constexpr int extraCyclesForCall = 7;
constexpr int extraCyclesForReturn = 6;
constexpr int extraCyclesForBlockRepeat = 5;

// A DD or FD prefix costs its own opcode fetch. Turning (HL) into (IX+d) adds
// the displacement fetch and the address addition on top of that, except for
// LD (IX+d),n, where the addition overlaps the fetch of n.
constexpr int prefixCycles = 4;
constexpr int extraCyclesForDisplacement = 8;
constexpr int extraCyclesForDisplacementWithImmediate = 5;

// The flags an 8-bit result sets by itself: sign, zero, and the undocumented
// bits 3 and 5 copied from it.
constexpr std::uint8_t signZeroXYFor(std::uint8_t value)
{
    auto flags =
        static_cast<std::uint8_t>(value & (Z80Flags::sign | Z80Flags::undocumented));

    if (value == 0)
        flags |= Z80Flags::zero;

    return flags;
}

constexpr bool hasEvenParity(std::uint8_t value)
{
    return std::popcount(value) % 2 == 0;
}

constexpr std::array<std::uint8_t, 256> makeSignZeroXY(bool withParity)
{
    auto table = std::array<std::uint8_t, 256> {};

    for (auto index = std::size_t {0}; index < table.size(); ++index)
    {
        auto value = static_cast<std::uint8_t>(index);
        table[index] = signZeroXYFor(value);

        if (withParity && hasEvenParity(value))
            table[index] |= Z80Flags::parityOverflow;
    }

    return table;
}

constexpr auto signZeroXY = makeSignZeroXY(false);
constexpr auto signZeroXYParity = makeSignZeroXY(true);
} // namespace Emulate::CPU::Z80Tables
