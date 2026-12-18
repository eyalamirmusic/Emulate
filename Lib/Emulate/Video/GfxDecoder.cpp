#include "GfxDecoder.h"

#include <algorithm>
#include <cassert>

namespace Emulate
{
namespace
{
int readBit(eacp::Span<const std::uint8_t> rom, std::int64_t bit) noexcept
{
    auto byte = bit / 8;

    if (bit < 0 || byte >= static_cast<std::int64_t>(rom.size()))
        return 0;

    return (rom[static_cast<std::size_t>(byte)] >> (7 - bit % 8)) & 1;
}
} // namespace

GfxSet::GfxSet(const GfxLayout& layout, eacp::Span<const std::uint8_t> rom)
{
    decode(layout, rom);
}

void GfxSet::decode(const GfxLayout& layout, eacp::Span<const std::uint8_t> rom)
{
    assert(layout.xOffsets.size() >= layout.width);
    assert(layout.yOffsets.size() >= layout.height);
    assert(layout.getNumPlanes() > 0 && layout.getNumPlanes() <= 8);

    width = layout.width;
    height = layout.height;
    count = layout.count;
    numPlanes = layout.getNumPlanes();
    granularity = 1 << numPlanes;
    pixels.resize(width * height * count, std::uint8_t {0});

    auto* out = pixels.data();

    for (auto element = 0; element < count; ++element)
    {
        auto elementBase =
            static_cast<std::int64_t>(element) * layout.elementIncrement;

        for (auto y = 0; y < height; ++y)
        {
            auto rowBase = elementBase + layout.yOffsets[y];

            for (auto x = 0; x < width; ++x)
            {
                auto pixelBase = rowBase + layout.xOffsets[x];
                auto value = 0;

                for (auto plane: layout.planeOffsets)
                    value = (value << 1) | readBit(rom, pixelBase + plane);

                *out++ = static_cast<std::uint8_t>(value);
            }
        }
    }
}

const std::uint8_t* GfxSet::getElement(int code) const noexcept
{
    assert(count > 0);

    auto wrapped = code % count;

    if (wrapped < 0)
        wrapped += count;

    return pixels.data() + wrapped * width * height;
}

bool GfxSet::isElementAll(int code, std::uint8_t pixel) const noexcept
{
    auto* element = getElement(code);
    return std::all_of(element,
                       element + width * height,
                       [&](auto value) { return value == pixel; });
}

} // namespace Emulate
