#pragma once

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>

namespace Emulate
{
// How a board's graphics ROMs hold its tiles or sprites, as hardware notes
// describe them: every element (one tile or sprite) is `width` x `height`
// pixels of `planeOffsets.size()` bits each, and every bit is found by adding
// offsets, all in bits from the start of the ROM data:
//
//   bit of pixel (x, y), plane p, element n
//       = n * elementIncrement + planeOffsets[p] + xOffsets[x] + yOffsets[y]
//
// Bit b is bit 7 - (b % 8) of byte b / 8: bits run from the most significant
// bit of each byte, as ROM dumps are read. planeOffsets[0] is the pen's most
// significant bit. Bits past the end of the data read as 0.
//
// A planar layout puts its planes apart (often in separate ROM halves: see
// romFraction()); a packed one puts a pixel's bits next to each other, with
// plane offsets 0, 1, 2, ... and x offsets stepping by the bits per pixel.
struct GfxLayout
{
    int getNumPlanes() const noexcept { return planeOffsets.size(); }

    int width = 8;
    int height = 8;
    int count = 0;
    eacp::Vector<int> planeOffsets;
    eacp::Vector<int> xOffsets;
    eacp::Vector<int> yOffsets;
    int elementIncrement = 64;
};

// numerator / denominator of a ROM region's size, in bits: where the second
// plane starts in a layout whose planes fill the region's halves.
constexpr int romFraction(int romBytes, int numerator, int denominator) noexcept
{
    return romBytes * 8 / denominator * numerator;
}

// A graphics ROM decoded once into one byte a pixel, each the element's pixel
// value (0 to 2^planes - 1), elements stored one after another, rows top to
// bottom. Tilemaps and sprites draw from it.
//
// A pixel's pen before any colour lookup is colour * getColourGranularity()
// + pixel, the granularity 2^planes unless set otherwise.
class GfxSet
{
public:
    GfxSet() = default;
    GfxSet(const GfxLayout& layout, eacp::Span<const std::uint8_t> rom);

    // Decodes `rom`, which is not kept.
    void decode(const GfxLayout& layout, eacp::Span<const std::uint8_t> rom);

    int getWidth() const noexcept { return width; }
    int getHeight() const noexcept { return height; }
    int getCount() const noexcept { return count; }
    int getNumPlanes() const noexcept { return numPlanes; }

    int getColourGranularity() const noexcept { return granularity; }
    void setColourGranularity(int newGranularity) noexcept
    {
        granularity = newGranularity;
    }

    // Element `code`'s pixels, width * height of them; codes wrap around the
    // count, as the address lines of a smaller ROM would.
    const std::uint8_t* getElement(int code) const noexcept;

    std::uint8_t getPixel(int code, int x, int y) const noexcept
    {
        return getElement(code)[y * width + x];
    }

    // True if every pixel of the element is `pixel`: lets a driver skip
    // blank tiles or sprites.
    bool isElementAll(int code, std::uint8_t pixel) const noexcept;

private:
    eacp::Vector<std::uint8_t> pixels;
    int width = 0;
    int height = 0;
    int count = 0;
    int numPlanes = 0;
    int granularity = 1;
};

} // namespace Emulate
