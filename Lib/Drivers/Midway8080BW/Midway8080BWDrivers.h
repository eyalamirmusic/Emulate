#pragma once

#include "Midway8080BW.h"
#include "../Registry/DriverRegistry.h"

#include <string>
#include <string_view>

namespace Emulate
{
// A game on the Midway 8080 board, as data: its catalogue entry, its ROM
// files (names, places, sizes and optional hashes) and its board options (DIP
// switch defaults, which sounds loop, the watchdog). Nothing here names a
// commercial game: a user or a test supplies these, in code or as JSON.
struct Midway8080BWGame
{
    MIRO_REFLECT(name, description, year, manufacturer, roms, options)

    std::string name;
    std::string description;
    std::string year;
    std::string manufacturer;

    // regionSize 0 means the board's whole ROM space.
    RomLayout roms;
    Midway8080BWOptions options;
};

// The board itself, "midway8080bw": one 8K image named midway8080bw.bin, the
// default options. A frontend may load it with another layout (any single
// image, or four 2K chips) through loadMachine(driver, source, layout).
DriverInfo makeMidway8080BWDriver();

// A game's driver.
DriverInfo makeMidway8080BWDriver(const Midway8080BWGame& game);

// The registrar for this board family: the generic board.
void addMidway8080BWDrivers(DriverRegistry& registry);

// Adds a game per entry of a JSON array of Midway8080BWGame objects (missing
// fields keep their defaults). Returns why it failed (bad JSON, a game
// without a name or ROM files, a name taken), or empty; games before the
// failing one stay added.
std::string addMidway8080BWGames(DriverRegistry& registry, std::string_view json);

// The same, from an already parsed array: the board's game list parser (see
// GameLists.h).
std::string addParsedMidway8080BWGames(DriverRegistry& registry,
                                       const Miro::JSON& parsed);

} // namespace Emulate
