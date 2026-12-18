#pragma once

#include "Bitmap.h"
#include "GfxDecoder.h"
#include "Palette.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>

namespace Emulate
{
// One sprite as a driver reads it out of sprite RAM: the top-left corner of
// its element on screen, which element and colour, its mirroring, and its
// priority against the layers (see SpriteDrawer).
struct Sprite
{
    int x = 0;
    int y = 0;
    int code = 0;
    int colour = 0;
    bool flipX = false;
    bool flipY = false;
    std::uint8_t priority = 0;
};

// Which of two overlapping sprites shows: the earlier one in the list (most
// boards, which draw the list back to front) or the later one.
enum class SpriteOrder
{
    firstOnTop,
    lastOnTop
};

// Draws a list of sprites of one gfx set into a screen bitmap.
//
// - Transparency follows the pen mapping, as for tilemaps.
// - With a wrap size, positions wrap around it the way the hardware's
//   counters do (a sprite at x 250 of a 256-wide wrap shows its right part
//   at the left edge); 0 means no wrap.
// - A line limit keeps only the first N sprites, in list order, that cover a
//   line, as hardware that fetches a fixed number of sprites per line does.
//   Rows of later sprites on a full line are not drawn.
// - With a priority bitmap, a sprite pixel is drawn only where the sprite's
//   priority is at least the value the layers left there.
// - The flipped screen mirrors positions and flips across the bitmap.
class SpriteDrawer
{
public:
    // `gfx` must outlive the drawer.
    explicit SpriteDrawer(const GfxSet& gfx);

    void setPenMapping(const PenMapping& newMapping) noexcept
    {
        mapping = newMapping;
    }
    void setOrder(SpriteOrder newOrder) noexcept { order = newOrder; }
    void setWrap(int width, int height) noexcept
    {
        wrapWidth = width;
        wrapHeight = height;
    }
    void setLineLimit(int spritesPerLine) noexcept { lineLimit = spritesPerLine; }
    void setFlip(bool shouldFlipX, bool shouldFlipY) noexcept
    {
        flipX = shouldFlipX;
        flipY = shouldFlipY;
    }

    void draw(IndexedBitmap& bitmap,
              eacp::Span<const Sprite> sprites,
              Rect clip,
              const PriorityBitmap* priorityBitmap = nullptr);

    void draw(IndexedBitmap& bitmap, eacp::Span<const Sprite> sprites);

private:
    struct Placed
    {
        int x = 0;
        int y = 0;
        bool flipX = false;
        bool flipY = false;
    };

    Placed place(const Sprite& sprite, const IndexedBitmap& bitmap) const noexcept;
    void applyLineLimit(eacp::Span<const Sprite> sprites,
                        const IndexedBitmap& bitmap);
    bool isRowAllowed(int sprite, int row) const noexcept;

    void drawAt(IndexedBitmap& bitmap,
                const Sprite& sprite,
                int spriteIndex,
                const Placed& placed,
                int x,
                int y,
                Rect clip,
                const PriorityBitmap* priorityBitmap) const;

    const GfxSet& gfx;
    PenMapping mapping;
    SpriteOrder order = SpriteOrder::firstOnTop;
    int wrapWidth = 0;
    int wrapHeight = 0;
    int lineLimit = 0;
    bool flipX = false;
    bool flipY = false;

    eacp::Vector<int> lineCounts;
    eacp::Vector<std::uint8_t> allowedRows;
};

} // namespace Emulate
