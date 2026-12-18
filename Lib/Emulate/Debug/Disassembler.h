#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>

namespace Emulate
{
// Reads one byte for a debugger, with no side effects: AddressSpace::peek(),
// or a copy of memory taken earlier. Addresses passed are already wrapped to
// the processor's address width.
using PeekFunction = std::function<std::uint8_t(std::uint32_t address)>;

// One decoded instruction: its text in the manufacturer's assembler syntax,
// how many bytes it takes, and those bytes.
struct Instruction
{
    // The 68000's longest: MOVE.L with absolute long source and destination.
    static constexpr int maxLength = 10;

    std::string text;
    int length = 1;
    std::array<std::uint8_t, maxLength> bytes {};
};

// Decodes the instruction at `address`. Never fails: a byte that starts no
// instruction comes back as one byte of data.
using Disassembler = Instruction (*)(const PeekFunction& peek, std::uint32_t address);

// Intel mnemonics (MVI A,12h), hex with an h suffix, as the 8080 manual.
Instruction disassembleI8080(const PeekFunction& peek, std::uint32_t address);

// Zilog mnemonics (LD A,12h), including the CB, ED, DD and FD prefixed sets
// and the undocumented IXH/IXL and DDCB forms.
Instruction disassembleZ80(const PeekFunction& peek, std::uint32_t address);

// MOS mnemonics (LDA #$12), including the NMOS chip's undocumented opcodes
// under their common names.
Instruction disassembleM6502(const PeekFunction& peek, std::uint32_t address);

// Motorola mnemonics (LDA #$12, LDD <$40, LDX [$1234]), including the 10 and
// 11 prefixed pages and every indexed addressing form.
Instruction disassembleM6809(const PeekFunction& peek, std::uint32_t address);

// Motorola mnemonics with size suffixes (MOVE.L $10(A0,D1.W),-(A7)), every
// addressing mode, MOVEM register lists (D0-D3/A0/A6), and PC-relative
// operands and branches shown as the address they reach. Addresses wrap at
// 24 bits. A word that starts no instruction is DC.W, two bytes.
Instruction disassembleM68000(const PeekFunction& peek, std::uint32_t address);

} // namespace Emulate
