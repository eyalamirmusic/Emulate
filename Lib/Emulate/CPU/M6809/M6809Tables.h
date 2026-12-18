#pragma once

#include <array>
#include <cstdint>

namespace Emulate::CPU::M6809Tables
{
// Cycles per page-1 opcode, from the MC6809 datasheet. Indexed entries are the
// base count: the postbyte adds its own (see indexedExtraCycles below).
// Instructions with a variable count list their fixed part: PSH/PUL add one
// per byte moved, RTI adds nine when it pulls the entire state, and SYNC and
// CWAI add their wait. 10 and 11 are the page prefixes; a page-2 or page-3
// opcode costs its page-1 neighbour's count plus one, except the long
// branches. Undocumented opcodes: 01, 05, 0B and their A/B/indexed/extended
// twins act as NEG, LSR and DEC; 02 is NEG or COM by the carry; 4E/5E clear;
// 87/C7/8F/CF store "immediate"; 14, 15 and CD stop the CPU.
constexpr std::array<std::uint8_t, 256> cycles {
    // clang-format off
    6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  3,  6,  // 0x00
    1,  1,  2,  2,  2,  2,  5,  9,  2,  2,  3,  2,  3,  2,  8,  6,  // 0x10
    3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  // 0x20
    4,  4,  4,  4,  5,  5,  5,  5,  4,  5,  3,  6,  17, 11, 19, 19, // 0x30
    2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  // 0x40
    2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  // 0x50
    6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  6,  3,  6,  // 0x60
    7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  4,  7,  // 0x70
    2,  2,  2,  4,  2,  2,  2,  2,  2,  2,  2,  2,  4,  7,  3,  3,  // 0x80
    4,  4,  4,  6,  4,  4,  4,  4,  4,  4,  4,  4,  6,  7,  5,  5,  // 0x90
    4,  4,  4,  6,  4,  4,  4,  4,  4,  4,  4,  4,  6,  7,  5,  5,  // 0xA0
    5,  5,  5,  7,  5,  5,  5,  5,  5,  5,  5,  5,  7,  8,  6,  6,  // 0xB0
    2,  2,  2,  4,  2,  2,  2,  2,  2,  2,  2,  2,  3,  2,  3,  3,  // 0xC0
    4,  4,  4,  6,  4,  4,  4,  4,  4,  4,  4,  4,  5,  5,  5,  5,  // 0xD0
    4,  4,  4,  6,  4,  4,  4,  4,  4,  4,  4,  4,  5,  5,  5,  5,  // 0xE0
    5,  5,  5,  7,  5,  5,  5,  5,  5,  5,  5,  5,  6,  6,  6,  6,  // 0xF0
    // clang-format on
};

// Long conditional branches (page 2, 21-2F): five cycles, six when taken.
constexpr int longBranchCycles = 5;

// RTI pulling the entire state rather than just CC and PC.
constexpr int rtiEntireExtraCycles = 9;

// CWAI: the 17 above stack everything; when an interrupt ends the wait, the
// vector fetch takes these, for the datasheet's 20 in all.
constexpr int cwaiWakeCycles = 3;

// SYNC: two cycles to stop, two more once an interrupt line ends the wait.
constexpr int syncWakeCycles = 2;

// Interrupt sequences from the end of the current instruction to the first
// cycle of the handler.
constexpr int nmiCycles = 19;
constexpr int irqCycles = 19;
constexpr int firqCycles = 10;

// One cycle per step while waiting or stopped.
constexpr int idleCycles = 1;

// Extra cycles for each indexed postbyte form (low nibble, with bit 7 set);
// indirection adds indirectExtraCycles. Forms 7, A and E are not defined by
// Motorola.
constexpr std::array<std::uint8_t, 16> indexedExtraCycles {
    // clang-format off
    // ,R+ ,R++ ,-R ,--R ,R  B,R A,R  ?   n8  n16  ?  D,R n8PC n16PC ?  [n16]
    2, 3, 2, 3, 0, 1, 1, 1, 1, 4, 1, 4, 1, 5, 1, 2,
    // clang-format on
};

constexpr int fiveBitOffsetExtraCycles = 1;
constexpr int indirectExtraCycles = 3;
} // namespace Emulate::CPU::M6809Tables
