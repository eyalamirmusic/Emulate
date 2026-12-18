#pragma once

#include "I8080Registers.h"

#include <array>
#include <bit>
#include <cstdint>

namespace Emulate::CPU::I8080Tables
{
// Clock states per opcode, from the Intel 8080 datasheet. Conditional CALL and
// RET list the not-taken count; a taken one costs extraCyclesWhenTaken more.
// Undocumented opcodes behave as their documented aliases: 08-38 NOP, CB JMP,
// D9 RET, DD/ED/FD CALL.
constexpr std::array<std::uint8_t, 256> cycles {
    // clang-format off
    4,  10, 7,  5,  5,  5,  7,  4,  4,  10, 7,  5,  5,  5,  7,  4,  // 0x00
    4,  10, 7,  5,  5,  5,  7,  4,  4,  10, 7,  5,  5,  5,  7,  4,  // 0x10
    4,  10, 16, 5,  5,  5,  7,  4,  4,  10, 16, 5,  5,  5,  7,  4,  // 0x20
    4,  10, 13, 5,  10, 10, 10, 4,  4,  10, 13, 5,  5,  5,  7,  4,  // 0x30
    5,  5,  5,  5,  5,  5,  7,  5,  5,  5,  5,  5,  5,  5,  7,  5,  // 0x40
    5,  5,  5,  5,  5,  5,  7,  5,  5,  5,  5,  5,  5,  5,  7,  5,  // 0x50
    5,  5,  5,  5,  5,  5,  7,  5,  5,  5,  5,  5,  5,  5,  7,  5,  // 0x60
    7,  7,  7,  7,  7,  7,  7,  7,  5,  5,  5,  5,  5,  5,  7,  5,  // 0x70
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0x80
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0x90
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0xA0
    4,  4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4,  4,  7,  4,  // 0xB0
    5,  10, 10, 10, 11, 11, 7,  11, 5,  10, 10, 10, 11, 17, 7,  11, // 0xC0
    5,  10, 10, 10, 11, 11, 7,  11, 5,  10, 10, 10, 11, 17, 7,  11, // 0xD0
    5,  10, 10, 18, 11, 11, 7,  11, 5,  5,  10, 4,  11, 17, 7,  11, // 0xE0
    5,  10, 10, 4,  11, 11, 7,  11, 5,  5,  10, 4,  11, 17, 7,  11, // 0xF0
    // clang-format on
};

constexpr int extraCyclesWhenTaken = 6;

constexpr std::uint8_t signZeroParityFor(std::uint8_t value)
{
    auto flags = std::uint8_t {0};

    if (value == 0)
        flags |= I8080Flags::zero;

    if ((value & 0x80) != 0)
        flags |= I8080Flags::sign;

    if (std::popcount(value) % 2 == 0)
        flags |= I8080Flags::parity;

    return flags;
}

constexpr std::array<std::uint8_t, 256> makeSignZeroParity()
{
    auto table = std::array<std::uint8_t, 256> {};

    for (auto value = std::size_t {0}; value < table.size(); ++value)
        table[value] = signZeroParityFor(static_cast<std::uint8_t>(value));

    return table;
}

constexpr auto signZeroParity = makeSignZeroParity();
} // namespace Emulate::CPU::I8080Tables
