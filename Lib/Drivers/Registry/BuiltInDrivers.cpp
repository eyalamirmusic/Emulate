#include "BuiltInDrivers.h"

#include "../Midway8080BW/Midway8080BWDrivers.h"
#include "../NamcoZ80Maze/NamcoZ80MazeDrivers.h"

#include <array>

namespace Emulate
{
namespace
{
constexpr auto registrars = std::array<DriverRegistry::Registrar, 2> {
    addMidway8080BWDrivers,
    addNamcoZ80MazeDrivers,
};
} // namespace

eacp::Span<const DriverRegistry::Registrar> getBuiltInRegistrars()
{
    return {registrars.data(), static_cast<int>(registrars.size())};
}

DriverRegistry makeBuiltInRegistry()
{
    return DriverRegistry {getBuiltInRegistrars()};
}

} // namespace Emulate
