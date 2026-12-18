#pragma once

#include "Technos68k.h"
#include "../Registry/DriverRegistry.h"

namespace Emulate
{
// The ROM files the board driver looks for, as the chips are labelled on the
// board (part number and position) and with their CRC32s, so a set is
// recognised by its files: the 68000 program 31a14-2.ic18 (even) and
// 31a13-2.ic19 (odd), the Z80 program 31a11-2.ic42, the text tiles
// 31a12-0.ic33, the background tiles 31j0.ic1 and 31j1.ic2, the sprites
// 31j2.ic8 to 31j9.ic15 and the samples 31j10.ic73.
Technos68kRomFiles getTechnos68kDefaultFiles();

// The board itself, "technos68k", with the default files and options.
DriverInfo makeTechnos68kDriver();

// The registrar for this board family.
void addTechnos68kDrivers(DriverRegistry& registry);

} // namespace Emulate
