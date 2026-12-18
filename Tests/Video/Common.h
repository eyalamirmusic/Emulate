#pragma once

// Shared by the video suites: graphics built straight from pixel values, so a
// pen written to the screen bitmap says exactly which tile and pixel it came
// from.

#include <Emulate/Emulate.h>

#include <cstdint>

namespace VideoTestSupport
{
using Emulate::GfxLayout;
using Emulate::GfxSet;
using Emulate::IndexedBitmap;
using Emulate::Pen;
using Emulate::Rect;

// A layout reading one byte per pixel (8 planes), row after row.
inline GfxLayout bytePerPixelLayout(int width, int height, int count)
{
    auto layout = GfxLayout {};
    layout.width = width;
    layout.height = height;
    layout.count = count;

    for (auto plane = 0; plane < 8; ++plane)
        layout.planeOffsets.add(plane);

    for (auto x = 0; x < width; ++x)
        layout.xOffsets.add(x * 8);

    for (auto y = 0; y < height; ++y)
        layout.yOffsets.add(y * width * 8);

    layout.elementIncrement = width * height * 8;
    return layout;
}

// One 8x8 element whose pixel (x, y) is y * 8 + x, with a colour granularity
// of 64: the pen colour * 64 + y * 8 + x names the colour and the pixel.
inline GfxSet makeCoordinateGfx()
{
    auto rom = eacp::Vector<std::uint8_t> {};

    for (auto i = 0; i < 64; ++i)
        rom.add(static_cast<std::uint8_t>(i));

    auto gfx = GfxSet {bytePerPixelLayout(8, 8, 1), {rom.data(), rom.getSize()}};
    gfx.setColourGranularity(64);
    return gfx;
}

inline Pen coordinatePen(int colour, int x, int y)
{
    return static_cast<Pen>(colour * 64 + y * 8 + x);
}

constexpr Pen untouched = 0xFFFF;

inline IndexedBitmap makeBitmap(int width, int height)
{
    auto bitmap = IndexedBitmap {width, height};
    bitmap.fill(untouched);
    return bitmap;
}

inline int wrap(int value, int size)
{
    return ((value % size) + size) % size;
}

} // namespace VideoTestSupport
