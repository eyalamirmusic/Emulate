// Midway8080BW over many frames: a scripted run gives the same picture and
// audio hashes every time and on every build machine, and a save state taken
// mid-run replays the following frames bit for bit, in the same machine or a
// new one.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <iostream>

namespace Midway8080BWRunTests
{
using namespace nano;
using namespace DriversTestSupport;
using Emulate::Button;

namespace
{
struct FrameHash
{
    bool operator==(const FrameHash&) const = default;

    std::uint64_t picture = 0;
    std::uint64_t audio = 0;
    bool audible = false;
};

bool isAudible(const Emulate::AudioBlock& audio)
{
    for (auto sample: audio.samples)
        if (sample != 0)
            return true;

    return false;
}

using HashRun = eacp::Vector<FrameHash>;

// Shots, moves and a coin at fixed frames, so sounds start and stop.
void applyScript(Midway8080BW& machine)
{
    auto frame = machine.getFrameNumber();
    auto& inputs = machine.getInputs();

    inputs.clear();
    inputs.set(Button::p1Button1, (frame / 7) % 3 == 0);
    inputs.set(Button::p1Left, frame % 50 >= 30 && frame % 50 < 38);
    inputs.set(Button::coin1, frame % 64 == 10);
}

HashRun runScripted(Midway8080BW& machine, int count)
{
    auto run = HashRun {};

    for (auto i = 0; i < count; ++i)
    {
        applyScript(machine);
        auto& frame = machine.runFrame();
        run.add({frame.picture.hash(), frame.audio.hash(), isAudible(frame.audio)});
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

auto tDeterministic = test("Midway8080BWRun/sameHashesEveryRun") = []
{
    auto rom = loadTestRom();
    auto samples = makeBoardSamples();

    auto first = Midway8080BW {rom, samples};
    auto second = Midway8080BW {rom, samples};

    auto a = runScripted(first, 240);
    auto b = runScripted(second, 240);

    check(a == b);

    auto distinctPictures = 0;
    auto audibleFrames = 0;

    for (auto i = 1; i < a.size(); ++i)
        distinctPictures += a[i].picture != a[i - 1].picture ? 1 : 0;

    for (auto& frame: a)
        audibleFrames += frame.audible ? 1 : 0;

    check(distinctPictures > 200);
    check(audibleFrames > 0);

    // The same on macOS (clang), Linux (gcc) and Windows (MSVC). A change to
    // the test ROM, the script or the driver's output changes it on purpose.
    check(combine(a) == 0x40d0872cc38ba501ULL);

    std::cout << eacp::Strings::format(
        "Midway8080BW test ROM, 240 frames: run {} last picture {} last audio {}\n",
        eacp::Strings::formatHex(combine(a)),
        eacp::Strings::formatHex(a.back().picture),
        eacp::Strings::formatHex(a.back().audio));
};

auto tReplay = test("Midway8080BWRun/saveStateReplaysTheFollowingFrames") = []
{
    auto rom = loadTestRom();
    auto samples = makeBoardSamples();

    auto machine = Midway8080BW {rom, samples};
    runScripted(machine, 75);

    auto state = machine.saveState();
    auto original = runScripted(machine, 90);

    check(machine.loadState(state));
    check(machine.getFrameNumber() == 75);
    check(runScripted(machine, 90) == original);

    auto restored = Midway8080BW {rom, samples};
    check(restored.loadState(state));
    check(runScripted(restored, 90) == original);
};

auto tRefusesOtherStates = test("Midway8080BWRun/refusesAStateThatIsNotItsOwn") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};

    check(!machine.loadState("{}"));
    check(!machine.loadState("not json"));
};
} // namespace
} // namespace Midway8080BWRunTests
