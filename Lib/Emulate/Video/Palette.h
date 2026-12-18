#pragma once

#include "Bitmap.h"
#include "Picture.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>

namespace Emulate
{
// A resistor DAC, as colour outputs of the era were built: each input bit
// drives the output node through its own resistor from a logic level (the
// supply when set, ground when clear), with an optional pull-down to ground
// and pull-up to the supply on the node. By superposition the output, as a
// fraction of the supply, is
//
//   (sum of 1/R over set bits + 1/pullUp) / (sum of every 1/R, the pull-down
//                                             and pull-up included)
//
// so each bit's weight is its conductance over the node's total conductance.
// Resistances are in ohms; 0 for the pull-down or pull-up means none.
class ResistorDac
{
public:
    ResistorDac() = default;
    ResistorDac(eacp::Span<const double> resistors,
                double pullDown = 0.0,
                double pullUp = 0.0);

    int getNumBits() const noexcept { return weights.size(); }

    // Bit i's share of the supply: input bit 0 is resistors[0].
    double getWeight(int bit) const noexcept { return weights[bit]; }

    // The output for these input bits, as a fraction of the supply.
    double getOutput(int bits) const noexcept;
    double getMaxOutput() const noexcept
    {
        return getOutput((1 << getNumBits()) - 1);
    }

private:
    eacp::Vector<double> weights;
    double offset = 0.0;
};

// One colour channel fed from a PROM: the DAC's input i is bit bits[i] of the
// PROM byte at promOffset + colour index.
struct ColourPromChannel
{
    int promOffset = 0;
    eacp::Vector<int> bits;
    ResistorDac dac;
};

// How output levels become 0-255:
//   perChannel: each channel's full output is 255.
//   shared: the brightest channel's full output is 255, the others in
//           proportion, as when the DACs drive the monitor alike.
//   absolute: the supply is 255.
enum class DacScaling
{
    perChannel,
    shared,
    absolute
};

struct ColourPromLayout
{
    ColourPromChannel red;
    ColourPromChannel green;
    ColourPromChannel blue;
    DacScaling scaling = DacScaling::perChannel;
};

// The colours a screen bitmap's pens finally index.
class Palette
{
public:
    Palette() = default;
    explicit Palette(int size);

    // `numColours` colours, colour i from the PROM bytes the layout points
    // at for i. Bytes past the end of the PROM read as 0.
    static Palette fromColourProm(eacp::Span<const std::uint8_t> prom,
                                  int numColours,
                                  const ColourPromLayout& layout);

    int getSize() const noexcept { return colours.size(); }
    void setSize(int newSize) { colours.resize(newSize, Rgba {0, 0, 0, 255}); }

    Rgba getColour(int index) const noexcept { return colours[index]; }
    void setColour(int index, Rgba colour) noexcept { colours[index] = colour; }

    eacp::Span<const Rgba> getColours() const noexcept { return colours; }

private:
    eacp::Vector<Rgba> colours;
};

// A colour lookup PROM: a pen (gfx colour * granularity + pixel) to a palette
// index, with a transparency flag per pen. Boards that make a pixel see-through
// by the colour it looks up, not its raw value, mark those pens here.
class ColourLookup
{
public:
    ColourLookup() = default;
    explicit ColourLookup(int size);

    // Entry i is (prom[i] & mask) + paletteBase, for `size` entries.
    static ColourLookup fromProm(eacp::Span<const std::uint8_t> prom,
                                 int size,
                                 int mask = 0xFF,
                                 int paletteBase = 0);

    int getSize() const noexcept { return entries.size(); }

    Pen get(int pen) const noexcept { return entries[pen]; }
    void set(int pen, Pen paletteIndex) noexcept { entries[pen] = paletteIndex; }

    bool isTransparent(int pen) const noexcept { return transparent[pen] != 0; }
    void setTransparent(int pen, bool shouldBeTransparent) noexcept
    {
        transparent[pen] = shouldBeTransparent ? 1 : 0;
    }

    // Every pen that looks up `paletteIndex` becomes transparent.
    void makeColourTransparent(Pen paletteIndex) noexcept;

    const Pen* getEntries() const noexcept { return entries.data(); }
    const std::uint8_t* getTransparency() const noexcept
    {
        return transparent.data();
    }

private:
    eacp::Vector<Pen> entries;
    eacp::Vector<std::uint8_t> transparent;
};

// How drawers turn a decoded pixel into the pen they write. The pen is
// colour * granularity + pixel; through a lookup it becomes lookup.get(pen)
// and is skipped where the lookup marks it transparent, otherwise it is
// written as penBase + pen. Either way a raw pixel equal to transparentPixel
// (-1 for none) is never drawn.
struct PenMapping
{
    const ColourLookup* lookup = nullptr;
    int penBase = 0;
    int transparentPixel = 0;
};

// The final step of a frame: each pen of `area` (the whole bitmap by default)
// through the palette into `picture`, which is sized to the area. Pens past
// the palette's end show black.
void renderToPicture(const IndexedBitmap& bitmap,
                     const Palette& palette,
                     Picture& picture);

void renderToPicture(const IndexedBitmap& bitmap,
                     const Palette& palette,
                     Rect area,
                     Picture& picture);

} // namespace Emulate
