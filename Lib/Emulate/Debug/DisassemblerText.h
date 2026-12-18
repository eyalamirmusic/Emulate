#pragma once

// What the four disassemblers share: reading an instruction's bytes in turn
// and writing numbers the way each manufacturer's assembler does.

#include "Disassembler.h"

#include <eacp/Core/Utils/Format.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace Emulate::DisassemblerText
{
// eacp's format under a name of its own: called unqualified with standard
// library arguments, `format` would find std::format by argument-dependent
// lookup on some standard libraries.
template <typename... Args>
std::string compose(std::string_view pattern, const Args&... args)
{
    return eacp::Strings::format(pattern, args...);
}

// Reads an instruction's bytes one after another from its address, wrapping
// at the top of the address space (16 bits unless given), and keeps them for
// the result.
class ByteReader
{
public:
    ByteReader(const PeekFunction& peekToUse,
               std::uint32_t addressToUse,
               std::uint32_t addressMaskToUse = 0xFFFF);

    std::uint8_t next();
    std::uint16_t nextLittleEndian();
    std::uint16_t nextBigEndian();

    // The address of the instruction's first byte, and of the byte after the
    // last one read: the base of a relative branch.
    std::uint32_t getAddress() const noexcept { return address; }
    std::uint32_t getNextAddress() const noexcept;

    Instruction finish(std::string text) const;

private:
    const PeekFunction& peek;
    std::uint32_t addressMask = 0xFFFF;
    std::uint32_t address = 0;
    Instruction instruction;
};

// Intel and Zilog style: 12h, 0FFh, 1234h, 0C000h (a leading 0 when the first
// digit is a letter, so it reads as a number).
std::string intelHex8(std::uint32_t value);
std::string intelHex16(std::uint32_t value);

// Motorola and MOS style: $12, $1234.
std::string motorolaHex8(std::uint32_t value);
std::string motorolaHex16(std::uint32_t value);

// A signed offset in Motorola style: $05, -$03.
std::string motorolaSigned(int value);

} // namespace Emulate::DisassemblerText
