#pragma once

// How a processor adapter describes its registers to the debugger: a table of
// fields, each read and written through plain functions on the core's register
// struct, so every adapter lists, shows and edits its registers the same way.

#include "../CPU/Processor.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace Emulate
{
template <typename Registers>
struct RegisterField
{
    std::string_view name;
    int bits = 8;
    std::uint32_t (*get)(const Registers&) = nullptr;
    void (*set)(Registers&, std::uint32_t) = nullptr;
};

// `fields` is a std::array of RegisterField<Registers>.
template <typename Fields, typename Registers>
eacp::Vector<RegisterValue> readRegisters(const Fields& fields,
                                          const Registers& registers)
{
    auto values = eacp::Vector<RegisterValue> {};

    for (auto& field: fields)
        values.add({field.name, field.bits, field.get(registers)});

    return values;
}

template <typename Fields, typename Registers>
bool writeRegister(const Fields& fields,
                   Registers& registers,
                   int index,
                   std::uint32_t value)
{
    if (index < 0 || index >= static_cast<int>(fields.size()))
        return false;

    auto& field = fields[static_cast<std::size_t>(index)];
    auto mask = field.bits >= 32 ? ~std::uint32_t {0}
                                 : (std::uint32_t {1} << field.bits) - 1;
    field.set(registers, value & mask);
    return true;
}

// The flags byte as letters, bit 7 first: letters[i] names bit 7 - i, shown
// when the bit is set and as '.' when clear. A '-' in letters is a bit with
// no flag, always shown as '-'.
inline std::string flagLetters(std::uint8_t flags, std::string_view letters)
{
    auto text = std::string {letters};

    for (auto i = 0; i < static_cast<int>(text.size()) && i < 8; ++i)
    {
        auto& letter = text[static_cast<std::size_t>(i)];

        if (letter != '-' && (flags & (0x80 >> i)) == 0)
            letter = '.';
    }

    return text;
}

} // namespace Emulate
