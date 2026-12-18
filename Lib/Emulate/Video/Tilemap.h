#pragma once

#include "Bitmap.h"
#include "GfxDecoder.h"
#include "Palette.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>
#include <functional>

namespace Emulate
{
// What a driver's tile-info callback says about one tile: which element of
// the gfx set, which colour, whether it is mirrored, and a category the
// driver can draw separately (tiles that go over the sprites, say).
struct TileInfo
{
    int code = 0;
    int colour = 0;
    bool flipX = false;
    bool flipY = false;
    int category = 0;
};

// Where tile (column, row) of a columns x rows map lives in video RAM.
using TilemapScan = std::function<int(int column, int row, int columns, int rows)>;

namespace TilemapScans
{
// Index row * columns + column: a row of tiles is consecutive in RAM.
int rowMajor(int column, int row, int columns, int rows);

// Index column * rows + row: a column of tiles is consecutive in RAM, as on
// boards whose monitor is mounted sideways.
int columnMajor(int column, int row, int columns, int rows);
} // namespace TilemapScans

// A layer of tiles over a board's video and colour RAM. The tilemap keeps no
// copy of the RAM: each draw asks the driver's callback for the tiles it
// covers (once per tile per draw), so a draw always shows the RAM as it is at
// that moment, and a driver gets raster effects by drawing a few lines at a
// time (Rect::ofLines) at the right scheduler time.
//
// Screen pixel (x, y) shows map pixel
//
//   mapX = x + scrollX + rowScroll[row group of (y + scrollY)]
//   mapY = y + scrollY + columnScroll[column group of (x + scrollX)]
//
// wrapped around the map's size, with x and y mirrored first across the
// bitmap drawn into when the screen is flipped. Row groups split the map's
// height evenly into getNumScrollRows() bands, column groups its width into
// getNumScrollColumns(); with one group each, the scroll is global.
class Tilemap
{
public:
    using TileInfoGetter = std::function<TileInfo(int index)>;

    // Draws a whole layer, or one category of it, into a bitmap. With a
    // priority bitmap, every pixel drawn also writes `priority` there for
    // sprites to test against.
    struct DrawOptions
    {
        int category = -1;
        bool opaque = false;
        PriorityBitmap* priorityBitmap = nullptr;
        std::uint8_t priority = 0;
    };

    // A columns x rows map of `gfx`'s elements. The gfx set must outlive the
    // tilemap, and may be decoded after it is made: tile size is read from
    // it. Scroll groups are counted again after a decode that changes it.
    Tilemap(const GfxSet& gfx, int columns, int rows, TilemapScan scan);

    int getColumns() const noexcept { return columns; }
    int getRows() const noexcept { return rows; }
    int getTileWidth() const noexcept { return gfx.getWidth(); }
    int getTileHeight() const noexcept { return gfx.getHeight(); }
    int getWidthInPixels() const noexcept { return columns * getTileWidth(); }
    int getHeightInPixels() const noexcept { return rows * getTileHeight(); }

    // The RAM index of map tile (column, row), by the scan.
    int getTileIndex(int column, int row) const;

    void setTileInfoGetter(TileInfoGetter getter);
    void setPenMapping(const PenMapping& newMapping) noexcept
    {
        mapping = newMapping;
    }
    const PenMapping& getPenMapping() const noexcept { return mapping; }

    void setEnabled(bool shouldBeEnabled) noexcept { enabled = shouldBeEnabled; }
    bool isEnabled() const noexcept { return enabled; }

    void setScrollX(int value) noexcept { scrollX = value; }
    void setScrollY(int value) noexcept { scrollY = value; }
    int getScrollX() const noexcept { return scrollX; }
    int getScrollY() const noexcept { return scrollY; }

    // Splits the map into `count` horizontally scrolled bands (count divides
    // the map's height in pixels) or vertically scrolled columns (count
    // divides its width), all at 0.
    void setNumScrollRows(int count);
    void setNumScrollColumns(int count);
    int getNumScrollRows() const noexcept { return rowScroll.size(); }
    int getNumScrollColumns() const noexcept { return columnScroll.size(); }

    void setRowScroll(int group, int value) noexcept { rowScroll[group] = value; }
    void setColumnScroll(int group, int value) noexcept
    {
        columnScroll[group] = value;
    }

    // The cocktail cabinet's flip: the layer is mirrored across the bitmap
    // it is drawn into.
    void setFlip(bool shouldFlipX, bool shouldFlipY) noexcept
    {
        flipX = shouldFlipX;
        flipY = shouldFlipY;
    }

    // Draws the part of the layer inside `clip` (and the bitmap).
    void draw(IndexedBitmap& bitmap, Rect clip, const DrawOptions& options);
    void draw(IndexedBitmap& bitmap, Rect clip);
    void draw(IndexedBitmap& bitmap);

private:
    // The tile last fetched for each map column, with the map row it was
    // fetched for. Emptied at the start of every draw.
    struct CachedTile
    {
        int row = -1;
        TileInfo info;
        const std::uint8_t* element = nullptr;
    };

    const CachedTile& fetchTile(int column, int row);

    void drawLine(IndexedBitmap& bitmap,
                  int y,
                  int left,
                  int right,
                  const DrawOptions& options);

    const GfxSet& gfx;
    TilemapScan scan;
    TileInfoGetter getTileInfo = [](int) { return TileInfo {}; };
    PenMapping mapping;
    int columns = 0;
    int rows = 0;
    int scrollX = 0;
    int scrollY = 0;
    eacp::Vector<int> rowScroll;
    eacp::Vector<int> columnScroll;
    bool flipX = false;
    bool flipY = false;
    bool enabled = true;
    eacp::Vector<CachedTile> tileCache;
};

} // namespace Emulate
