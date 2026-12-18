// Graphics decoding: 2bpp planes in separate ROM halves, 3bpp planes in
// thirds, 4bpp packed nibbles, bits past the ROM's end, and codes wrapping.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <array>

namespace GfxDecoderTests
{
using namespace nano;
using namespace VideoTestSupport;
using Emulate::romFraction;

namespace
{
GfxLayout planar8x8(eacp::Vector<int> planeOffsets, int count)
{
    auto layout = GfxLayout {};
    layout.count = count;
    layout.planeOffsets = std::move(planeOffsets);
    layout.xOffsets = {0, 1, 2, 3, 4, 5, 6, 7};
    layout.yOffsets = {0, 8, 16, 24, 32, 40, 48, 56};
    layout.elementIncrement = 64;
    return layout;
}

int bitOf(std::uint8_t row, int x)
{
    return (row >> (7 - x)) & 1;
}
} // namespace

auto tPlanar2 = test("GfxDecoder/twoPlanesInRomHalves") = []
{
    // Two tiles of 8 bytes per plane; plane 0 (the pen's high bit) fills the
    // first 16 bytes, plane 1 the second 16.
    auto rom = eacp::Vector<std::uint8_t> {};

    for (auto tile = 0; tile < 2; ++tile)
        for (auto y = 0; y < 8; ++y)
            rom.add(static_cast<std::uint8_t>(tile == 0 ? 0x80 >> y : 0x0F));

    for (auto tile = 0; tile < 2; ++tile)
        for (auto y = 0; y < 8; ++y)
            rom.add(static_cast<std::uint8_t>(tile == 0 ? (y % 2 == 0 ? 0xFF : 0)
                                                        : 0xAA));

    auto layout = planar8x8({0, romFraction(32, 1, 2)}, 2);
    auto gfx = GfxSet {layout, {rom.data(), rom.getSize()}};

    check(gfx.getCount() == 2);
    check(gfx.getNumPlanes() == 2);
    check(gfx.getColourGranularity() == 4);

    // By hand: the diagonal of tile 0 has plane 0 set, even rows plane 1.
    check(gfx.getPixel(0, 0, 0) == 3);
    check(gfx.getPixel(0, 1, 0) == 1);
    check(gfx.getPixel(0, 1, 1) == 2);
    check(gfx.getPixel(0, 2, 1) == 0);
    check(gfx.getPixel(1, 0, 0) == 1);
    check(gfx.getPixel(1, 4, 0) == 3);
    check(gfx.getPixel(1, 7, 7) == 2);

    for (auto tile = 0; tile < 2; ++tile)
        for (auto y = 0; y < 8; ++y)
            for (auto x = 0; x < 8; ++x)
            {
                auto high = bitOf(rom[tile * 8 + y], x);
                auto low = bitOf(rom[16 + tile * 8 + y], x);
                check(gfx.getPixel(tile, x, y) == (high << 1 | low));
            }
};

auto tPlanar3 = test("GfxDecoder/threePlanesInRomThirds") = []
{
    // One tile, three 8-byte planes: rows 0x81, 0x42, 0x24 in turn.
    auto rom = std::array<std::uint8_t, 24> {};
    auto planeRows = std::array<std::uint8_t, 3> {0x81, 0x42, 0x24};

    for (auto plane = 0; plane < 3; ++plane)
        for (auto y = 0; y < 8; ++y)
            rom[plane * 8 + y] = planeRows[plane];

    auto layout = planar8x8({0, romFraction(24, 1, 3), romFraction(24, 2, 3)}, 1);
    auto gfx = GfxSet {layout, {rom.data(), rom.size()}};

    check(gfx.getNumPlanes() == 3);
    check(gfx.getColourGranularity() == 8);

    auto expectedRow = std::array<int, 8> {4, 2, 1, 0, 0, 1, 2, 4};

    for (auto y = 0; y < 8; ++y)
        for (auto x = 0; x < 8; ++x)
            check(gfx.getPixel(0, x, y) == expectedRow[x]);
};

auto tPacked4 = test("GfxDecoder/packedNibbles") = []
{
    // 4bpp packed, two pixels a byte, high nibble first: 4 bytes a row.
    auto layout = GfxLayout {};
    layout.count = 2;
    layout.planeOffsets = {0, 1, 2, 3};
    layout.xOffsets = {0, 4, 8, 12, 16, 20, 24, 28};
    layout.yOffsets = {0, 32, 64, 96, 128, 160, 192, 224};
    layout.elementIncrement = 256;

    auto rom = eacp::Vector<std::uint8_t> {};

    for (auto i = 0; i < 64; ++i)
        rom.add(static_cast<std::uint8_t>(i * 0x11 + 0x01));

    auto gfx = GfxSet {layout, {rom.data(), rom.getSize()}};

    check(gfx.getColourGranularity() == 16);

    // Byte 0 is 0x01, byte 1 0x12, byte 4 (row 1) 0x45.
    check(gfx.getPixel(0, 0, 0) == 0x0);
    check(gfx.getPixel(0, 1, 0) == 0x1);
    check(gfx.getPixel(0, 2, 0) == 0x1);
    check(gfx.getPixel(0, 3, 0) == 0x2);
    check(gfx.getPixel(0, 0, 1) == 0x4);
    check(gfx.getPixel(0, 1, 1) == 0x5);

    for (auto tile = 0; tile < 2; ++tile)
        for (auto y = 0; y < 8; ++y)
            for (auto x = 0; x < 8; ++x)
            {
                auto byte = rom[tile * 32 + y * 4 + x / 2];
                auto expected = x % 2 == 0 ? byte >> 4 : byte & 0x0F;
                check(gfx.getPixel(tile, x, y) == expected);
            }
};

auto tPastEnd = test("GfxDecoder/bitsPastTheRomReadZeroAndCodesWrap") = []
{
    auto rom = std::array<std::uint8_t, 4> {0xFF, 0xFF, 0xFF, 0xFF};
    auto gfx = GfxSet {planar8x8({0}, 2), {rom.data(), rom.size()}};

    check(gfx.getPixel(0, 7, 3) == 1);
    check(gfx.getPixel(0, 0, 4) == 0);
    check(gfx.isElementAll(1, 0));
    check(!gfx.isElementAll(0, 0));

    // Code 2 is code 0 again, -1 is code 1.
    check(gfx.getElement(2) == gfx.getElement(0));
    check(gfx.getElement(-1) == gfx.getElement(1));
};

} // namespace GfxDecoderTests
