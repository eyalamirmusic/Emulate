#include "Crc32.h"

#include <eacp/Core/Utils/Format.h>

#include <array>

namespace Emulate
{
namespace
{
constexpr std::uint32_t reflectedPolynomial = 0xEDB88320;

constexpr std::array<std::uint32_t, 256> makeTable()
{
    auto table = std::array<std::uint32_t, 256> {};

    for (auto index = 0u; index < 256; ++index)
    {
        auto value = index;

        for (auto bit = 0; bit < 8; ++bit)
            value =
                (value & 1) != 0 ? (value >> 1) ^ reflectedPolynomial : value >> 1;

        table[index] = value;
    }

    return table;
}

constexpr auto table = makeTable();
} // namespace

std::uint32_t crc32(eacp::Span<const std::uint8_t> bytes)
{
    auto crc = std::uint32_t {0xFFFFFFFF};

    for (auto byte: bytes)
        crc = table[(crc ^ byte) & 0xFF] ^ (crc >> 8);

    return crc ^ 0xFFFFFFFF;
}

std::string toHex(std::uint32_t crc)
{
    return eacp::Strings::format("{:08x}", crc);
}

} // namespace Emulate
