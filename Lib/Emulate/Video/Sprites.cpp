#include "Sprites.h"
#include "PenSpan.h"

#include <algorithm>
#include <cassert>

namespace Emulate
{
SpriteDrawer::SpriteDrawer(const GfxSet& gfxToUse)
    : gfx(gfxToUse)
{
}

void SpriteDrawer::draw(IndexedBitmap& bitmap, eacp::Span<const Sprite> sprites)
{
    draw(bitmap, sprites, bitmap.getBounds());
}

void SpriteDrawer::draw(IndexedBitmap& bitmap,
                        eacp::Span<const Sprite> sprites,
                        Rect clip,
                        const PriorityBitmap* priorityBitmap)
{
    assert(priorityBitmap == nullptr
           || (priorityBitmap->getWidth() == bitmap.getWidth()
               && priorityBitmap->getHeight() == bitmap.getHeight()));

    clip = clip.getIntersection(bitmap.getBounds());

    if (clip.isEmpty() || gfx.getCount() == 0)
        return;

    if (lineLimit > 0)
        applyLineLimit(sprites, bitmap);

    auto numSprites = static_cast<int>(sprites.size());

    for (auto n = 0; n < numSprites; ++n)
    {
        auto index = order == SpriteOrder::firstOnTop ? numSprites - 1 - n : n;
        auto& sprite = sprites[static_cast<std::size_t>(index)];
        auto placed = place(sprite, bitmap);

        auto xCopies = wrapWidth > 0 ? 2 : 1;
        auto yCopies = wrapHeight > 0 ? 2 : 1;

        for (auto copyY = 0; copyY < yCopies; ++copyY)
            for (auto copyX = 0; copyX < xCopies; ++copyX)
                drawAt(bitmap,
                       sprite,
                       index,
                       placed,
                       placed.x - copyX * wrapWidth,
                       placed.y - copyY * wrapHeight,
                       clip,
                       priorityBitmap);
    }
}

SpriteDrawer::Placed SpriteDrawer::place(const Sprite& sprite,
                                         const IndexedBitmap& bitmap) const noexcept
{
    auto placed = Placed {sprite.x, sprite.y, sprite.flipX, sprite.flipY};

    if (flipX)
    {
        placed.x = bitmap.getWidth() - placed.x - gfx.getWidth();
        placed.flipX = !placed.flipX;
    }

    if (flipY)
    {
        placed.y = bitmap.getHeight() - placed.y - gfx.getHeight();
        placed.flipY = !placed.flipY;
    }

    if (wrapWidth > 0)
        placed.x = Detail::wrapAround(placed.x, wrapWidth);

    if (wrapHeight > 0)
        placed.y = Detail::wrapAround(placed.y, wrapHeight);

    return placed;
}

void SpriteDrawer::applyLineLimit(eacp::Span<const Sprite> sprites,
                                  const IndexedBitmap& bitmap)
{
    auto height = gfx.getHeight();
    auto numLines = bitmap.getHeight();

    lineCounts.clear();
    lineCounts.resize(numLines, 0);
    allowedRows.clear();
    allowedRows.resize(static_cast<int>(sprites.size()) * height, std::uint8_t {0});

    for (auto index = 0; index < static_cast<int>(sprites.size()); ++index)
    {
        auto placed = place(sprites[static_cast<std::size_t>(index)], bitmap);

        for (auto row = 0; row < height; ++row)
        {
            auto line = placed.y + row;

            if (wrapHeight > 0)
                line = Detail::wrapAround(line, wrapHeight);

            if (line < 0 || line >= numLines || lineCounts[line] >= lineLimit)
                continue;

            ++lineCounts[line];
            allowedRows[index * height + row] = 1;
        }
    }
}

bool SpriteDrawer::isRowAllowed(int sprite, int row) const noexcept
{
    return lineLimit <= 0 || allowedRows[sprite * gfx.getHeight() + row] != 0;
}

void SpriteDrawer::drawAt(IndexedBitmap& bitmap,
                          const Sprite& sprite,
                          int spriteIndex,
                          const Placed& placed,
                          int x,
                          int y,
                          Rect clip,
                          const PriorityBitmap* priorityBitmap) const
{
    auto width = gfx.getWidth();
    auto height = gfx.getHeight();
    auto left = std::max(x, clip.left);
    auto right = std::min(x + width, clip.right);
    auto top = std::max(y, clip.top);
    auto bottom = std::min(y + height, clip.bottom);

    if (left >= right || top >= bottom)
        return;

    auto* element = gfx.getElement(sprite.code);
    auto colourPenBase = sprite.colour * gfx.getColourGranularity();
    auto firstColumn = left - x;
    auto sourceX = placed.flipX ? width - 1 - firstColumn : firstColumn;
    auto step = placed.flipX ? -1 : 1;
    auto priority = sprite.priority;
    auto numPixelValues = 1 << gfx.getNumPlanes();

    for (auto screenY = top; screenY < bottom; ++screenY)
    {
        auto row = screenY - y;

        if (!isRowAllowed(spriteIndex, row))
            continue;

        auto sourceY = placed.flipY ? height - 1 - row : row;
        auto* source = element + sourceY * width + sourceX;
        auto* out = bitmap.getRow(screenY) + left;
        auto* layerPriority = priorityBitmap != nullptr
                                  ? priorityBitmap->getRow(screenY) + left
                                  : nullptr;

        auto writePen = [out](int i, Pen pen, bool isDrawn)
        { out[i] = Detail::choose(isDrawn, pen, out[i]); };

        auto writeAbove =
            [out, layerPriority, priority](int i, Pen pen, bool isDrawn)
        {
            auto isShown = isDrawn & (priority >= layerPriority[i]);
            out[i] = Detail::choose(isShown, pen, out[i]);
        };

        if (layerPriority == nullptr)
            Detail::forEachPixel(source,
                                 step,
                                 right - left,
                                 colourPenBase,
                                 numPixelValues,
                                 mapping,
                                 false,
                                 writePen);
        else
            Detail::forEachPixel(source,
                                 step,
                                 right - left,
                                 colourPenBase,
                                 numPixelValues,
                                 mapping,
                                 false,
                                 writeAbove);
    }
}

} // namespace Emulate
