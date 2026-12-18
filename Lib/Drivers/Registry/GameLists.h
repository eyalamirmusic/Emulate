#pragma once

#include "DriverRegistry.h"

#include <Miro/Json.h>

#include <string>
#include <string_view>

namespace Emulate
{
// Adds a driver per entry of a game list's "games" array, for one board
// family. Returns why it failed, or empty; games before the failing one stay
// added.
using GameListParser = std::string (*)(DriverRegistry& registry,
                                       const Miro::JSON& games);

// The game list parser of one board family, chosen by a list's "board".
struct GameListFormat
{
    std::string_view board;
    GameListParser addGames = nullptr;
};

// Adds the games of a JSON game list:
//
//   {
//       "board": "midway8080bw",
//       "games": [ ...the board's game objects... ]
//   }
//
// The board picks the parser among `formats`. A list without a board, or a
// bare array of games (the older form), goes to the first format. Returns why
// it failed (bad JSON, an unknown board, the parser's own error), or empty.
std::string addGameList(DriverRegistry& registry,
                        std::string_view json,
                        eacp::Span<const GameListFormat> formats);

} // namespace Emulate
