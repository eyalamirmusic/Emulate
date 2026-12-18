// Save states and rewind on the Midway 8080 board running the homebrew test
// ROM: how large a state is as JSON and compressed, rewinding and running on
// with the same inputs repeating the original frames bit for bit, and a state
// file saved under a registry driver's name loading into a fresh machine.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <chrono>
#include <iostream>

namespace Midway8080BWSaveStateTests
{
using namespace nano;
using namespace DriversTestSupport;
using Emulate::Button;
using Emulate::Rewind;

namespace
{
struct FrameHash
{
    bool operator==(const FrameHash&) const = default;

    std::uint64_t picture = 0;
    std::uint64_t audio = 0;
};

using HashRun = eacp::Vector<FrameHash>;

// Inputs from the frame number alone, so a replay presses the same buttons.
void applyScript(Emulate::Machine& machine)
{
    auto frame = machine.getFrameNumber();
    auto& inputs = machine.getInputs();

    inputs.clear();
    inputs.set(Button::p1Button1, (frame / 5) % 3 == 0);
    inputs.set(Button::p1Right, frame % 40 >= 20 && frame % 40 < 31);
    inputs.set(Button::coin1, frame % 90 == 12);
}

// Runs to `lastFrame`, keeping each frame's hashes at its frame number.
void runTo(Emulate::Machine& machine,
           Rewind* rewind,
           std::int64_t lastFrame,
           HashRun& run)
{
    while (machine.getFrameNumber() < lastFrame)
    {
        applyScript(machine);
        auto& frame = machine.runFrame();
        auto hash = FrameHash {frame.picture.hash(), frame.audio.hash()};

        if (frame.number < run.size())
            run[static_cast<int>(frame.number)] = hash;
        else
            run.add(hash);

        if (rewind != nullptr)
            rewind->afterFrame();
    }
}

auto tSizes = test("Midway8080BWSaveState/stateSizes") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom, makeBoardSamples()};
    auto run = HashRun {};
    runTo(machine, nullptr, 300, run);

    auto json = machine.saveState();
    auto packed = Emulate::compressState(json);

    // 8K of RAM is about 11K of base64; the rest is small.
    check(json.size() > 10'000);
    check(json.size() < 100'000);
    check(packed.size() * 2 < static_cast<int>(json.size()));

    constexpr auto rounds = 200;
    auto start = std::chrono::steady_clock::now();

    for (auto i = 0; i < rounds; ++i)
        Emulate::compressState(machine.saveState());

    auto elapsed = std::chrono::steady_clock::now() - start;
    auto micros =
        std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()
        / rounds;

    std::cout << eacp::Strings::format(
        "Midway8080BW state at frame 300: JSON {} bytes, compressed {} bytes, "
        "save and compress {} us\n",
        json.size(),
        packed.size(),
        micros);
};

auto tRewindReplays = test("Midway8080BWSaveState/rewindThenRunOnMatches") = []
{
    auto rom = loadTestRom();
    auto samples = makeBoardSamples();

    auto machine = Midway8080BW {rom, samples};
    auto rewind = Rewind {machine, {6, 8 * 1024 * 1024}};
    auto original = HashRun {};
    runTo(machine, &rewind, 360, original);

    std::cout << eacp::Strings::format(
        "Midway8080BW rewind: {} snapshots every 6 frames over 360 frames, {} "
        "bytes\n",
        rewind.getNumSnapshots(),
        rewind.getMemoryUsed());

    // Back 120 frames, one snapshot at a time, then on to the end again.
    for (auto i = 0; i < 20; ++i)
        check(rewind.stepBack());

    check(machine.getFrameNumber() == 240);

    auto replay = original;
    runTo(machine, &rewind, 360, replay);
    check(replay == original);

    // Deep into the boot, then on again.
    while (machine.getFrameNumber() > 30)
        check(rewind.stepBack());

    check(machine.getFrameNumber() == 30);
    runTo(machine, &rewind, 360, replay);
    check(replay == original);

    // A machine that never rewound agrees.
    auto straight = Midway8080BW {rom, samples};
    auto straightRun = HashRun {};
    runTo(straight, nullptr, 360, straightRun);
    check(straightRun == original);
};

auto tStateFile = test("Midway8080BWSaveState/stateFileUnderADriverName") = []
{
    auto rom = loadTestRom();
    auto registry = Emulate::makeBuiltInRegistry();
    auto* driver = registry.find("midway8080bw");
    check(driver != nullptr);

    auto image = Emulate::RomImage {rom, {}};
    auto machine = driver->create(image, {});
    auto run = HashRun {};
    runTo(*machine, nullptr, 100, run);

    auto folder = ScratchFolder {"emulate-statefile"};
    auto path = folder.path / "board.state";
    check(Emulate::saveStateFile(*machine, driver->name, path).empty());

    auto expected = run;
    runTo(*machine, nullptr, 160, expected);

    auto restored = driver->create(image, {});
    check(Emulate::loadStateFile(*restored, driver->name, path).empty());
    check(restored->getFrameNumber() == 100);

    auto replay = run;
    runTo(*restored, nullptr, 160, replay);
    check(replay == expected);

    // Under another driver's name, the file is refused and nothing changes.
    auto other = driver->create(image, {});
    check(!Emulate::loadStateFile(*other, "someothergame", path).empty());
    check(other->getFrameNumber() == 0);
};
} // namespace
} // namespace Midway8080BWSaveStateTests
