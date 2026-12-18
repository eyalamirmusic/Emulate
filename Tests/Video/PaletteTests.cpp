// Palettes: resistor DAC weights against values worked by hand from the
// conductances, colour PROM decoding under each scaling, the colour lookup
// PROM with per-colour transparency, and the final pen-to-RGBA pass.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <array>
#include <cmath>

namespace PaletteTests
{
using namespace nano;
using namespace VideoTestSupport;
using Emulate::ColourLookup;
using Emulate::ColourPromLayout;
using Emulate::DacScaling;
using Emulate::Palette;
using Emulate::Picture;
using Emulate::ResistorDac;
using Emulate::Rgba;

namespace
{
constexpr auto threeBits = std::array<double, 3> {1000.0, 470.0, 220.0};
constexpr auto twoBits = std::array<double, 2> {470.0, 220.0};

bool near(double a, double b)
{
    return std::abs(a - b) < 1e-6;
}

// Red in bits 0-2, green 3-5, blue 6-7 of one byte per colour.
ColourPromLayout byteLayout(double bluePullDown, DacScaling scaling)
{
    auto layout = ColourPromLayout {};
    layout.red = {0, {0, 1, 2}, ResistorDac {threeBits}};
    layout.green = {0, {3, 4, 5}, ResistorDac {threeBits}};
    layout.blue = {0, {6, 7}, ResistorDac {twoBits, bluePullDown}};
    layout.scaling = scaling;
    return layout;
}
} // namespace

auto tWeights = test("Palette/resistorWeightsAreConductanceShares") = []
{
    // 1k, 470R, 220R: conductances 1.0, 2.12766, 4.54545 mS of 7.67311 mS.
    auto dac = ResistorDac {threeBits};
    check(dac.getNumBits() == 3);
    check(std::abs(dac.getWeight(0) - 0.130325) < 1e-6);
    check(std::abs(dac.getWeight(1) - 0.277288) < 1e-6);
    check(std::abs(dac.getWeight(2) - 0.592387) < 1e-6);
    check(near(dac.getMaxOutput(), 1.0));

    // A 470R pull-down on 470R/220R: 2.12766 + 4.54545 + 2.12766 mS.
    auto pulled = ResistorDac {twoBits, 470.0};
    check(std::abs(pulled.getWeight(0) - 0.241758) < 1e-6);
    check(std::abs(pulled.getWeight(1) - 0.516484) < 1e-6);
    check(std::abs(pulled.getMaxOutput() - 0.758242) < 1e-6);

    // A 4.7k pull-up lifts the floor to 0.212766 / 7.885877 of the supply.
    auto lifted = ResistorDac {threeBits, 0.0, 4700.0};
    check(std::abs(lifted.getOutput(0) - 0.026981) < 1e-6);
    check(near(lifted.getMaxOutput(), 1.0));
};

auto tPerChannel = test("Palette/promColoursScalePerChannel") = []
{
    auto prom =
        std::array<std::uint8_t, 8> {0x00, 0x01, 0x02, 0x04, 0x03, 0x38, 0x40, 0xC0};
    auto palette = Palette::fromColourProm(
        {prom.data(), prom.size()}, 8, byteLayout(470.0, DacScaling::perChannel));

    check(palette.getSize() == 8);
    check(palette.getColour(0) == Rgba {0, 0, 0, 255});

    // 0.130325, 0.277288, 0.592387 and 0.407613 of 255.
    check(palette.getColour(1) == Rgba {33, 0, 0, 255});
    check(palette.getColour(2) == Rgba {71, 0, 0, 255});
    check(palette.getColour(3) == Rgba {151, 0, 0, 255});
    check(palette.getColour(4) == Rgba {104, 0, 0, 255});
    check(palette.getColour(5) == Rgba {0, 255, 0, 255});

    // Blue's pull-down cancels out against its own full scale.
    check(palette.getColour(6) == Rgba {0, 0, 81, 255});
    check(palette.getColour(7) == Rgba {0, 0, 255, 255});
};

auto tShared = test("Palette/sharedScalingKeepsChannelsInProportion") = []
{
    auto prom = std::array<std::uint8_t, 3> {0x40, 0x80, 0xC0};
    auto palette = Palette::fromColourProm(
        {prom.data(), prom.size()}, 3, byteLayout(470.0, DacScaling::shared));

    // Red and green reach the full supply, so blue is 0.241758, 0.516484 and
    // 0.758242 of 255.
    check(palette.getColour(0) == Rgba {0, 0, 62, 255});
    check(palette.getColour(1) == Rgba {0, 0, 132, 255});
    check(palette.getColour(2) == Rgba {0, 0, 193, 255});
};

auto tAbsolute = test("Palette/absoluteScalingIsAgainstTheSupply") = []
{
    auto layout = ColourPromLayout {};
    layout.red = {0, {0, 1, 2}, ResistorDac {threeBits, 1000.0}};
    layout.scaling = DacScaling::absolute;

    auto prom = std::array<std::uint8_t, 2> {0x07, 0x04};
    auto palette = Palette::fromColourProm({prom.data(), prom.size()}, 2, layout);

    // 7.67311 / 8.67311 = 0.884701 and 4.54545 / 8.67311 = 0.524086 of 255.
    check(palette.getColour(0) == Rgba {226, 0, 0, 255});
    check(palette.getColour(1) == Rgba {134, 0, 0, 255});

    layout.scaling = DacScaling::perChannel;
    palette = Palette::fromColourProm({prom.data(), prom.size()}, 2, layout);
    check(palette.getColour(0) == Rgba {255, 0, 0, 255});
};

auto tSplitProms = test("Palette/channelsFromSeparatePromRegions") = []
{
    // Three 4-bit PROMs one after another: red at 0, green at 4, blue at 8.
    auto layout = ColourPromLayout {};
    auto fourBits = std::array<double, 4> {2000.0, 1000.0, 500.0, 250.0};
    layout.red = {0, {0, 1, 2, 3}, ResistorDac {fourBits}};
    layout.green = {4, {0, 1, 2, 3}, ResistorDac {fourBits}};
    layout.blue = {8, {0, 1, 2, 3}, ResistorDac {fourBits}};

    auto prom = std::array<std::uint8_t, 12> {
        0xF, 0x0, 0x8, 0x1, 0x0, 0xF, 0x8, 0x2, 0x0, 0x0, 0xF, 0x4};
    auto palette = Palette::fromColourProm({prom.data(), prom.size()}, 4, layout);

    // Binary-weighted: bit n is 2^n / 15 of full scale.
    check(palette.getColour(0) == Rgba {255, 0, 0, 255});
    check(palette.getColour(1) == Rgba {0, 255, 0, 255});
    check(palette.getColour(2) == Rgba {136, 136, 255, 255});
    check(palette.getColour(3) == Rgba {17, 34, 68, 255});
};

auto tLookup = test("Palette/lookupPromAndTransparentColours") = []
{
    auto prom = std::array<std::uint8_t, 6> {0xF0, 0xF3, 0x05, 0x00, 0x13, 0x07};
    auto lookup = ColourLookup::fromProm({prom.data(), prom.size()}, 8, 0x0F, 16);

    check(lookup.getSize() == 8);
    check(lookup.get(0) == 16);
    check(lookup.get(1) == 19);
    check(lookup.get(2) == 21);
    check(lookup.get(4) == 19);
    check(lookup.get(6) == 16);

    lookup.makeColourTransparent(19);
    check(!lookup.isTransparent(0));
    check(lookup.isTransparent(1));
    check(lookup.isTransparent(4));

    lookup.setTransparent(4, false);
    check(!lookup.isTransparent(4));
};

auto tRender = test("Palette/renderToPictureLooksUpEachPen") = []
{
    auto palette = Palette {3};
    palette.setColour(1, {10, 20, 30, 255});
    palette.setColour(2, {40, 50, 60, 255});

    auto bitmap = IndexedBitmap {4, 3};
    bitmap.fill(1);
    bitmap.set(2, 1, 2);
    bitmap.set(3, 2, 99);

    auto picture = Picture {};
    renderToPicture(bitmap, palette, picture);
    check(picture.getWidth() == 4 && picture.getHeight() == 3);
    check(picture.getPixel(0, 0) == Rgba {10, 20, 30, 255});
    check(picture.getPixel(2, 1) == Rgba {40, 50, 60, 255});
    check(picture.getPixel(3, 2) == Rgba {0, 0, 0, 255});

    renderToPicture(bitmap, palette, Rect {1, 1, 3, 2}, picture);
    check(picture.getWidth() == 2 && picture.getHeight() == 1);
    check(picture.getPixel(1, 0) == Rgba {40, 50, 60, 255});
};

} // namespace PaletteTests
