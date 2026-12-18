#include "BuiltInDrivers.h"

#include "../Midway8080BW/Midway8080BWDrivers.h"
#include "../NamcoZ80Maze/NamcoZ80MazeDrivers.h"
#include "../Technos68k/Technos68kDrivers.h"

#include <array>

namespace Emulate
{
namespace
{
constexpr auto registrars = std::array<DriverRegistry::Registrar, 3> {
    addMidway8080BWDrivers,
    addNamcoZ80MazeDrivers,
    addTechnos68kDrivers,
};

constexpr auto gameListFormats = std::array<GameListFormat, 1> {
    GameListFormat {"midway8080bw", addParsedMidway8080BWGames},
};
} // namespace

eacp::Span<const DriverRegistry::Registrar> getBuiltInRegistrars()
{
    return {registrars.data(), static_cast<int>(registrars.size())};
}

eacp::Span<const GameListFormat> getBuiltInGameListFormats()
{
    return {gameListFormats.data(), static_cast<int>(gameListFormats.size())};
}

DriverRegistry makeBuiltInRegistry()
{
    return DriverRegistry {getBuiltInRegistrars()};
}

} // namespace Emulate
