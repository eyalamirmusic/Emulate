// NamcoZ80Maze over many frames on the homebrew program: a scripted run
// gives the same picture and audio hashes every time and on every build
// machine, a save state taken mid-run replays the following frames bit for
// bit, and the board's driver loads its ROM set from separate files.

#include "MazeTestSupport.h"

#include <NanoTest/NanoTest.h>

#include <iostream>

namespace NamcoZ80MazeRunTests
{
using namespace nano;
using namespace MazeTestSupport;
using DriversTestSupport::combineHashes;
using DriversTestSupport::ScratchFolder;
using DriversTestSupport::writeBytes;
using Emulate::Button;

namespace
{
struct FrameHash
{
    bool operator==(const FrameHash&) const = default;

    std::uint64_t picture = 0;
    std::uint64_t audio = 0;
};

using HashRun = eacp::Vector<FrameHash>;

// Coins (voice 2), P1 up (the flipped screen) and the joystick at fixed
// frames.
void applyScript(Emulate::Machine& machine)
{
    auto frame = machine.getFrameNumber();
    auto& inputs = machine.getInputs();

    inputs.clear();
    inputs.set(Button::coin1, frame % 50 >= 20 && frame % 50 < 32);
    inputs.set(Button::p1Up, frame % 90 >= 60 && frame % 90 < 70);
    inputs.set(Button::p1Left, (frame / 7) % 3 == 0);
}

HashRun runScripted(Emulate::Machine& machine, int count)
{
    auto run = HashRun {};

    for (auto i = 0; i < count; ++i)
    {
        applyScript(machine);
        auto& frame = machine.runFrame();
        run.add({frame.picture.hash(), frame.audio.hash()});
    }

    return run;
}

std::uint64_t combine(const HashRun& run)
{
    auto hash = combineHashes({});

    for (auto& frame: run)
        hash = combineHashes({frame.picture, frame.audio}, hash);

    return hash;
}

auto tDeterministic = test("NamcoZ80MazeRun/sameHashesEveryRun") = []
{
    auto region = makeProgramRegion();

    auto first = NamcoZ80Maze {spanOf(region)};
    auto second = NamcoZ80Maze {spanOf(region)};

    auto a = runScripted(first, 240);
    auto b = runScripted(second, 240);

    check(a == b);

    auto distinctPictures = 0;
    auto distinctAudio = 0;

    for (auto i = 1; i < a.size(); ++i)
    {
        distinctPictures += a[i].picture != a[i - 1].picture ? 1 : 0;
        distinctAudio += a[i].audio != a[i - 1].audio ? 1 : 0;
    }

    check(distinctPictures > 200);
    check(distinctAudio > 200);
    check(first.getWatchdogResets() == 0);

    std::cout << eacp::Strings::format(
        "NamcoZ80Maze test program, 240 frames: run {} last picture {} last audio "
        "{}\n",
        eacp::Strings::formatHex(combine(a)),
        eacp::Strings::formatHex(a.back().picture),
        eacp::Strings::formatHex(a.back().audio));

    // The same on macOS (clang), Linux (gcc) and Windows (MSVC). A change to
    // the test program, the synthetic ROMs, the script or the driver's output
    // changes it on purpose.
    check(combine(a) == 0xf583daabc6ebf40aULL);
};

auto tReplay = test("NamcoZ80MazeRun/saveStateReplaysTheFollowingFrames") = []
{
    auto region = makeProgramRegion();

    auto machine = NamcoZ80Maze {spanOf(region)};
    runScripted(machine, 75);

    auto state = machine.saveState();
    auto original = runScripted(machine, 90);

    check(machine.loadState(state));
    check(machine.getFrameNumber() == 75);
    check(runScripted(machine, 90) == original);

    auto restored = NamcoZ80Maze {spanOf(region)};
    check(restored.loadState(state));
    check(runScripted(restored, 90) == original);

    check(!restored.loadState("{}"));
};

auto tReplayHung = test("NamcoZ80MazeRun/saveStateKeepsTheWatchdogAndLatch") = []
{
    auto region = makeProgramRegion();
    auto machine = NamcoZ80Maze {spanOf(region)};
    runScripted(machine, 30);

    // Hung, part way to the watchdog's reset, with the latch set.
    machine.getInputs().set(Button::start1, true);
    machine.runFrame();
    machine.runFrame();
    check(machine.getWatchdogCount() > 0);

    auto state = machine.saveState();
    auto original = runScripted(machine, 40);
    check(machine.getWatchdogResets() == 1);

    auto restored = NamcoZ80Maze {spanOf(region)};
    check(restored.loadState(state));
    check(restored.isInterruptEnabled());
    check(restored.isSoundEnabled());
    check(runScripted(restored, 40) == original);
    check(restored.getWatchdogResets() == 1);
};

Emulate::Bytes slice(const Emulate::Bytes& region, int offset, int size)
{
    auto bytes = Emulate::Bytes {};

    for (auto i = 0; i < size; ++i)
        bytes.add(region[offset + i]);

    return bytes;
}

auto tDriver = test("NamcoZ80MazeRun/driverLoadsTheRomSetFromFiles") = []
{
    auto region = makeProgramRegion();
    auto folder = ScratchFolder {"emulate-namcoz80maze"};
    auto files = Emulate::getNamcoZ80MazeDefaultFiles();

    for (auto index = 0; index < 4; ++index)
        writeBytes(folder.path / files.program[index],
                   slice(region, index * 0x1000, 0x1000));

    writeBytes(folder.path / files.tiles,
               slice(region, NamcoZ80Maze::tileRomOffset, 0x1000));
    writeBytes(folder.path / files.sprites,
               slice(region, NamcoZ80Maze::spriteRomOffset, 0x1000));
    writeBytes(folder.path / files.colourProm,
               slice(region, NamcoZ80Maze::colourPromOffset, 32));
    writeBytes(folder.path / files.lookupProm,
               slice(region, NamcoZ80Maze::lookupPromOffset, 256));
    writeBytes(folder.path / files.soundProm,
               slice(region, NamcoZ80Maze::soundPromOffset, 256));

    auto registry = Emulate::DriverRegistry {};
    Emulate::addNamcoZ80MazeDrivers(registry);

    auto* driver = registry.find("namcoz80maze");
    check(driver != nullptr);
    check(driver->board == "namcoz80maze");
    check(driver->roms.files.size() == 9);
    check(driver->machine.rotation == Emulate::Rotation::clockwise90);

    auto source = Emulate::RomSource {folder.path};
    auto loaded = Emulate::loadMachine(*driver, source);
    check(loaded.isValid());

    auto direct = NamcoZ80Maze {spanOf(region)};
    check(runScripted(*loaded.machine, 60) == runScripted(direct, 60));

    // A game listed as JSON, under its own file names.
    auto json = std::string {R"([{"name": "mazetest", "description": "Test",
        "roms": {"program": ["program0.bin", "program1.bin", "program2.bin",
                             "program3.bin"],
                 "tiles": "tiles.bin", "sprites": "sprites.bin",
                 "colourProm": "colour.prom", "lookupProm": "lookup.prom",
                 "soundProm": "sound.prom"},
        "options": {"dipSwitches": 66}}])"};
    check(Emulate::addNamcoZ80MazeGames(registry, json).empty());

    auto* game = registry.find("mazetest");
    check(game != nullptr);

    auto gameMachine = Emulate::loadMachine(*game, source);
    check(gameMachine.isValid());

    auto& maze = static_cast<NamcoZ80Maze&>(*gameMachine.machine);
    runFrames(maze, MazeTest::bootFrames);
    check(readByte(maze, MazeTest::dips) == 66);

    check(!Emulate::addNamcoZ80MazeGames(registry, json).empty());
    check(!Emulate::addNamcoZ80MazeGames(registry, R"([{"name": "x"}])").empty());
};
} // namespace
} // namespace NamcoZ80MazeRunTests
