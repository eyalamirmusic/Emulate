#pragma once

#include "DriverRegistry.h"
#include "GameLists.h"

namespace Emulate
{
// Every board family's registrar in this library, in listing order. A new
// board adds its add<Board>Drivers function here.
eacp::Span<const DriverRegistry::Registrar> getBuiltInRegistrars();

// Every board family's game list parser, for addGameList. A board that takes
// games from JSON adds its {board name, parser} here. The Midway 8080
// board stays first: lists without a "board" are its own.
eacp::Span<const GameListFormat> getBuiltInGameListFormats();

// A registry of every driver this library has.
DriverRegistry makeBuiltInRegistry();

} // namespace Emulate
