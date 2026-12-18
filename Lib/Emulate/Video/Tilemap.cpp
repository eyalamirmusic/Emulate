#include "Tilemap.h"
#include "PenSpan.h"

#include <algorithm>
#include <cassert>
#include <utility>

namespace Emulate
{
namespace TilemapScans
{
int rowMajor(int column, int row, int columns, int)
{
    return row * columns + column;
}

int columnMajor(int column, int row, int, int rows)
{
    return column * rows + row;
}
} // namespace TilemapScans

namespace
{
// A position along a wrapping axis, split into a cell and the offset in it,
// stepped forward or back without dividing.
struct AxisCursor
{
    AxisCursor(int position, int cellSizeToUse, int numCellsToUse) noexcept
        : cell(position / cellSizeToUse)
        , offset(position % cellSizeToUse)
        , cellSize(cellSizeToUse)
        , numCells(numCellsToUse)
    {
    }

    int getRunTo(int direction) const noexcept
    {
        return direction > 0 ? cellSize - offset : offset + 1;
    }

    // Steps by `run`, which never passes the cell's end in that direction.
    void advance(int run, int direction) noexcept
    {
        if (direction > 0)
        {
            offset += run;

            if (offset == cellSize)
            {
                offset = 0;
                cell = cell + 1 == numCells ? 0 : cell + 1;
            }

            return;
        }

        offset -= run;

        if (offset < 0)
        {
            offset = cellSize - 1;
            cell = cell == 0 ? numCells - 1 : cell - 1;
        }
    }

    int cell = 0;
    int offset = 0;
    int cellSize = 1;
    int numCells = 1;
};
} // namespace

Tilemap::Tilemap(const GfxSet& gfxToUse,
                 int columnsToUse,
                 int rowsToUse,
                 TilemapScan scanToUse)
    : gfx(gfxToUse)
    , scan(std::move(scanToUse))
    , columns(columnsToUse)
    , rows(rowsToUse)
{
    assert(columns > 0 && rows > 0);
    setNumScrollRows(1);
    setNumScrollColumns(1);
}

int Tilemap::getTileIndex(int column, int row) const
{
    return scan(column, row, columns, rows);
}

void Tilemap::setTileInfoGetter(TileInfoGetter getter)
{
    getTileInfo = std::move(getter);
}

void Tilemap::setNumScrollRows(int count)
{
    assert(count > 0 && getHeightInPixels() % count == 0);
    rowScroll.clear();
    rowScroll.resize(count, 0);
}

void Tilemap::setNumScrollColumns(int count)
{
    assert(count > 0 && getWidthInPixels() % count == 0);
    columnScroll.clear();
    columnScroll.resize(count, 0);
}

void Tilemap::draw(IndexedBitmap& bitmap)
{
    draw(bitmap, bitmap.getBounds(), {});
}

void Tilemap::draw(IndexedBitmap& bitmap, Rect clip)
{
    draw(bitmap, clip, {});
}

void Tilemap::draw(IndexedBitmap& bitmap, Rect clip, const DrawOptions& options)
{
    if (!enabled || gfx.getCount() == 0)
        return;

    assert(options.priorityBitmap == nullptr
           || (options.priorityBitmap->getWidth() == bitmap.getWidth()
               && options.priorityBitmap->getHeight() == bitmap.getHeight()));

    clip = clip.getIntersection(bitmap.getBounds());

    tileCache.clear();
    tileCache.resize(columns, CachedTile {});

    for (auto y = clip.top; y < clip.bottom; ++y)
        drawLine(bitmap, y, clip.left, clip.right, options);
}

const Tilemap::CachedTile& Tilemap::fetchTile(int column, int row)
{
    auto& cached = tileCache[column];

    if (cached.row != row)
    {
        cached.row = row;
        cached.info = getTileInfo(getTileIndex(column, row));
        cached.element = gfx.getElement(cached.info.code);
    }

    return cached;
}

void Tilemap::drawLine(
    IndexedBitmap& bitmap, int y, int left, int right, const DrawOptions& options)
{
    using Detail::wrapAround;

    auto tileWidth = getTileWidth();
    auto tileHeight = getTileHeight();
    auto mapWidth = getWidthInPixels();
    auto mapHeight = getHeightInPixels();
    auto numColumnGroups = columnScroll.size();
    auto rowGroupHeight = mapHeight / rowScroll.size();
    auto columnGroupWidth = mapWidth / numColumnGroups;
    auto granularity = gfx.getColourGranularity();

    auto layerY = flipY ? bitmap.getHeight() - 1 - y : y;
    auto scrolledY = layerY + scrollY;
    auto rowOffset = rowScroll[wrapAround(scrolledY, mapHeight) / rowGroupHeight];
    auto direction = flipX ? -1 : 1;

    auto layerX = flipX ? bitmap.getWidth() - 1 - left : left;
    auto scrolledX = wrapAround(layerX + scrollX, mapWidth);
    auto group = AxisCursor {scrolledX, columnGroupWidth, numColumnGroups};
    auto tile =
        AxisCursor {wrapAround(scrolledX + rowOffset, mapWidth), tileWidth, columns};

    auto* pens = bitmap.getRow(y);
    auto* priorities = options.priorityBitmap != nullptr
                           ? options.priorityBitmap->getRow(y)
                           : nullptr;

    auto numPixelValues = 1 << gfx.getNumPlanes();
    auto hasColumnScroll = numColumnGroups > 1;
    auto mapY = wrapAround(scrolledY + columnScroll[0], mapHeight);
    auto tileRow = mapY / tileHeight;
    auto pixelY = mapY % tileHeight;

    for (auto x = left; x < right;)
    {
        if (hasColumnScroll)
        {
            mapY = wrapAround(scrolledY + columnScroll[group.cell], mapHeight);
            tileRow = mapY / tileHeight;
            pixelY = mapY % tileHeight;
        }

        auto run = std::min(
            {tile.getRunTo(direction), group.getRunTo(direction), right - x});

        auto& cached = fetchTile(tile.cell, tileRow);
        auto& info = cached.info;

        if (options.category < 0 || info.category == options.category)
        {
            auto sourceY = info.flipY ? tileHeight - 1 - pixelY : pixelY;
            auto sourceX = info.flipX ? tileWidth - 1 - tile.offset : tile.offset;
            auto step = info.flipX ? -direction : direction;
            auto* source = cached.element + sourceY * tileWidth + sourceX;
            auto* out = pens + x;
            auto colourPenBase = info.colour * granularity;

            if (priorities == nullptr)
            {
                Detail::forEachPixel(
                    source,
                    step,
                    run,
                    colourPenBase,
                    numPixelValues,
                    mapping,
                    options.opaque,
                    [out](int i, Pen pen, bool isDrawn)
                    { out[i] = Detail::choose(isDrawn, pen, out[i]); });
            }
            else
            {
                auto* outPriority = priorities + x;
                auto priority = options.priority;

                Detail::forEachPixel(source,
                                     step,
                                     run,
                                     colourPenBase,
                                     numPixelValues,
                                     mapping,
                                     options.opaque,
                                     [=](int i, Pen pen, bool isDrawn)
                                     {
                                         out[i] =
                                             Detail::choose(isDrawn, pen, out[i]);
                                         outPriority[i] = Detail::choose(
                                             isDrawn, priority, outPriority[i]);
                                     });
            }
        }

        x += run;
        tile.advance(run, direction);
        group.advance(run, direction);
    }
}

} // namespace Emulate
