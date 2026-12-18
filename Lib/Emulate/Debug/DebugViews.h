#pragma once

#include "../Video/GfxDecoder.h"
#include "../Video/Palette.h"
#include "../Video/Tilemap.h"

#include <eacp/Core/Utils/Containers.h>

#include <string>

namespace Emulate
{
// A palette a debugger can show: the colours a board's pens index.
struct DebugPalette
{
    std::string name;
    const Palette* palette = nullptr;
};

// A decoded graphics ROM, with how its pixels become colours: a pen is
// colour * granularity + pixel, through `lookup` when there is one, into
// `palette`. `numColours` is how many colour codes the board can give it.
struct DebugGfxSet
{
    std::string name;
    const GfxSet* gfx = nullptr;
    const Palette* palette = nullptr;
    const ColourLookup* lookup = nullptr;
    int numColours = 1;
};

// A tilemap, drawn whole into a bitmap of its own size and shown through
// `palette`. Drawing reads the video RAM as it is now and changes nothing.
struct DebugTilemap
{
    std::string name;
    Tilemap* tilemap = nullptr;
    const Palette* palette = nullptr;
};

// What a driver offers a debugger of its video hardware, through
// Machine::getDebugViews(). Everything is optional: a board with a plain
// bitmap may list only a palette. The pointers stay valid for the machine's
// life, and are used only on the thread that runs it, between frames.
class DebugViews
{
public:
    virtual ~DebugViews() = default;

    virtual eacp::Vector<DebugPalette> getDebugPalettes() { return {}; }
    virtual eacp::Vector<DebugGfxSet> getDebugGfxSets() { return {}; }
    virtual eacp::Vector<DebugTilemap> getDebugTilemaps() { return {}; }
};

} // namespace Emulate
