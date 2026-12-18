#pragma once

// Shared by the Debug suite: decoding a byte sequence placed at an address
// and checking the text and length a disassembler gives it.

#include <Emulate/Debug/Disassembler.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/Containers.h>
#include <eacp/Core/Utils/Format.h>

#include <cstdint>
#include <initializer_list>
#include <source_location>
#include <string_view>

namespace DebugTestSupport
{
inline Emulate::Instruction decodeAt(Emulate::Disassembler disassembler,
                                     std::uint32_t address,
                                     std::initializer_list<std::uint8_t> bytes)
{
    auto memory = eacp::Vector<std::uint8_t> {};
    memory.resize(0x10000, 0);

    auto offset = address;

    for (auto byte: bytes)
        memory[static_cast<int>(offset++ & 0xFFFF)] = byte;

    return disassembler([&](std::uint32_t at)
                        { return memory[static_cast<int>(at & 0xFFFF)]; },
                        address);
}

// The bytes at 1000h decode to `expected`, taking exactly all of them.
inline void checkDecodes(
    Emulate::Disassembler disassembler,
    std::initializer_list<std::uint8_t> bytes,
    std::string_view expected,
    std::source_location location = std::source_location::current())
{
    auto result = decodeAt(disassembler, 0x1000, bytes);
    auto length = static_cast<int>(bytes.size());
    auto isRight = result.text == expected && result.length == length;

    for (auto i = 0; isRight && i < length && i < Emulate::Instruction::maxLength; ++i)
        isRight = result.bytes[static_cast<std::size_t>(i)]
                  == *(bytes.begin() + i);

    nano::check(isRight,
                eacp::Strings::format("got '{}' ({} bytes), expected '{}' ({} bytes)",
                                      result.text,
                                      result.length,
                                      expected,
                                      length),
                location);
}
} // namespace DebugTestSupport
