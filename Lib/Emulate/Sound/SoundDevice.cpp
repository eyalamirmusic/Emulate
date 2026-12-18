#include "SoundDevice.h"

#include "../Core/Scheduler.h"

#include <algorithm>
#include <cassert>

namespace Emulate
{
SoundDevice::SoundDevice(std::string_view name,
                         Scheduler& schedulerToUse,
                         int sampleRateToUse)
    : Device(name)
    , scheduler(schedulerToUse)
    , rate(Clock::fromHz(static_cast<std::uint64_t>(sampleRateToUse)))
{
    assert(sampleRateToUse > 0);
}

void SoundDevice::update()
{
    updateTo(scheduler.getCurrentTime());
}

void SoundDevice::updateTo(Time time)
{
    auto target = rate.cyclesAt(time);
    auto count = static_cast<int>(target - rendered);

    if (count <= 0)
        return;

    auto start = pending.size();
    pending.resize(start + count, std::int16_t {0});
    render({pending.data() + start, count});
    rendered = target;
}

void SoundDevice::discardPending(int count)
{
    count = std::min(count, pending.size());
    pending.erase(pending.begin(), pending.begin() + count);
}

void SoundDevice::reflect(Miro::Reflector& ref)
{
    MIRO_FIELDS(ref, rendered, pending)
}

} // namespace Emulate
