#include "Picture.h"

#include <eacp/Core/Utils/Hash.h>

#include <cassert>

namespace Emulate
{
Picture::Picture(int widthToUse, int heightToUse)
{
    setSize(widthToUse, heightToUse);
}

void Picture::setSize(int newWidth, int newHeight)
{
    assert(newWidth >= 0 && newHeight >= 0);

    width = newWidth;
    height = newHeight;
    pixels.resize(width * height * bytesPerPixel, std::uint8_t {0});
}

void Picture::setPixel(int x, int y, Rgba colour) noexcept
{
    assert(x >= 0 && x < width && y >= 0 && y < height);

    auto* pixel = getRow(y) + x * bytesPerPixel;
    pixel[0] = colour.r;
    pixel[1] = colour.g;
    pixel[2] = colour.b;
    pixel[3] = colour.a;
}

Rgba Picture::getPixel(int x, int y) const noexcept
{
    assert(x >= 0 && x < width && y >= 0 && y < height);

    auto* pixel = pixels.data() + y * getRowBytes() + x * bytesPerPixel;
    return {pixel[0], pixel[1], pixel[2], pixel[3]};
}

void Picture::fill(Rgba colour) noexcept
{
    for (auto y = 0; y < height; ++y)
        for (auto x = 0; x < width; ++x)
            setPixel(x, y, colour);
}

std::uint64_t Picture::hash() const noexcept
{
    return eacp::Hashing::fnv1a64(
        {reinterpret_cast<const char*>(pixels.data()), pixels.getSize()});
}

} // namespace Emulate
