#include "Palette.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>

namespace Emulate
{
namespace
{
double conductanceOf(double resistance) noexcept
{
    return resistance > 0.0 ? 1.0 / resistance : 0.0;
}

int readBit(eacp::Span<const std::uint8_t> prom, int offset, int bit) noexcept
{
    if (offset < 0 || offset >= static_cast<int>(prom.size()))
        return 0;

    return (prom[static_cast<std::size_t>(offset)] >> bit) & 1;
}

int channelInputs(eacp::Span<const std::uint8_t> prom,
                  const ColourPromChannel& channel,
                  int colour) noexcept
{
    auto inputs = 0;

    for (auto i = 0; i < channel.bits.size(); ++i)
        inputs |= readBit(prom, channel.promOffset + colour, channel.bits[i]) << i;

    return inputs;
}

double fullScaleOf(const ColourPromChannel& channel, DacScaling scaling) noexcept
{
    if (scaling == DacScaling::absolute || channel.dac.getNumBits() == 0)
        return 1.0;

    return channel.dac.getMaxOutput();
}

std::uint8_t toLevel(double output, double fullScale) noexcept
{
    if (fullScale <= 0.0)
        return 0;

    auto level = std::lround(output / fullScale * 255.0);
    return static_cast<std::uint8_t>(std::clamp(level, 0L, 255L));
}
} // namespace

ResistorDac::ResistorDac(eacp::Span<const double> resistors,
                         double pullDown,
                         double pullUp)
{
    auto total = conductanceOf(pullDown) + conductanceOf(pullUp);

    for (auto resistor: resistors)
        total += conductanceOf(resistor);

    assert(total > 0.0);

    for (auto resistor: resistors)
        weights.add(conductanceOf(resistor) / total);

    offset = conductanceOf(pullUp) / total;
}

double ResistorDac::getOutput(int bits) const noexcept
{
    auto output = offset;

    for (auto i = 0; i < weights.size(); ++i)
        if ((bits >> i) & 1)
            output += weights[i];

    return output;
}

Palette::Palette(int size)
{
    setSize(size);
}

Palette Palette::fromColourProm(eacp::Span<const std::uint8_t> prom,
                                int numColours,
                                const ColourPromLayout& layout)
{
    auto scaling = layout.scaling;
    auto redScale = fullScaleOf(layout.red, scaling);
    auto greenScale = fullScaleOf(layout.green, scaling);
    auto blueScale = fullScaleOf(layout.blue, scaling);

    if (scaling == DacScaling::shared)
    {
        auto brightest = std::max({redScale, greenScale, blueScale});
        redScale = greenScale = blueScale = brightest;
    }

    auto palette = Palette {numColours};

    for (auto i = 0; i < numColours; ++i)
    {
        auto level = [&](const ColourPromChannel& channel, double fullScale)
        {
            auto output = channel.dac.getOutput(channelInputs(prom, channel, i));
            return toLevel(output, fullScale);
        };

        palette.setColour(i,
                          {level(layout.red, redScale),
                           level(layout.green, greenScale),
                           level(layout.blue, blueScale),
                           255});
    }

    return palette;
}

ColourLookup::ColourLookup(int size)
{
    entries.resize(size, Pen {0});
    transparent.resize(size, std::uint8_t {0});
}

ColourLookup ColourLookup::fromProm(eacp::Span<const std::uint8_t> prom,
                                    int size,
                                    int mask,
                                    int paletteBase)
{
    auto lookup = ColourLookup {size};

    for (auto i = 0; i < size; ++i)
    {
        auto value = i < static_cast<int>(prom.size()) ? prom[i] : 0;
        lookup.set(i, static_cast<Pen>((value & mask) + paletteBase));
    }

    return lookup;
}

void ColourLookup::makeColourTransparent(Pen paletteIndex) noexcept
{
    for (auto i = 0; i < entries.size(); ++i)
        if (entries[i] == paletteIndex)
            transparent[i] = 1;
}

void renderToPicture(const IndexedBitmap& bitmap,
                     const Palette& palette,
                     Picture& picture)
{
    renderToPicture(bitmap, palette, bitmap.getBounds(), picture);
}

void renderToPicture(const IndexedBitmap& bitmap,
                     const Palette& palette,
                     Rect area,
                     Picture& picture)
{
    area = area.getIntersection(bitmap.getBounds());

    if (area.isEmpty())
    {
        picture.setSize(0, 0);
        return;
    }

    if (picture.getWidth() != area.getWidth()
        || picture.getHeight() != area.getHeight())
        picture.setSize(area.getWidth(), area.getHeight());

    auto colours = palette.getColours();
    auto numColours = static_cast<int>(colours.size());
    static_assert(sizeof(Rgba) == Picture::bytesPerPixel);

    for (auto y = 0; y < area.getHeight(); ++y)
    {
        auto* source = bitmap.getRow(area.top + y) + area.left;
        auto* row = picture.getRow(y);

        for (auto x = 0; x < area.getWidth(); ++x)
        {
            auto pen = static_cast<int>(source[x]);
            auto colour = pen < numColours ? colours[pen] : Rgba {0, 0, 0, 255};
            std::memcpy(row + x * Picture::bytesPerPixel, &colour, sizeof(Rgba));
        }
    }
}

} // namespace Emulate
