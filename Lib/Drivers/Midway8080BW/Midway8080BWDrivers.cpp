#include "Midway8080BWDrivers.h"

#include <eacp/Core/Utils/Format.h>

#include <exception>

namespace Emulate
{
namespace
{
constexpr auto boardName = "midway8080bw";

MachineFactory makeFactory(Midway8080BWOptions options)
{
    return [options](const RomImage& image, const SampleSet& samples)
    {
        auto rom =
            eacp::Span<const std::uint8_t> {image.bytes.data(), image.bytes.size()};
        return eacp::OwningPointer<Machine> {
            eacp::makeOwned<Midway8080BW>(rom, samples, options)};
    };
}

DriverInfo makeDriver(std::string name,
                      std::string description,
                      RomLayout roms,
                      Midway8080BWOptions options)
{
    auto driver = DriverInfo {};
    driver.name = std::move(name);
    driver.description = std::move(description);
    driver.board = boardName;
    driver.machine = Midway8080BW::makeInfo();
    driver.roms = std::move(roms);
    driver.sampleNames = Midway8080BW::getSampleNames();
    driver.create = makeFactory(options);
    return driver;
}
} // namespace

DriverInfo makeMidway8080BWDriver()
{
    return makeDriver(boardName,
                      Midway8080BW::makeInfo().description,
                      Midway8080BW::getSingleRomLayout("midway8080bw.bin"),
                      {});
}

DriverInfo makeMidway8080BWDriver(const Midway8080BWGame& game)
{
    auto roms = game.roms;

    if (roms.regionSize == 0)
        roms.regionSize = Midway8080BW::romSize;

    auto driver = makeDriver(game.name, game.description, roms, game.options);
    driver.year = game.year;
    driver.manufacturer = game.manufacturer;
    return driver;
}

void addMidway8080BWDrivers(DriverRegistry& registry)
{
    registry.add(makeMidway8080BWDriver());
}

std::string addMidway8080BWGames(DriverRegistry& registry, std::string_view json)
{
    auto parsed = Miro::JSON {};

    try
    {
        parsed = Miro::Json::parse(json);
    }
    catch (const std::exception& error)
    {
        return eacp::Strings::format("Bad game list: {}", error.what());
    }

    return addParsedMidway8080BWGames(registry, parsed);
}

std::string addParsedMidway8080BWGames(DriverRegistry& registry,
                                       const Miro::JSON& parsed)
{
    auto games = eacp::Vector<Midway8080BWGame> {};

    if (!parsed.isArray())
        return "Expected a JSON array of games";

    try
    {
        Miro::fromJSON(games, parsed);
    }
    catch (const std::exception& error)
    {
        return eacp::Strings::format("Bad game list: {}", error.what());
    }

    for (auto& game: games)
    {
        if (game.name.empty() || game.roms.files.empty())
            return "Every game needs a name and its ROM files";

        if (game.roms.regionSize > Midway8080BW::romSize)
            return eacp::Strings::format("{}: the ROM region is over 8K", game.name);

        if (!registry.add(makeMidway8080BWDriver(game)))
            return eacp::Strings::format("{}: the name is taken", game.name);
    }

    return {};
}

} // namespace Emulate
