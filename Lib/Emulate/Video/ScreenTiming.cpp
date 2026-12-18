#include "ScreenTiming.h"

namespace Emulate
{
Clock ScreenTiming::getLineClock() const noexcept
{
    return Clock::fromHz(frameRate.hz * static_cast<std::uint64_t>(totalLines),
                         frameRate.divider);
}

Time ScreenTiming::getFrameStart(std::int64_t frame) const noexcept
{
    return getLineClock().timeOf(frame * totalLines);
}

Time ScreenTiming::getLineStart(std::int64_t frame, int line) const noexcept
{
    return getLineClock().timeOf(frame * totalLines + line);
}

Time ScreenTiming::getVblankStart(std::int64_t frame) const noexcept
{
    return getLineStart(frame, visibleLines);
}

std::int64_t ScreenTiming::getFrameAt(Time time) const noexcept
{
    auto lines = getLineClock().cyclesStartedBy(time) - 1;
    return lines < 0 ? 0 : lines / totalLines;
}

int ScreenTiming::getLineAt(Time time) const noexcept
{
    auto lines = getLineClock().cyclesStartedBy(time) - 1;
    return lines < 0 ? 0 : static_cast<int>(lines % totalLines);
}

bool ScreenTiming::isInVblank(Time time) const noexcept
{
    return getLineAt(time) >= visibleLines;
}

} // namespace Emulate
