#include "Rewind.h"
#include "Machine.h"

#include <algorithm>

namespace Emulate
{
Rewind::Rewind(Machine& machineToUse, RewindSettings settingsToUse)
    : machine(machineToUse)
    , settings(settingsToUse)
{
    settings.framesPerSnapshot = std::max(1, settings.framesPerSnapshot);
}

void Rewind::afterFrame()
{
    auto frameNumber = machine.getFrameNumber();
    dropFrom(frameNumber);

    if (frameNumber % settings.framesPerSnapshot == 0)
        capture();
}

void Rewind::capture()
{
    auto frameNumber = machine.getFrameNumber();
    dropFrom(frameNumber);

    auto snapshot = Snapshot {frameNumber, compressState(machine.saveState())};
    memoryUsed += snapshot.state.size();
    snapshots.push_back(std::move(snapshot));

    trimToBudget();
}

bool Rewind::stepBack()
{
    auto current = machine.getFrameNumber();
    auto target = std::find_if(snapshots.rbegin(),
                               snapshots.rend(),
                               [current](const Snapshot& snapshot)
                               { return snapshot.frameNumber < current; });

    if (target == snapshots.rend())
        return false;

    auto& state = target->state;
    auto json = decompressState(eacp::Span<const std::uint8_t> {state});

    if (!json || !machine.loadState(*json))
        return false;

    dropFrom(target->frameNumber + 1);
    return true;
}

void Rewind::clear()
{
    snapshots.clear();
    memoryUsed = 0;
}

std::int64_t Rewind::getOldestFrame() const noexcept
{
    return snapshots.empty() ? -1 : snapshots.front().frameNumber;
}

std::int64_t Rewind::getNewestFrame() const noexcept
{
    return snapshots.empty() ? -1 : snapshots.back().frameNumber;
}

void Rewind::dropFrom(std::int64_t frameNumber)
{
    while (!snapshots.empty() && snapshots.back().frameNumber >= frameNumber)
        dropNewest();
}

void Rewind::dropNewest()
{
    memoryUsed -= snapshots.back().state.size();
    snapshots.pop_back();
}

void Rewind::trimToBudget()
{
    while (snapshots.size() > 1 && memoryUsed > settings.memoryBudget)
    {
        memoryUsed -= snapshots.front().state.size();
        snapshots.pop_front();
    }
}

} // namespace Emulate
