// The driver registry: built from explicit registrar functions, drivers found
// by name, game entries registered as data (in code or JSON) with their DIP
// switches and looping sounds, ROM folders and zips identified by file names,
// sizes and optional hashes, and machines loaded from them that run the same
// as one built from the bytes. Every game here is a made-up entry over the
// homebrew board test ROM.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Zip.h>

#include <array>
#include <string>
#include <string_view>

namespace RegistryTests
{
using namespace nano;
using namespace DriversTestSupport;
using Emulate::DriverInfo;
using Emulate::DriverRegistry;
using Emulate::Midway8080BWGame;
using Emulate::RomFile;
using Emulate::RomSource;

namespace
{
constexpr auto chipSize = Midway8080BW::romSize / 4;

Bytes sliceOf(const Bytes& bytes, int offset, int size)
{
    auto slice = Bytes {};

    for (auto i = 0; i < size; ++i)
        slice.add(bytes[offset + i]);

    return slice;
}

eacp::Span<const std::uint8_t> spanOf(const Bytes& bytes)
{
    return eacp::Span<const std::uint8_t> {bytes};
}

// A made-up game: the test ROM as four chips with its own file names, and
// hashes when asked for.
Midway8080BWGame makeGame(std::string name,
                          std::string_view prefix,
                          const Bytes& rom,
                          bool withHashes)
{
    auto game = Midway8080BWGame {};
    game.name = std::move(name);
    game.description = "A made-up game on the board test ROM";
    game.year = "2026";
    game.manufacturer = "Nobody";
    game.options.dipSwitches = {0x01, 0x08};
    game.options.loopingSounds = 0x003;
    game.roms.regionSize = Midway8080BW::romSize;

    for (auto index = 0; index < 4; ++index)
    {
        auto file = RomFile {};
        file.name = eacp::Strings::format("{}.{}", prefix, index);
        file.offset = index * chipSize;
        file.size = chipSize;

        if (withHashes)
            file.crc32 = Emulate::crc32(spanOf(sliceOf(rom, file.offset, chipSize)));

        game.roms.files.add(file);
    }

    return game;
}

void writeGame(const eacp::FilePath& folder,
               const Midway8080BWGame& game,
               const Bytes& rom)
{
    for (auto& file: game.roms.files)
        writeBytes(folder / file.name, sliceOf(rom, file.offset, file.size));
}

void addFakeGames(DriverRegistry& registry)
{
    auto rom = loadTestRom();
    registry.add(
        Emulate::makeMidway8080BWDriver(makeGame("fakegame", "fake", rom, true)));
    registry.add(
        Emulate::makeMidway8080BWDriver(makeGame("fakeclone", "fake", rom, false)));
}

eacp::Vector<std::uint64_t> runFrames(Emulate::Machine& machine, int count)
{
    auto hashes = eacp::Vector<std::uint64_t> {};

    for (auto i = 0; i < count; ++i)
        hashes.add(machine.runFrame().picture.hash());

    return hashes;
}

auto tCrc = test("Registry/crc32MatchesTheStandardCheckValue") = []
{
    auto bytes = toBytes("123456789");
    check(Emulate::crc32(spanOf(bytes)) == 0xCBF43926u);
    check(Emulate::toHex(0xCBF43926u) == "cbf43926");
    check(Emulate::crc32({}) == 0u);
};

auto tBuiltIn = test("Registry/builtInHasTheGenericBoard") = []
{
    auto registry = Emulate::makeBuiltInRegistry();

    check(registry.size() >= 1);
    check(registry.getDrivers()[0].name == "midway8080bw");

    auto* board = registry.find("midway8080bw");
    check(board != nullptr);
    check(board->board == "midway8080bw");
    check(board->needsRoms());
    check(board->roms.regionSize == Midway8080BW::romSize);
    check(board->roms.files.size() == 1);
    check(board->roms.files[0].size == Midway8080BW::romSize);
    check(board->machine.width == Midway8080BW::rasterWidth);
    check(board->machine.rotation == Emulate::Rotation::anticlockwise90);
    check(board->sampleNames.size() == Midway8080BW::numSounds);
    check(board->year.empty());

    // The Namco Z80 maze board follows, with its nine ROM files.
    check(registry.size() >= 2);
    check(registry.getDrivers()[1].name == "namcoz80maze");

    auto* maze = registry.find("namcoz80maze");
    check(maze != nullptr);
    check(maze->board == "namcoz80maze");
    check(maze->roms.regionSize == Emulate::NamcoZ80Maze::regionSize);
    check(maze->roms.files.size() == 9);
    check(maze->machine.rotation == Emulate::Rotation::clockwise90);

    check(registry.find("nosuchgame") == nullptr);
};

auto tRegistrars = test("Registry/isFilledByItsRegistrars") = []
{
    const DriverRegistry::Registrar registrars[] = {Emulate::addMidway8080BWDrivers,
                                                    addFakeGames};
    auto registry =
        DriverRegistry {eacp::Span<const DriverRegistry::Registrar> {registrars, 2}};

    check(registry.size() == 3);
    check(registry.getDrivers()[1].name == "fakegame");

    auto* game = registry.find("fakegame");
    check(game != nullptr);
    check(game->board == "midway8080bw");
    check(game->year == "2026");
    check(game->manufacturer == "Nobody");
    check(game->roms.regionSize == Midway8080BW::romSize);

    // Names are unique, and a driver needs a factory.
    check(!registry.add(Emulate::makeMidway8080BWDriver()));
    auto noFactory = DriverInfo {};
    noFactory.name = "nofactory";
    check(!registry.add(noFactory));
    check(registry.size() == 3);
};

auto tIdentify = test("Registry/identifiesAFolderByNamesSizesAndHashes") = []
{
    auto rom = loadTestRom();
    auto registry = DriverRegistry {};
    Emulate::addMidway8080BWDrivers(registry);
    addFakeGames(registry);

    auto folder = ScratchFolder {"emulate-registry"};
    writeGame(folder.path, makeGame("fakegame", "FAKE", rom, false), rom);

    auto source = RomSource {folder.path};
    auto matches = registry.identify(source);

    // Both fake entries match; the hashed one ranks first.
    check(matches.size() == 2);
    check(matches[0].isComplete());
    check(matches[0].driver->name == "fakegame");
    check(matches[0].filesVerified == 4);
    check(matches[1].driver->name == "fakeclone");
    check(matches[1].filesVerified == 0);
    check(registry.identifyBest(source) == registry.find("fakegame"));
};

auto tIdentifyWrong = test("Registry/reportsMissingAndWrongFiles") = []
{
    auto rom = loadTestRom();
    auto registry = DriverRegistry {};
    addFakeGames(registry);

    auto folder = ScratchFolder {"emulate-registry"};
    auto game = makeGame("fakegame", "fake", rom, false);
    writeGame(folder.path, game, rom);

    // One chip with a flipped byte: right size, wrong CRC; one chip gone.
    auto damaged = sliceOf(rom, chipSize, chipSize);
    damaged[10] ^= 0xFF;
    writeBytes(folder.path / "fake.1", damaged);
    eacp::Files::removeFile(folder.path / "fake.3");

    auto source = RomSource {folder.path};
    auto matches = registry.identify(source);

    check(matches.size() == 2);
    check(!matches[0].isComplete());
    check(registry.identifyBest(source) == nullptr);

    // The unhashed clone misses only the absent chip.
    check(matches[0].driver->name == "fakeclone");
    check(matches[0].missing.size() == 1);
    check(matches[1].missing.size() == 2);

    // Nothing at all matches an empty folder.
    auto empty = ScratchFolder {"emulate-registry-empty"};
    check(registry.identify(RomSource {empty.path}).empty());
};

auto tLoadRomsChecksHashes = test("Registry/loadRomsChecksHashes") = []
{
    auto rom = loadTestRom();
    auto folder = ScratchFolder {"emulate-registry"};
    auto game = makeGame("fakegame", "fake", rom, true);
    writeGame(folder.path, game, rom);

    auto source = RomSource {folder.path};
    check(Emulate::loadRoms(source, game.roms).isValid());

    auto wrongCrc = game.roms;
    wrongCrc.files[2].crc32 = *wrongCrc.files[2].crc32 ^ 1;
    auto image = Emulate::loadRoms(source, wrongCrc);
    check(!image.isValid());
    check(image.error.find("CRC32") != std::string::npos);

    auto withSha = game.roms;
    withSha.files[0].sha256 = std::string(64, '0');
    image = Emulate::loadRoms(source, withSha);
    check(!image.isValid());
    check(image.error.find("SHA-256") != std::string::npos);
};

auto tLoadsFromZip = test("Registry/loadsAMachineFromAZip") = []
{
    auto rom = loadTestRom();
    auto registry = DriverRegistry {};
    addFakeGames(registry);

    auto writer = eacp::Zip::Writer {};
    auto* game = registry.find("fakegame");

    for (auto& file: game->roms.files)
    {
        auto chip = sliceOf(rom, file.offset, file.size);
        writer.add(eacp::Strings::format("set/{}", file.name), spanOf(chip));
    }

    auto folder = ScratchFolder {"emulate-registry"};
    auto zipPath = folder.path / "fake.zip";
    writeBytes(zipPath, writer.finish());

    auto source = RomSource {zipPath};
    check(registry.identifyBest(source) == game);

    auto loaded = Emulate::loadMachine(*game, source);
    check(loaded.isValid());
    check(loaded.error.empty());
    check(loaded.machine->getInfo().name == "midway8080bw");

    // The game's DIP switches reach the board, and it runs as the bytes do.
    auto options = Midway8080BW::Options {};
    options.dipSwitches = {0x01, 0x08};
    options.loopingSounds = 0x003;
    auto direct = Midway8080BW {rom, {}, options};

    check(runFrames(*loaded.machine, 60) == runFrames(direct, 60));

    auto* board = dynamic_cast<Midway8080BW*>(loaded.machine.get());
    auto plain = Midway8080BW {rom};
    runFrames(plain, 60);

    check(board != nullptr);
    check((readByte(*board, BoardTest::input0) & 0x01) == 0x01);
    check((readByte(plain, BoardTest::input0) & 0x01) == 0x00);
};

auto tLoadFailure = test("Registry/loadMachineReportsMissingRoms") = []
{
    auto registry = Emulate::makeBuiltInRegistry();
    auto folder = ScratchFolder {"emulate-registry"};
    auto* board = registry.find("midway8080bw");

    auto loaded = Emulate::loadMachine(*board, RomSource {folder.path});
    check(!loaded.isValid());
    check(loaded.error.find("midway8080bw.bin") != std::string::npos);

    // The generic board takes any single image through its own layout.
    writeBytes(folder.path / "anything.rom", loadTestRom());
    auto layout = Midway8080BW::getSingleRomLayout("anything.rom");
    auto custom = Emulate::loadMachine(*board, RomSource {folder.path}, layout);
    check(custom.isValid());
};

auto tJson = test("Registry/registersGamesFromJson") = []
{
    auto registry = Emulate::makeBuiltInRegistry();

    auto json = std::string_view {R"([
        {
            "name": "jsongame",
            "description": "A made-up game from JSON",
            "year": "1999",
            "roms": {"files": [
                {"name": "j.0", "offset": 0, "size": 4096, "crc32": 1234},
                {"name": "j.1", "offset": 4096, "size": 4096}
            ]},
            "options": {"dipSwitches": {"port0": 1, "port2": 128},
                        "loopingSounds": 5}
        }
    ])"};

    check(Emulate::addMidway8080BWGames(registry, json).empty());

    auto* game = registry.find("jsongame");
    check(game != nullptr);
    check(game->year == "1999");
    check(game->manufacturer.empty());
    check(game->roms.regionSize == Midway8080BW::romSize);
    check(game->roms.fill == 0xFF);
    check(game->roms.files.size() == 2);
    check(game->roms.files[0].crc32 == 1234u);
    check(!game->roms.files[1].crc32.has_value());

    // The same name again, a game without files, and not an array.
    check(!Emulate::addMidway8080BWGames(registry, json).empty());
    check(!Emulate::addMidway8080BWGames(registry, R"([{"name": "nofiles"}])")
               .empty());
    check(!Emulate::addMidway8080BWGames(registry, R"({"name": "x"})").empty());
    check(!Emulate::addMidway8080BWGames(registry, "not json").empty());
    check(registry.find("nofiles") == nullptr);
};

// A second board's game list parser, counting the games it is handed.
int otherBoardGames = 0;

std::string addOtherBoardGames(DriverRegistry&, const Miro::JSON& games)
{
    otherBoardGames += static_cast<int>(games.asArray().size());
    return {};
}

constexpr auto listFormats = std::array<Emulate::GameListFormat, 2> {
    Emulate::GameListFormat {"midway8080bw", Emulate::addParsedMidway8080BWGames},
    Emulate::GameListFormat {"otherboard", addOtherBoardGames},
};

eacp::Span<const Emulate::GameListFormat> getListFormats()
{
    return {listFormats.data(), static_cast<int>(listFormats.size())};
}

constexpr auto oneGame = std::string_view {
    R"([{"name": "listgame", "roms": {"files": [{"name": "l.0", "size": 8192}]}}])"};

std::string makeList(std::string_view boardKey)
{
    return eacp::Strings::format(R"({{{} "games": {}}})", boardKey, oneGame);
}

auto tListBoard = test("Registry/gameListBoardPicksTheParser") = []
{
    auto registry = Emulate::makeBuiltInRegistry();
    auto drivers = registry.size();
    otherBoardGames = 0;

    auto other = R"({"board": "otherboard", "games": [{}, {}]})";
    check(Emulate::addGameList(registry, other, getListFormats()).empty());
    check(otherBoardGames == 2);
    check(registry.size() == drivers);

    auto midway = makeList(R"("board": "midway8080bw",)");
    check(Emulate::addGameList(registry, midway, getListFormats()).empty());
    check(registry.find("listgame") != nullptr);
    check(otherBoardGames == 2);
};

auto tListDefault = test("Registry/gameListWithoutBoardIsMidway") = []
{
    otherBoardGames = 0;

    auto withoutBoard = Emulate::makeBuiltInRegistry();
    check(Emulate::addGameList(withoutBoard, makeList(""), getListFormats())
              .empty());
    check(withoutBoard.find("listgame") != nullptr);

    auto bareArray = Emulate::makeBuiltInRegistry();
    check(Emulate::addGameList(bareArray, oneGame, getListFormats()).empty());
    check(bareArray.find("listgame") != nullptr);
    check(otherBoardGames == 0);

    // The built-in formats read the older lists the same way.
    auto builtIn = Emulate::makeBuiltInRegistry();
    auto formats = Emulate::getBuiltInGameListFormats();
    check(!formats.empty() && formats[0].board == "midway8080bw");
    check(Emulate::addGameList(builtIn, oneGame, formats).empty());
    check(builtIn.find("listgame") != nullptr);
};

auto tListUnknownBoard = test("Registry/gameListUnknownBoardFails") = []
{
    auto registry = Emulate::makeBuiltInRegistry();
    auto drivers = registry.size();

    auto unknown = makeList(R"("board": "nosuchboard",)");
    auto error = Emulate::addGameList(registry, unknown, getListFormats());
    check(error.find("Unknown board \"nosuchboard\"") != std::string::npos);
    check(error.find("otherboard") != std::string::npos);
    check(registry.size() == drivers);

    check(!Emulate::addGameList(registry, makeList(R"("board": 3,)"), getListFormats())
               .empty());
    check(!Emulate::addGameList(registry, R"({"board": "midway8080bw"})", getListFormats())
               .empty());
    check(!Emulate::addGameList(registry, "\"text\"", getListFormats()).empty());
    check(!Emulate::addGameList(registry, "not json", getListFormats()).empty());
    check(!Emulate::addGameList(registry, unknown, Emulate::getBuiltInGameListFormats())
               .empty());
    check(registry.size() == drivers);
};
} // namespace
} // namespace RegistryTests
