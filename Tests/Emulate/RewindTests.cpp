// Rewind and save state files: snapshots taken on schedule into a ring that
// stays within its byte budget, stepping back one snapshot at a time, running
// on from a rewound frame repeating the original frames exactly, and state
// files that round-trip and refuse other formats, drivers and machines.

#include "CounterMachine.h"

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/Files.h>

namespace RewindTests
{
using namespace nano;
using namespace EmulateTestSupport;
using Emulate::Rewind;
using Emulate::RewindSettings;
using Emulate::StateBytes;
namespace StateFile = Emulate::StateFile;

namespace
{
using Hashes = eacp::Vector<std::uint64_t>;

// Runs to `lastFrame`, the picture hash of each frame by frame number.
void runTo(Emulate::Machine& machine,
           Rewind* rewind,
           std::int64_t lastFrame,
           Hashes& hashes)
{
    while (machine.getFrameNumber() < lastFrame)
    {
        auto& frame = machine.runFrame();
        auto hash = frame.picture.hash() ^ frame.audio.hash() * 31;

        if (frame.number < hashes.size())
            hashes[static_cast<int>(frame.number)] = hash;
        else
            hashes.add(hash);

        if (rewind != nullptr)
            rewind->afterFrame();
    }
}

eacp::FilePath scratchFile(std::string_view name)
{
    return eacp::Files::nonexistentChild(
        eacp::FilePath::tempDirectory(), name, ".state");
}

StateBytes toBytes(const std::string& text)
{
    auto bytes = StateBytes {};

    for (auto character: text)
        bytes.add(static_cast<std::uint8_t>(character));

    return bytes;
}

auto tSchedule = test("Rewind/snapshotsOnSchedule") = []
{
    auto machine = CounterMachine {};
    auto rewind = Rewind {machine, {5, 1 << 20}};
    auto hashes = Hashes {};

    runTo(machine, &rewind, 23, hashes);

    check(rewind.getNumSnapshots() == 4);
    check(rewind.getOldestFrame() == 5);
    check(rewind.getNewestFrame() == 20);
    check(rewind.getMemoryUsed() > 0);
};

auto tStepBack = test("Rewind/stepsBackOneSnapshotAtATime") = []
{
    auto machine = CounterMachine {};
    auto rewind = Rewind {machine, {5, 1 << 20}};
    auto hashes = Hashes {};

    runTo(machine, &rewind, 20, hashes);
    check(machine.getFrameNumber() == 20);

    check(rewind.stepBack());
    check(machine.getFrameNumber() == 15);
    check(rewind.getNewestFrame() == 15);

    check(rewind.stepBack());
    check(machine.getFrameNumber() == 10);

    check(rewind.stepBack());
    check(machine.getFrameNumber() == 5);

    check(!rewind.stepBack());
    check(machine.getFrameNumber() == 5);
    check(rewind.getNumSnapshots() == 1);
};

auto tReplay = test("Rewind/runningOnRepeatsTheOriginalFrames") = []
{
    auto machine = CounterMachine {};
    auto rewind = Rewind {machine, {4, 1 << 20}};
    auto original = Hashes {};

    runTo(machine, &rewind, 200, original);

    for (auto i = 0; i < 10; ++i)
        check(rewind.stepBack());

    check(machine.getFrameNumber() == 160);

    auto replay = original;
    runTo(machine, &rewind, 200, replay);
    check(replay == original);

    // And from a rewind into the replayed stretch.
    for (auto i = 0; i < 25; ++i)
        check(rewind.stepBack());

    check(machine.getFrameNumber() == 100);
    runTo(machine, &rewind, 200, replay);
    check(replay == original);

    // A machine that never rewound agrees too.
    auto fresh = CounterMachine {};
    auto straight = Hashes {};
    runTo(fresh, nullptr, 200, straight);
    check(straight == original);
};

auto tBudget = test("Rewind/staysWithinItsBudget") = []
{
    // By frame 100 the RAM is stirred through, so snapshots stay near one size.
    auto machine = CounterMachine {"counter", 4096};
    auto hashes = Hashes {};
    runTo(machine, nullptr, 100, hashes);

    auto probe = Rewind {machine};
    probe.capture();
    auto snapshotSize = probe.getMemoryUsed();
    check(snapshotSize > 0);

    auto budget = snapshotSize * 8;
    auto rewind = Rewind {machine, {1, budget}};
    runTo(machine, &rewind, 200, hashes);

    check(rewind.getMemoryUsed() <= budget);
    check(rewind.getNumSnapshots() >= 4);
    check(rewind.getNumSnapshots() < 50);
    check(rewind.getNewestFrame() == 200);

    // A budget smaller than one snapshot still keeps the newest.
    auto tiny = Rewind {machine, {1, 1}};
    runTo(machine, &tiny, 203, hashes);
    check(tiny.getNumSnapshots() == 1);
    check(tiny.getNewestFrame() == 203);
};

auto tCompression = test("SaveState/compressesAndInflatesBack") = []
{
    auto machine = CounterMachine {"counter", 8192};
    auto hashes = Hashes {};
    runTo(machine, nullptr, 30, hashes);

    auto json = machine.saveState();
    auto packed = Emulate::compressState(json);
    check(packed.size() < static_cast<int>(json.size()));

    auto unpacked =
        Emulate::decompressState(eacp::Span<const std::uint8_t> {packed});
    check(unpacked.has_value());
    check(*unpacked == json);

    auto garbage = toBytes("not zlib");
    check(!Emulate::decompressState(eacp::Span<const std::uint8_t> {garbage}));
};

auto tFileRoundTrip = test("StateFile/roundTripsThroughAFile") = []
{
    auto machine = CounterMachine {};
    auto hashes = Hashes {};
    runTo(machine, nullptr, 40, hashes);

    auto path = scratchFile("emulate-state");
    check(Emulate::saveStateFile(machine, "counterdriver", path).empty());

    auto expected = hashes;
    runTo(machine, nullptr, 60, expected);

    auto other = CounterMachine {};
    check(Emulate::loadStateFile(other, "counterdriver", path).empty());
    check(other.getFrameNumber() == 40);

    auto replay = hashes;
    runTo(other, nullptr, 60, replay);
    check(replay == expected);

    eacp::Files::removeFile(path);
};

auto tFileHeader = test("StateFile/headerReadsBack") = []
{
    auto header = Emulate::StateFileHeader {"somegame", "someboard", 7};
    auto bytes = StateFile::encode(header, "{\"x\":1}");

    check(bytes.size() > 16);
    check(bytes[0] == 'E' && bytes[7] == 'E');

    auto contents = StateFile::decode(eacp::Span<const std::uint8_t> {bytes});
    check(contents.isValid());
    check(contents.header.driver == "somegame");
    check(contents.header.machine == "someboard");
    check(contents.header.stateVersion == 7);
    check(contents.state == "{\"x\":1}");
};

auto tFileRejects = test("StateFile/refusesMismatches") = []
{
    auto machine = CounterMachine {};
    auto hashes = Hashes {};
    runTo(machine, nullptr, 10, hashes);

    auto path = scratchFile("emulate-state");
    check(Emulate::saveStateFile(machine, "counterdriver", path).empty());

    // Another driver name.
    check(!Emulate::loadStateFile(machine, "otherdriver", path).empty());

    // Another machine, under the same driver name.
    auto stranger = CounterMachine {"stranger"};
    check(!Emulate::loadStateFile(stranger, "counterdriver", path).empty());
    check(stranger.getFrameNumber() == 0);

    // No file.
    eacp::Files::removeFile(path);
    check(!Emulate::loadStateFile(machine, "counterdriver", path).empty());

    auto good =
        StateFile::encode({"counterdriver", "counter", 1}, machine.saveState());

    // Bad magic.
    auto badMagic = good;
    badMagic[0] = 'X';
    check(!StateFile::decode(eacp::Span<const std::uint8_t> {badMagic}).isValid());

    // Another format version.
    auto badVersion = good;
    badVersion[8] = static_cast<std::uint8_t>(StateFile::formatVersion + 1);
    check(!StateFile::decode(eacp::Span<const std::uint8_t> {badVersion}).isValid());

    // Cut short, in the header and in the state.
    auto cutHeader = StateBytes {};

    for (auto i = 0; i < 20; ++i)
        cutHeader.add(good[i]);

    check(!StateFile::decode(eacp::Span<const std::uint8_t> {cutHeader}).isValid());

    auto cutState = good;
    cutState.resize(good.size() - 10);
    check(!StateFile::decode(eacp::Span<const std::uint8_t> {cutState}).isValid());

    // Another state version in the header.
    auto oldVersion =
        StateFile::encode({"counterdriver", "counter", 99}, machine.saveState());
    eacp::Files::writeFile(path, eacp::Span<const std::uint8_t> {oldVersion});
    check(!Emulate::loadStateFile(machine, "counterdriver", path).empty());
    eacp::Files::removeFile(path);
};
} // namespace
} // namespace RewindTests
