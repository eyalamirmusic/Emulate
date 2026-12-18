// The test-pattern machine through the core's Machine API, and the machine list
// the apps pick it from: its frames are the same from run to run, a state saved
// mid-run replays the frames that follow, and the list finds machines by name.

#include <MachineList.h>
#include <TestPatternMachine.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/Files.h>

#include <algorithm>
#include <cstdint>

namespace TestMachineTests
{
using namespace nano;
using Emulate::TestPatternMachine;

struct FrameHashes
{
    bool operator==(const FrameHashes&) const = default;

    std::uint64_t picture = 0;
    std::uint64_t audio = 0;
};

eacp::Vector<FrameHashes> runFrames(Emulate::Machine& machine, int count)
{
    auto hashes = eacp::Vector<FrameHashes> {};

    for (auto i = 0; i < count; ++i)
    {
        auto& frame = machine.runFrame();
        hashes.add({frame.picture.hash(), frame.audio.hash()});
    }

    return hashes;
}

auto tShape = test("TestMachine/framesHaveTheMachineShape") = []
{
    auto machine = TestPatternMachine {};
    auto& info = machine.getInfo();
    auto& frame = machine.runFrame();

    check(info.name == TestPatternMachine::name);
    check(frame.picture.getWidth() == info.width);
    check(frame.picture.getHeight() == info.height);
    check(frame.audio.numChannels == 1);
    check(frame.audio.getNumFrames() == info.sampleRate / 60);
};

auto tMoves = test("TestMachine/picturesChangeEveryFrame") = []
{
    auto machine = TestPatternMachine {};
    auto hashes = runFrames(machine, 3);

    check(hashes[0].picture != hashes[1].picture);
    check(hashes[1].picture != hashes[2].picture);
};

auto tToneIsAudible = test("TestMachine/toneIsQuietButAudible") = []
{
    auto machine = TestPatternMachine {};
    auto& frame = machine.runFrame();
    auto loudest = 0;

    for (auto sample: frame.audio.samples)
        loudest = std::max(loudest, sample < 0 ? -sample : int {sample});

    check(loudest > Emulate::TestTone::peak / 2);
    check(loudest <= Emulate::TestTone::peak);
};

auto tDeterministic = test("TestMachine/twoRunsMatch") = []
{
    auto first = TestPatternMachine {};
    auto second = TestPatternMachine {};

    check(runFrames(first, 120) == runFrames(second, 120));
};

// Pinned from the headless runner, the same on every build machine: a change
// here changes what the smoke tests compare.
auto tGolden = test("TestMachine/hashesArePinned") = []
{
    auto machine = TestPatternMachine {};
    auto hashes = runFrames(machine, 60);

    check(hashes[0].picture == 0x78f72492fe45a4a5);
    check(hashes[0].audio == 0xf8fccca513337a2b);
    check(hashes[59].picture == 0xacc161c6d4347e25);
    check(hashes[59].audio == 0x6e1c552e9c704dda);
};

auto tSaveLoad = test("TestMachine/loadedStateReplays") = []
{
    auto original = TestPatternMachine {};
    runFrames(original, 37);

    auto state = original.saveState();
    auto expected = runFrames(original, 50);

    auto restored = TestPatternMachine {};
    check(restored.loadState(state));
    check(restored.getFrameNumber() == 37);
    check(runFrames(restored, 50) == expected);
};

auto tList = test("MachineList/testPatternIsTheDefault") = []
{
    auto& drivers = Emulate::getDriverRegistry().getDrivers();
    check(drivers.size() > 1);
    check(drivers[0].name == TestPatternMachine::name);
    check(!drivers[0].needsRoms());
    check(Emulate::getDefaultMachineName() == TestPatternMachine::name);

    auto created = Emulate::createMachine({});
    check(created.isValid());
    check(created.machine->getInfo().name == TestPatternMachine::name);

    auto missing = Emulate::createMachine("no-such-machine");
    check(!missing.isValid());
    check(!missing.error.empty());
};

auto tNeedsRoms = test("MachineList/romMachinesRefuseNoRoms") = []
{
    for (auto& driver: Emulate::getDriverRegistry().getDrivers())
    {
        if (!driver.needsRoms())
            continue;

        auto created = Emulate::createMachine(driver.name);
        check(!created.isValid());
        check(!created.error.empty());

        auto badPath = Emulate::MachineSettings {"no/such/folder.zip", {}};
        check(!Emulate::createMachine(driver.name, badPath).isValid());
    }
};

auto tRomFiles = test("MachineList/romFilesNeedOneOrFour") = []
{
    auto settings = Emulate::MachineSettings {".", {"a.h", "a.g"}};
    auto created = Emulate::createMachine("midway8080bw", settings);
    check(!created.isValid());
    check(!created.error.empty());
};

// A folder under the temp directory, removed with everything in it.
struct ScratchFolder
{
    explicit ScratchFolder(std::string_view name)
        : path(eacp::Files::nonexistentChild(
              eacp::FilePath::tempDirectory(), name, ""))
    {
        eacp::Files::createDirectories(path);
    }

    ~ScratchFolder() { eacp::Files::removeAll(path); }

    ScratchFolder(const ScratchFolder&) = delete;
    ScratchFolder& operator=(const ScratchFolder&) = delete;

    eacp::FilePath path;
};

void writeChip(const eacp::FilePath& path)
{
    eacp::Files::writeFile(path, std::string(2048, '\0'));
}

auto tUnknown = test("MachineList/unknownSetNamesNoDriver") = []
{
    auto scratch = ScratchFolder {"EmulateUnknownSet"};
    auto set = scratch.path / "wrestling";
    eacp::Files::createDirectories(set);
    writeChip(set / "unknown.bin");

    auto error = std::string {};
    auto settings = Emulate::MachineSettings {set.str(), {}};
    check(Emulate::resolveDriver({}, settings, error) == nullptr);
    check(error == "No supported driver recognises the ROM set wrestling");
    check(Emulate::createMachine({}, settings).error == error);
};

auto tSetNamed = test("MachineList/setNamedChipsFallBackToTheGenericBoard") = []
{
    auto scratch = ScratchFolder {"EmulateSetNamed"};
    auto set = scratch.path / "mygame";
    eacp::Files::createDirectories(set);
    writeChip(set / "mygame.h");

    auto error = std::string {};
    auto settings = Emulate::MachineSettings {set.str(), {}};
    auto* driver = Emulate::resolveDriver({}, settings, error);
    check(driver != nullptr);
    check(error.empty());

    if (driver != nullptr)
        check(driver->name == "midway8080bw");
};

auto tMissing = test("MachineList/missingSetCannotBeOpened") = []
{
    auto error = std::string {};
    auto settings = Emulate::MachineSettings {"no/such/folder.zip", {}};
    check(Emulate::resolveDriver({}, settings, error) == nullptr);
    check(error == "Can't open ROMs at no/such/folder.zip");
};
} // namespace TestMachineTests
