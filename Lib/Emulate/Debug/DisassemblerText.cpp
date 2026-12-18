#include "DisassemblerText.h"

#include <eacp/Core/Utils/Format.h>

#include <cstdlib>

namespace Emulate::DisassemblerText
{
namespace
{
std::string intelHex(std::uint32_t value, int digits)
{
    auto text = digits == 2 ? eacp::Strings::format("{:02X}h", value)
                            : eacp::Strings::format("{:04X}h", value);

    if (text.front() >= 'A' && text.front() <= 'F')
        return "0" + text;

    return text;
}
} // namespace

ByteReader::ByteReader(const PeekFunction& peekToUse,
                       std::uint32_t addressToUse,
                       std::uint32_t addressMaskToUse)
    : peek(peekToUse)
    , addressMask(addressMaskToUse)
    , address(addressToUse & addressMask)
{
    instruction.length = 0;
}

std::uint8_t ByteReader::next()
{
    auto value = peek(getNextAddress());

    if (instruction.length < Instruction::maxLength)
        instruction.bytes[static_cast<std::size_t>(instruction.length)] = value;

    ++instruction.length;
    return value;
}

std::uint16_t ByteReader::nextLittleEndian()
{
    auto low = next();
    auto high = next();
    return static_cast<std::uint16_t>(low | (high << 8));
}

std::uint16_t ByteReader::nextBigEndian()
{
    auto high = next();
    auto low = next();
    return static_cast<std::uint16_t>(low | (high << 8));
}

std::uint32_t ByteReader::getNextAddress() const noexcept
{
    return (address + static_cast<std::uint32_t>(instruction.length)) & addressMask;
}

Instruction ByteReader::finish(std::string text) const
{
    auto result = instruction;
    result.text = std::move(text);
    return result;
}

std::string intelHex8(std::uint32_t value)
{
    return intelHex(value & 0xFF, 2);
}

std::string intelHex16(std::uint32_t value)
{
    return intelHex(value & 0xFFFF, 4);
}

std::string motorolaHex8(std::uint32_t value)
{
    return eacp::Strings::format("${:02X}", value & 0xFF);
}

std::string motorolaHex16(std::uint32_t value)
{
    return eacp::Strings::format("${:04X}", value & 0xFFFF);
}

std::string motorolaSigned(int value)
{
    auto magnitude = static_cast<std::uint32_t>(std::abs(value));
    auto sign = value < 0 ? "-" : "";

    if (magnitude > 0xFF)
        return eacp::Strings::format("{}${:04X}", sign, magnitude);

    return eacp::Strings::format("{}${:02X}", sign, magnitude);
}

} // namespace Emulate::DisassemblerText
