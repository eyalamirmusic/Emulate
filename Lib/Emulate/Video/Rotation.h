#pragma once

#include "Picture.h"
#include "../Machine/MachineInfo.h"

namespace Emulate
{
struct PictureSize
{
    bool operator==(const PictureSize&) const noexcept = default;

    int width = 0;
    int height = 0;
};

// The size a width x height picture shows at on a monitor mounted this way:
// sideways mounts swap the sides.
PictureSize getRotatedSize(int width, int height, Rotation rotation) noexcept;

// The size a machine's picture shows at, from its info.
PictureSize getDisplaySize(const MachineInfo& info) noexcept;

// The picture as the player sees it: `source` (unrotated, as the machine
// produced it) turned the way MachineInfo::rotation says the monitor is
// mounted. clockwise90 puts the source's top-left corner at the top right,
// anticlockwise90 at the bottom left. `destination` is resized to fit and
// must not be `source`.
void rotatePicture(const Picture& source, Rotation rotation, Picture& destination);

} // namespace Emulate
