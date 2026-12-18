#include "DebugAddresses.h"

#include <algorithm>

namespace Emulate::DebugAddresses
{
namespace
{
std::optional<std::uint32_t> hexDigitValue(char c) noexcept
{
    if (c >= '0' && c <= '9')
        return static_cast<std::uint32_t>(c - '0');

    if (c >= 'A' && c <= 'F')
        return static_cast<std::uint32_t>(c - 'A' + 10);

    if (c >= 'a' && c <= 'f')
        return static_cast<std::uint32_t>(c - 'a' + 10);

    return std::nullopt;
}

std::string_view trim(std::string_view text) noexcept
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
        text.remove_prefix(1);

    while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
        text.remove_suffix(1);

    return text;
}
} // namespace

std::uint32_t maskFor(int addressBits) noexcept
{
    auto bits = std::clamp(addressBits, 1, 32);
    return static_cast<std::uint32_t>((std::uint64_t {1} << bits) - 1);
}

int digitsFor(int addressBits) noexcept
{
    return std::max(4, (std::clamp(addressBits, 1, 32) + 3) / 4);
}

std::string format(std::uint32_t address, int addressBits)
{
    constexpr auto hex = std::string_view {"0123456789ABCDEF"};
    auto digits = digitsFor(addressBits);
    auto text = std::string(static_cast<std::size_t>(digits), '0');

    for (auto i = digits - 1; i >= 0; --i)
    {
        text[static_cast<std::size_t>(i)] = hex[address & 0xF];
        address >>= 4;
    }

    return text;
}

std::optional<std::uint32_t> parse(std::string_view text, int addressBits)
{
    text = trim(text);

    if (text.starts_with('$'))
        text.remove_prefix(1);
    else if (text.starts_with("0x") || text.starts_with("0X"))
        text.remove_prefix(2);
    else if (text.ends_with('h') || text.ends_with('H'))
        text.remove_suffix(1);

    if (text.empty() || text.size() > 8)
        return std::nullopt;

    auto value = std::uint64_t {0};

    for (auto c: text)
    {
        auto digit = hexDigitValue(c);

        if (!digit)
            return std::nullopt;

        value = value << 4 | *digit;
    }

    if (value > maskFor(addressBits))
        return std::nullopt;

    return static_cast<std::uint32_t>(value);
}

std::uint32_t findListingStart(Disassembler disassembler,
                               const PeekFunction& peek,
                               std::uint32_t address,
                               std::uint32_t addressMask,
                               int alignment)
{
    auto step = static_cast<std::uint32_t>(std::max(alignment, 1));
    address &= addressMask & ~(step - 1);

    for (auto back = static_cast<std::uint32_t>(linesBefore * 4) * step; back > 0;
         back -= step)
    {
        if (back > address)
            continue;

        auto start = address - back;
        auto at = start;
        auto lines = 0;

        while (at < address && lines <= linesBefore)
        {
            at = (at + static_cast<std::uint32_t>(disassembler(peek, at).length))
                 & addressMask;
            ++lines;
        }

        if (at == address && lines <= linesBefore)
            return start;
    }

    return address;
}
} // namespace Emulate::DebugAddresses
