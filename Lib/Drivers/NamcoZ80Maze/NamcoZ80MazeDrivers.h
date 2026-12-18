#pragma once

#include "NamcoZ80Maze.h"
#include "../Registry/DriverRegistry.h"

#include <string>
#include <string_view>

namespace Emulate
{
// A game on the Namco Z80 maze board, as data: its catalogue entry, its ROM
// file names by chip and its board options. Nothing here names a commercial
// game: a user or a test supplies these, in code or as JSON.
struct NamcoZ80MazeGame
{
    MIRO_REFLECT(name, description, year, manufacturer, roms, options)

    std::string name;
    std::string description;
    std::string year;
    std::string manufacturer;
    NamcoZ80MazeRomFiles roms;
    NamcoZ80MazeOptions options;
};

// The ROM file names the board driver looks for: program0.bin to
// program3.bin (4K each, 0000 to 3000), tiles.bin and sprites.bin (4K each),
// colour.prom (32 bytes), lookup.prom and sound.prom (256 bytes each).
NamcoZ80MazeRomFiles getNamcoZ80MazeDefaultFiles();

// The board itself, "namcoz80maze", with the default files and options.
DriverInfo makeNamcoZ80MazeDriver();

// A game's driver.
DriverInfo makeNamcoZ80MazeDriver(const NamcoZ80MazeGame& game);

// The registrar for this board family: the generic board.
void addNamcoZ80MazeDrivers(DriverRegistry& registry);

// Adds a game per entry of a JSON array of NamcoZ80MazeGame objects (missing
// fields keep their defaults). Returns why it failed (bad JSON, a game
// without a name or with a ROM file unnamed, a name taken), or empty; games
// before the failing one stay added.
std::string addNamcoZ80MazeGames(DriverRegistry& registry, std::string_view json);

} // namespace Emulate
