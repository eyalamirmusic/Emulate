// Tilemaps: each tile's colour is its RAM index and its pixels name their own
// position, so every pen on screen says which tile and pixel the scan, scroll,
// wrap and flips chose. Then transparency (raw pixel, colour lookup, opaque),
// categories with a priority bitmap, and drawing a few lines at a time.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <functional>

namespace TilemapTests
{
using namespace nano;
using namespace VideoTestSupport;
using Emulate::ColourLookup;
using Emulate::PriorityBitmap;
using Emulate::TileInfo;
using Emulate::Tilemap;
using Emulate::TilemapScan;
namespace TilemapScans = Emulate::TilemapScans;

namespace
{
constexpr int mapSize = 256;
constexpr int screenWidth = 256;
constexpr int screenHeight = 224;

struct TilemapRig
{
    explicit TilemapRig(TilemapScan scanToUse = TilemapScans::rowMajor)
        : scan(scanToUse)
        , tilemap(gfx, 32, 32, scanToUse)
    {
        tilemap.setTileInfoGetter([](int index) { return TileInfo {0, index}; });
        tilemap.setPenMapping({nullptr, 0, -1});
    }

    // The pen map pixel (mapX, mapY) shows.
    Pen mapPen(int mapX, int mapY) const
    {
        mapX = wrap(mapX, mapSize);
        mapY = wrap(mapY, mapSize);
        auto index = scan(mapX / 8, mapY / 8, 32, 32);
        return coordinatePen(index, mapX % 8, mapY % 8);
    }

    // True if every screen pixel shows the map pixel `toMap` gives for it.
    bool screenShows(const std::function<void(int, int, int&, int&)>& toMap) const
    {
        for (auto y = 0; y < screenHeight; ++y)
            for (auto x = 0; x < screenWidth; ++x)
            {
                auto mapX = 0;
                auto mapY = 0;
                toMap(x, y, mapX, mapY);

                if (bitmap.get(x, y) != mapPen(mapX, mapY))
                    return false;
            }

        return true;
    }

    GfxSet gfx = makeCoordinateGfx();
    TilemapScan scan;
    Tilemap tilemap;
    IndexedBitmap bitmap = makeBitmap(screenWidth, screenHeight);
};

void identity(int x, int y, int& mapX, int& mapY)
{
    mapX = x;
    mapY = y;
}
} // namespace

auto tRowMajor = test("Tilemap/rowMajorScan") = []
{
    auto rig = TilemapRig {};
    rig.tilemap.draw(rig.bitmap);

    check(rig.bitmap.get(0, 0) == coordinatePen(0, 0, 0));
    check(rig.bitmap.get(8, 0) == coordinatePen(1, 0, 0));
    check(rig.bitmap.get(0, 8) == coordinatePen(32, 0, 0));
    check(rig.bitmap.get(13, 21) == coordinatePen(65, 5, 5));
    check(rig.screenShows(identity));
};

auto tColumnMajor = test("Tilemap/columnMajorScan") = []
{
    auto rig = TilemapRig {TilemapScans::columnMajor};
    rig.tilemap.draw(rig.bitmap);

    check(rig.bitmap.get(8, 0) == coordinatePen(32, 0, 0));
    check(rig.bitmap.get(0, 8) == coordinatePen(1, 0, 0));
    check(rig.screenShows(identity));
};

auto tCustomScan = test("Tilemap/customScan") = []
{
    // Columns stored right to left, each top to bottom.
    auto rig = TilemapRig {[](int column, int row, int columns, int rows)
                           { return (columns - 1 - column) * rows + row; }};
    rig.tilemap.draw(rig.bitmap);

    check(rig.bitmap.get(0, 0) == coordinatePen(992, 0, 0));
    check(rig.bitmap.get(255, 9) == coordinatePen(1, 7, 1));
    check(rig.screenShows(identity));
};

auto tScroll = test("Tilemap/globalScrollWraps") = []
{
    auto rig = TilemapRig {};
    rig.tilemap.setScrollX(3);
    rig.tilemap.setScrollY(-5);
    rig.tilemap.draw(rig.bitmap);

    // (0, 0) shows map (3, 251); (255, 223) shows map (2, 218).
    check(rig.bitmap.get(0, 0) == coordinatePen(992, 3, 3));
    check(rig.bitmap.get(255, 223) == coordinatePen(27 * 32, 2, 2));
    check(rig.screenShows(
        [](int x, int y, int& mapX, int& mapY)
        {
            mapX = x + 3;
            mapY = y - 5;
        }));
};

auto tRowScroll = test("Tilemap/rowScrollByBandOfScrolledLine") = []
{
    auto rig = TilemapRig {};
    auto& tilemap = rig.tilemap;
    tilemap.setNumScrollRows(32);
    check(tilemap.getNumScrollRows() == 32);
    tilemap.setRowScroll(2, 5);
    tilemap.setRowScroll(31, -300);
    tilemap.setScrollY(8);
    tilemap.draw(rig.bitmap);

    // Screen line 8 is map line 16, band 2: shifted 5.
    check(rig.bitmap.get(0, 8) == coordinatePen(64, 5, 0));
    check(rig.bitmap.get(0, 7) == coordinatePen(32, 0, 7));
    check(rig.screenShows(
        [](int x, int y, int& mapX, int& mapY)
        {
            mapY = y + 8;
            auto band = wrap(mapY, mapSize) / 8;
            mapX = x + (band == 2 ? 5 : band == 31 ? -300 : 0);
        }));
};

auto tColumnScroll = test("Tilemap/columnScrollByScrolledColumn") = []
{
    auto rig = TilemapRig {};
    auto& tilemap = rig.tilemap;
    tilemap.setNumScrollColumns(32);
    tilemap.setColumnScroll(1, 8);
    tilemap.setColumnScroll(30, -3);
    tilemap.draw(rig.bitmap);

    check(rig.bitmap.get(8, 0) == coordinatePen(33, 0, 0));
    check(rig.bitmap.get(16, 0) == coordinatePen(2, 0, 0));
    check(rig.screenShows(
        [](int x, int y, int& mapX, int& mapY)
        {
            mapX = x;
            auto column = x / 8;
            mapY = y + (column == 1 ? 8 : column == 30 ? -3 : 0);
        }));
};

auto tFlipScreen = test("Tilemap/flipScreenMirrorsAcrossTheBitmap") = []
{
    auto normal = TilemapRig {};
    normal.tilemap.setScrollX(11);
    normal.tilemap.setScrollY(-37);
    normal.tilemap.draw(normal.bitmap);

    auto flipped = TilemapRig {};
    flipped.tilemap.setScrollX(11);
    flipped.tilemap.setScrollY(-37);
    flipped.tilemap.setFlip(true, true);
    flipped.tilemap.draw(flipped.bitmap);

    auto mirrored = true;

    for (auto y = 0; y < screenHeight; ++y)
        for (auto x = 0; x < screenWidth; ++x)
            mirrored = mirrored
                       && flipped.bitmap.get(x, y)
                              == normal.bitmap.get(screenWidth - 1 - x,
                                                   screenHeight - 1 - y);

    check(mirrored);

    auto onlyX = TilemapRig {};
    onlyX.tilemap.setFlip(true, false);
    onlyX.tilemap.draw(onlyX.bitmap);
    check(onlyX.bitmap.get(0, 0) == coordinatePen(31, 7, 0));
    check(onlyX.bitmap.get(255, 9) == coordinatePen(32, 0, 1));
};

auto tTileFlip = test("Tilemap/tileFlipsMirrorWithinTheTile") = []
{
    for (auto flipX: {false, true})
        for (auto flipY: {false, true})
        {
            auto rig = TilemapRig {};
            rig.tilemap.setTileInfoGetter(
                [=](int index) { return TileInfo {0, index, flipX, flipY}; });
            rig.tilemap.draw(rig.bitmap);

            auto px = flipX ? 6 : 1;
            auto py = flipY ? 5 : 2;
            check(rig.bitmap.get(9, 10) == coordinatePen(33, px, py));
        }

    // A tile flip under a flipped screen undoes it within the tile.
    auto rig = TilemapRig {};
    rig.tilemap.setTileInfoGetter([](int index)
                                  { return TileInfo {0, index, true, false}; });
    rig.tilemap.setFlip(true, false);
    rig.tilemap.draw(rig.bitmap);
    check(rig.bitmap.get(0, 0) == coordinatePen(31, 0, 0));
    check(rig.bitmap.get(3, 0) == coordinatePen(31, 3, 0));
};

auto tTransparentPixel = test("Tilemap/transparentPixelLeavesTheBitmap") = []
{
    auto rig = TilemapRig {};
    rig.tilemap.setPenMapping({nullptr, 0, 0});
    rig.tilemap.draw(rig.bitmap);

    check(rig.bitmap.get(0, 0) == untouched);
    check(rig.bitmap.get(8, 8) == untouched);
    check(rig.bitmap.get(1, 0) == coordinatePen(0, 1, 0));

    // Opaque draws it anyway.
    rig.tilemap.draw(rig.bitmap, rig.bitmap.getBounds(), {.opaque = true});
    check(rig.bitmap.get(0, 0) == coordinatePen(0, 0, 0));
};

auto tLookup = test("Tilemap/colourLookupAndPenBase") = []
{
    auto lookup = ColourLookup {64};

    for (auto pen = 0; pen < 64; ++pen)
    {
        lookup.set(pen, static_cast<Pen>(pen + 100));
        lookup.setTransparent(pen, pen % 2 == 1);
    }

    auto rig = TilemapRig {};
    rig.tilemap.setTileInfoGetter([](int) { return TileInfo {}; });
    rig.tilemap.setPenMapping({&lookup, 0, -1});
    rig.tilemap.draw(rig.bitmap);

    check(rig.bitmap.get(0, 0) == 100);
    check(rig.bitmap.get(1, 0) == untouched);
    check(rig.bitmap.get(2, 1) == 110);

    rig.tilemap.setPenMapping({nullptr, 1000, -1});
    rig.tilemap.draw(rig.bitmap);
    check(rig.bitmap.get(3, 2) == 1019);
};

auto tCategory = test("Tilemap/categoryAndPriorityBitmap") = []
{
    auto rig = TilemapRig {};
    rig.tilemap.setTileInfoGetter(
        [](int index) { return TileInfo {0, index, false, false, index & 1}; });

    auto priorities = PriorityBitmap {screenWidth, screenHeight};
    auto options = Tilemap::DrawOptions {};
    options.category = 1;
    options.priorityBitmap = &priorities;
    options.priority = 3;
    rig.tilemap.draw(rig.bitmap, rig.bitmap.getBounds(), options);

    check(rig.bitmap.get(0, 0) == untouched);
    check(rig.bitmap.get(8, 0) == coordinatePen(1, 0, 0));
    check(priorities.get(0, 0) == 0);
    check(priorities.get(8, 0) == 3);
    check(priorities.get(17, 30) == 0);
    check(priorities.get(25, 30) == 3);
};

auto tLines = test("Tilemap/drawingByLinesFollowsScrollChanges") = []
{
    auto rig = TilemapRig {};
    rig.tilemap.draw(rig.bitmap, Rect::ofLines(screenWidth, 0, 112));
    check(rig.bitmap.get(0, 112) == untouched);

    rig.tilemap.setScrollX(16);

    for (auto line = 112; line < screenHeight; ++line)
        rig.tilemap.draw(rig.bitmap, Rect::ofLines(screenWidth, line, line + 1));

    check(rig.screenShows(
        [](int x, int y, int& mapX, int& mapY)
        {
            mapX = y < 112 ? x : x + 16;
            mapY = y;
        }));

    // A clip narrower than the screen draws only inside it.
    auto clipped = TilemapRig {};
    clipped.tilemap.draw(clipped.bitmap, Rect {10, 20, 30, 40});
    check(clipped.bitmap.get(9, 25) == untouched);
    check(clipped.bitmap.get(30, 25) == untouched);
    check(clipped.bitmap.get(10, 20) == coordinatePen(65, 2, 4));
    check(clipped.bitmap.get(29, 39) == coordinatePen(4 * 32 + 3, 5, 7));
};

auto tDisabled = test("Tilemap/disabledDrawsNothing") = []
{
    auto rig = TilemapRig {};
    rig.tilemap.setEnabled(false);
    rig.tilemap.draw(rig.bitmap);
    check(rig.bitmap.get(5, 5) == untouched);
};

} // namespace TilemapTests
