#pragma once

#include <eacp/Core/Utils/Containers.h>

#include <algorithm>
#include <cassert>
#include <cstdint>

namespace Emulate
{
// An index into a Palette: what tilemaps and sprites write into a screen
// bitmap before the final colour lookup.
using Pen = std::uint16_t;

// A pixel rectangle, right and bottom exclusive.
struct Rect
{
    static constexpr Rect ofSize(int width, int height) noexcept
    {
        return {0, 0, width, height};
    }

    // Lines firstLine up to endLine, `width` pixels wide: the cliprect for
    // drawing a layer a few scanlines at a time, for raster effects.
    static constexpr Rect ofLines(int width, int firstLine, int endLine) noexcept
    {
        return {0, firstLine, width, endLine};
    }

    constexpr int getWidth() const noexcept { return right - left; }
    constexpr int getHeight() const noexcept { return bottom - top; }
    constexpr bool isEmpty() const noexcept
    {
        return right <= left || bottom <= top;
    }

    constexpr bool contains(int x, int y) const noexcept
    {
        return x >= left && x < right && y >= top && y < bottom;
    }

    constexpr Rect getIntersection(const Rect& other) const noexcept
    {
        return {std::max(left, other.left),
                std::max(top, other.top),
                std::min(right, other.right),
                std::min(bottom, other.bottom)};
    }

    constexpr bool operator==(const Rect&) const noexcept = default;

    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
};

// A plain 2D array of values, rows top to bottom with no padding. A screen
// bitmap of pens (IndexedBitmap) is what drivers compose layers and sprites
// into; a PriorityBitmap beside it records which layer drew each pixel so
// sprites can be masked by it.
template <typename T>
class Bitmap
{
public:
    Bitmap() = default;
    Bitmap(int widthToUse, int heightToUse) { setSize(widthToUse, heightToUse); }

    void setSize(int newWidth, int newHeight)
    {
        assert(newWidth >= 0 && newHeight >= 0);

        width = newWidth;
        height = newHeight;
        values.resize(width * height, T {});
    }

    int getWidth() const noexcept { return width; }
    int getHeight() const noexcept { return height; }
    Rect getBounds() const noexcept { return Rect::ofSize(width, height); }

    T* getRow(int y) noexcept { return values.data() + y * width; }
    const T* getRow(int y) const noexcept { return values.data() + y * width; }

    T get(int x, int y) const noexcept
    {
        assert(getBounds().contains(x, y));
        return getRow(y)[x];
    }

    void set(int x, int y, T value) noexcept
    {
        assert(getBounds().contains(x, y));
        getRow(y)[x] = value;
    }

    void fill(T value) noexcept { std::fill(values.begin(), values.end(), value); }

    void fill(T value, Rect area) noexcept
    {
        area = area.getIntersection(getBounds());

        for (auto y = area.top; y < area.bottom; ++y)
            std::fill(getRow(y) + area.left, getRow(y) + area.right, value);
    }

    eacp::Span<T> getValues() noexcept { return values; }
    eacp::Span<const T> getValues() const noexcept { return values; }

private:
    eacp::Vector<T> values;
    int width = 0;
    int height = 0;
};

using IndexedBitmap = Bitmap<Pen>;
using PriorityBitmap = Bitmap<std::uint8_t>;

} // namespace Emulate
