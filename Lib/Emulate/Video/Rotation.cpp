#include "Rotation.h"

#include <cassert>
#include <cstring>

namespace Emulate
{
namespace
{
bool isSideways(Rotation rotation) noexcept
{
    return rotation == Rotation::clockwise90
           || rotation == Rotation::anticlockwise90;
}

struct SourcePoint
{
    int x = 0;
    int y = 0;
};

SourcePoint sourceOf(int x, int y, int width, int height, Rotation rotation) noexcept
{
    switch (rotation)
    {
        case Rotation::clockwise90:
            return {y, height - 1 - x};
        case Rotation::upsideDown:
            return {width - 1 - x, height - 1 - y};
        case Rotation::anticlockwise90:
            return {width - 1 - y, x};
        case Rotation::none:
            break;
    }

    return {x, y};
}
} // namespace

PictureSize getRotatedSize(int width, int height, Rotation rotation) noexcept
{
    if (isSideways(rotation))
        return {height, width};

    return {width, height};
}

PictureSize getDisplaySize(const MachineInfo& info) noexcept
{
    return getRotatedSize(info.width, info.height, info.rotation);
}

void rotatePicture(const Picture& source, Rotation rotation, Picture& destination)
{
    assert(&source != &destination);

    auto width = source.getWidth();
    auto height = source.getHeight();
    auto size = getRotatedSize(width, height, rotation);

    if (destination.getWidth() != size.width
        || destination.getHeight() != size.height)
        destination.setSize(size.width, size.height);

    auto pixels = source.getPixels();
    constexpr auto bytes = Picture::bytesPerPixel;

    for (auto y = 0; y < size.height; ++y)
    {
        auto* row = destination.getRow(y);

        for (auto x = 0; x < size.width; ++x)
        {
            auto from = sourceOf(x, y, width, height, rotation);
            auto offset =
                (static_cast<std::size_t>(from.y) * width + from.x) * bytes;
            std::memcpy(row + x * bytes, pixels.data() + offset, bytes);
        }
    }
}

} // namespace Emulate
