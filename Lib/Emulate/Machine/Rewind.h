#pragma once

#include "StateFile.h"

#include <cstdint>
#include <deque>

namespace Emulate
{
class Machine;

struct RewindSettings
{
    // A snapshot every this many frames: at frame numbers that are multiples
    // of it.
    int framesPerSnapshot = 6;

    // The most the compressed snapshots may hold together. The oldest go first;
    // the newest is kept even if it alone is larger.
    std::int64_t memoryBudget = 16 * 1024 * 1024;
};

// Rewind for a machine: compressed save states taken every few frames into a
// ring bounded by bytes, and stepping back through them one at a time. Like
// save states, it works between frames: call afterFrame() after each
// Machine::runFrame(), and stepBack() between frames. Because the core is
// deterministic, running on from a snapshot with the same inputs repeats the
// original frames exactly.
class Rewind
{
public:
    explicit Rewind(Machine& machineToUse, RewindSettings settingsToUse = {});

    // Takes a snapshot when the machine's frame number is due one. Snapshots
    // at or past the current frame (from before a stepBack() or a loaded
    // state) are dropped first, so the ring always holds one timeline.
    void afterFrame();

    // A snapshot of the machine as it is now, due or not.
    void capture();

    // Moves the machine back to the newest snapshot older than its current
    // frame, and drops the ones after it. False, changing nothing, when there
    // is none.
    bool stepBack();

    void clear();

    int getNumSnapshots() const noexcept
    {
        return static_cast<int>(snapshots.size());
    }
    std::int64_t getMemoryUsed() const noexcept { return memoryUsed; }

    // The frames the snapshots were taken at (the frame number then), oldest
    // and newest; -1 when there are none.
    std::int64_t getOldestFrame() const noexcept;
    std::int64_t getNewestFrame() const noexcept;

    const RewindSettings& getSettings() const noexcept { return settings; }

private:
    struct Snapshot
    {
        std::int64_t frameNumber = 0;
        StateBytes state;
    };

    void dropFrom(std::int64_t frameNumber);
    void dropNewest();
    void trimToBudget();

    Machine& machine;
    RewindSettings settings;
    std::deque<Snapshot> snapshots;
    std::int64_t memoryUsed = 0;
};

} // namespace Emulate
