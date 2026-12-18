#include "NamcoZ80MazeDrivers.h"

#include <eacp/Core/Utils/Format.h>

#include <exception>

namespace Emulate
{
namespace
{
constexpr auto boardName = "namcoz80maze";

MachineFactory makeFactory(NamcoZ80MazeOptions options)
{
    return [options](const RomImage& image, const SampleSet&)
    {
        auto region =
            eacp::Span<const std::uint8_t> {image.bytes.data(), image.bytes.size()};
        return eacp::OwningPointer<Machine> {
            eacp::makeOwned<NamcoZ80Maze>(region, options)};
    };
}

DriverInfo makeDriver(std::string name,
                      std::string description,
                      const NamcoZ80MazeRomFiles& files,
                      NamcoZ80MazeOptions options)
{
    auto driver = DriverInfo {};
    driver.name = std::move(name);
    driver.description = std::move(description);
    driver.board = boardName;
    driver.machine = NamcoZ80Maze::makeInfo();
    driver.roms = NamcoZ80Maze::getRomLayout(files);
    driver.create = makeFactory(options);
    return driver;
}

bool namesEveryFile(const NamcoZ80MazeRomFiles& files)
{
    for (auto& name: files.program)
        if (name.empty())
            return false;

    return !files.tiles.empty() && !files.sprites.empty()
           && !files.colourProm.empty() && !files.lookupProm.empty()
           && !files.soundProm.empty();
}
} // namespace

NamcoZ80MazeRomFiles getNamcoZ80MazeDefaultFiles()
{
    auto files = NamcoZ80MazeRomFiles {};

    for (auto index = 0; index < 4; ++index)
        files.program[index] = eacp::Strings::format("program{}.bin", index);

    files.tiles = "tiles.bin";
    files.sprites = "sprites.bin";
    files.colourProm = "colour.prom";
    files.lookupProm = "lookup.prom";
    files.soundProm = "sound.prom";
    return files;
}

DriverInfo makeNamcoZ80MazeDriver()
{
    return makeDriver(boardName,
                      NamcoZ80Maze::makeInfo().description,
                      getNamcoZ80MazeDefaultFiles(),
                      {});
}

DriverInfo makeNamcoZ80MazeDriver(const NamcoZ80MazeGame& game)
{
    auto driver = makeDriver(game.name, game.description, game.roms, game.options);
    driver.year = game.year;
    driver.manufacturer = game.manufacturer;
    return driver;
}

void addNamcoZ80MazeDrivers(DriverRegistry& registry)
{
    registry.add(makeNamcoZ80MazeDriver());
}

std::string addNamcoZ80MazeGames(DriverRegistry& registry, std::string_view json)
{
    auto games = eacp::Vector<NamcoZ80MazeGame> {};

    try
    {
        auto parsed = Miro::Json::parse(json);

        if (!parsed.isArray())
            return "Expected a JSON array of games";

        Miro::fromJSON(games, parsed);
    }
    catch (const std::exception& error)
    {
        return eacp::Strings::format("Bad game list: {}", error.what());
    }

    for (auto& game: games)
    {
        if (game.name.empty() || !namesEveryFile(game.roms))
            return "Every game needs a name and all nine ROM file names";

        if (!registry.add(makeNamcoZ80MazeDriver(game)))
            return eacp::Strings::format("{}: the name is taken", game.name);
    }

    return {};
}

} // namespace Emulate
