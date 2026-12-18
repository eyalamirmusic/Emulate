#pragma once

#include "Palette.h"

#include <cstdint>

namespace Emulate::Detail
{
inline int wrapAround(int value, int size) noexcept
{
    auto wrapped = value % size;
    return wrapped < 0 ? wrapped + size : wrapped;
}

// ifTrue or ifFalse by masking, not branching: compilers keep a ternary on
// unpredictable data as a branch, which stalls on scattered transparent pixels.
template <typename T>
inline T choose(bool condition, T ifTrue, T ifFalse) noexcept
{
    auto mask = static_cast<T>(-static_cast<int>(condition));
    return static_cast<T>((ifTrue & mask) | (ifFalse & static_cast<T>(~mask)));
}

// Walks `count` decoded pixels from `source`, `step` apart, and calls
// write(i, pen, isDrawn) for them, i counting from 0. isDrawn is false where
// the mapping makes the pixel transparent; `opaque` draws every pixel. The
// writer stores with choose() rather than branching on it. Pixels are below
// `numPixelValues`. Shared by the tilemap and sprite drawers.
template <typename Write>
inline void forEachPixel(const std::uint8_t* source,
                         int step,
                         int count,
                         int colourPenBase,
                         int numPixelValues,
                         const PenMapping& mapping,
                         bool opaque,
                         Write&& write)
{
    auto transparentPixel = opaque ? -1 : mapping.transparentPixel;

    if (mapping.lookup == nullptr)
    {
        auto base = mapping.penBase + colourPenBase;

        for (auto i = 0; i < count; ++i, source += step)
        {
            auto pixel = static_cast<int>(*source);
            write(i, static_cast<Pen>(base + pixel), pixel != transparentPixel);
        }

        return;
    }

    auto size = mapping.lookup->getSize();

    if (colourPenBase < 0 || colourPenBase >= size)
        return;

    auto* entries = mapping.lookup->getEntries() + colourPenBase;
    auto* transparent = mapping.lookup->getTransparency() + colourPenBase;

    if (colourPenBase + numPixelValues > size)
    {
        // A colour running past the lookup's end: only pens inside it draw.
        for (auto i = 0; i < count; ++i, source += step)
        {
            auto pixel = static_cast<int>(*source);

            if (colourPenBase + pixel < size)
                write(i,
                      entries[pixel],
                      opaque
                          || (pixel != transparentPixel && transparent[pixel] == 0));
        }

        return;
    }

    if (opaque)
    {
        for (auto i = 0; i < count; ++i, source += step)
            write(i, entries[*source], true);

        return;
    }

    for (auto i = 0; i < count; ++i, source += step)
    {
        auto pixel = static_cast<int>(*source);
        auto isDrawn = (pixel != transparentPixel) & (transparent[pixel] == 0);
        write(i, entries[pixel], isDrawn);
    }
}

} // namespace Emulate::Detail
