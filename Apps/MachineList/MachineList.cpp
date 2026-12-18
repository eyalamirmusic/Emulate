#include "MachineList.h"

#include <TestPatternMachine.h>

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <array>
#include <exception>

namespace Emulate
{
namespace
{
constexpr std::string_view midwayBoard = "midway8080bw";

DriverInfo makeTestPatternDriver()
{
    auto driver = DriverInfo {};
    driver.machine = TestPatternMachine::makeInfo();
    driver.name = TestPatternMachine::name;
    driver.board = TestPatternMachine::name;
    driver.description = "Test pattern: colour bars, a bouncing box and a tone";
    driver.create = [](const RomImage&, const SampleSet&)
    { return eacp::OwningPointer<Machine> {eacp::makeOwned<TestPatternMachine>()}; };
    return driver;
}

DriverRegistry makeRegistry()
{
    auto registry = DriverRegistry {};
    registry.add(makeTestPatternDriver());

    for (auto registrar: getBuiltInRegistrars())
        registrar(registry);

    return registry;
}

bool isSingleImage(const eacp::FilePath& path)
{
    return eacp::Files::isFile(path) && !path.hasExtension("zip");
}

RomSource makeSource(const MachineSettings& settings)
{
    auto path = eacp::FilePath {settings.roms};

    if (!isSingleImage(path))
        return RomSource {path};

    auto folder = path.parentDirectory();
    return RomSource {folder.empty() ? eacp::FilePath {"."} : folder};
}

bool isGenericBoard(const DriverInfo& driver)
{
    return driver.name == driver.board;
}

// The generic Midway board's chips in a folder or zip named after the set:
// invaders.h to invaders.e in invaders.zip.
RomLayout getSetNamedLayout(const eacp::FilePath& path)
{
    static constexpr auto sockets = std::array {"h", "g", "f", "e"};
    auto stem = path.stem();
    auto names = std::array<std::string, 4> {};

    for (auto i = 0; i < 4; ++i)
        names[i] = stem + "." + sockets[i];

    return Midway8080BW::getRomLayout({names[0], names[1], names[2], names[3]});
}

// The Apps' layout rules for Midway 8080 drivers, ahead of the driver's own
// layout: `--rom-file`s name the chips; a single image file is the whole 8K;
// the generic board, when its own midway8080bw.bin is not there, takes the
// set-named chips.
RomLayout chooseLayout(const DriverInfo& driver,
                       const MachineSettings& settings,
                       const RomSource& source,
                       std::string& error)
{
    auto path = eacp::FilePath {settings.roms};
    auto& files = settings.romFiles;

    if (driver.board != midwayBoard)
    {
        if (!files.empty())
            error = "--rom-file only applies to Midway 8080 drivers";

        return driver.roms;
    }

    if (files.size() == 1)
        return Midway8080BW::getSingleRomLayout(files[0]);

    if (files.size() == 4)
        return Midway8080BW::getRomLayout({files[0], files[1], files[2], files[3]});

    if (!files.empty())
    {
        error = "Give one ROM file (an 8K image) or four (sockets H, G, F, E)";
        return {};
    }

    if (isSingleImage(path))
        return Midway8080BW::getSingleRomLayout(path.fileName());

    if (isGenericBoard(driver) && !driver.roms.files.empty()
        && !source.read(driver.roms.files[0].name))
        return getSetNamedLayout(path);

    return driver.roms;
}

// The board a source fits when no game's files are all there: the generic
// board, taking the files as the layout rules above find them.
const DriverInfo* findGenericBoard(const DriverRegistry& registry)
{
    for (auto& driver: registry.getDrivers())
        if (driver.needsRoms() && isGenericBoard(driver))
            return &driver;

    return nullptr;
}

// Whether the generic board is worth trying on a source: at least one of the
// files the layout rules give it is there. A layout error (from --rom-file) is
// left for loadDriver to report.
bool fitsGenericBoard(const DriverInfo& board,
                      const MachineSettings& settings,
                      const RomSource& source)
{
    auto error = std::string {};
    auto layout = chooseLayout(board, settings, source, error);

    if (!error.empty())
        return true;

    for (auto& file: layout.files)
        if (source.read(file.name))
            return true;

    return false;
}
} // namespace

DriverRegistry& getDriverRegistry()
{
    static auto registry = makeRegistry();
    return registry;
}

std::string_view getDefaultMachineName()
{
    return getDriverRegistry().getDrivers()[0].name;
}

std::string addGameList(const std::string& path)
{
    try
    {
        return addGameList(getDriverRegistry(),
                           eacp::Files::readFile(path),
                           getBuiltInGameListFormats());
    }
    catch (const std::exception& error)
    {
        return eacp::Strings::format("Can't read {}: {}", path, error.what());
    }
}

const DriverInfo* resolveDriver(std::string_view name,
                                const MachineSettings& settings,
                                std::string& error)
{
    auto& registry = getDriverRegistry();

    if (name.empty() && settings.roms.empty())
        name = getDefaultMachineName();

    if (!name.empty())
    {
        auto* driver = registry.find(name);

        if (driver == nullptr)
            error = eacp::Strings::format("No machine named {}", name);

        return driver;
    }

    auto source = makeSource(settings);

    if (!source.isValid())
    {
        error = eacp::Strings::format("Can't open ROMs at {}", settings.roms);
        return nullptr;
    }

    if (auto* best = registry.identifyBest(source))
        return best;

    auto* board = findGenericBoard(registry);

    if (board != nullptr && fitsGenericBoard(*board, settings, source))
        return board;

    error = eacp::Strings::format("No supported driver recognises the ROM set {}",
                                  eacp::FilePath {settings.roms}.fileName());
    return nullptr;
}

LoadedMachine loadDriver(const DriverInfo& driver, const MachineSettings& settings)
{
    if (!driver.needsRoms())
        return {driver.create({}, {}), {}};

    if (settings.roms.empty())
        return {{}, eacp::Strings::format("{} needs ROMs (--roms)", driver.name)};

    auto source = makeSource(settings);

    if (!source.isValid())
        return {{}, eacp::Strings::format("Can't open ROMs at {}", settings.roms)};

    auto error = std::string {};
    auto layout = chooseLayout(driver, settings, source, error);

    if (!error.empty())
        return {{}, error};

    return loadMachine(driver, source, layout);
}

LoadedMachine createMachine(std::string_view name, const MachineSettings& settings)
{
    auto error = std::string {};
    auto* driver = resolveDriver(name, settings, error);

    if (driver == nullptr)
        return {{}, error};

    return loadDriver(*driver, settings);
}
} // namespace Emulate
