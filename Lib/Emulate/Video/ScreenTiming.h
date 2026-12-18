#pragma once

#include "../Core/Time.h"

#include <cstdint>

namespace Emulate
{
// Where a raster beam is at a machine time: frames at `frameRate`, each split
// into `totalLines` equal lines, the first `visibleLines` of them drawn.
// Every answer comes from absolute frame and line counts through a Clock, so
// line and frame times never drift against each other.
struct ScreenTiming
{
    Time getFrameStart(std::int64_t frame) const noexcept;
    Time getLineStart(std::int64_t frame, int line) const noexcept;

    // The start of the first visible line after the last one: vblank.
    Time getVblankStart(std::int64_t frame) const noexcept;

    std::int64_t getFrameAt(Time time) const noexcept;
    int getLineAt(Time time) const noexcept;
    bool isInVblank(Time time) const noexcept;

    Clock getLineClock() const noexcept;

    MIRO_REFLECT(frameRate, totalLines, visibleLines)

    Clock frameRate = Clock::fromHz(60);
    int totalLines = 262;
    int visibleLines = 224;
};

} // namespace Emulate
