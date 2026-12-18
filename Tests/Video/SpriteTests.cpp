// Sprites: 8x8 sprites whose pixels name their own position, drawn into a
// small bitmap: clipping at the edges and to a cliprect, flips, overlap order,
// a priority bitmap, wraparound, the flipped screen and the per-line limit.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <array>

namespace SpriteTests
{
using namespace nano;
using namespace VideoTestSupport;
using Emulate::PriorityBitmap;
using Emulate::Sprite;
using Emulate::SpriteDrawer;
using Emulate::SpriteOrder;

namespace
{
constexpr int bitmapWidth = 64;
constexpr int bitmapHeight = 48;

struct SpriteRig
{
    SpriteRig() { drawer.setPenMapping({nullptr, 0, -1}); }

    template <std::size_t Count>
    void draw(const std::array<Sprite, Count>& sprites)
    {
        drawer.draw(bitmap, {sprites.data(), sprites.size()});
    }

    GfxSet gfx = makeCoordinateGfx();
    SpriteDrawer drawer {gfx};
    IndexedBitmap bitmap = makeBitmap(bitmapWidth, bitmapHeight);
};

int countPens(const IndexedBitmap& bitmap, int colour)
{
    auto count = 0;

    for (auto pen: bitmap.getValues())
        if (pen != untouched && pen / 64 == colour)
            ++count;

    return count;
}
} // namespace

auto tPlacement = test("Sprites/placedAtTheirTopLeft") = []
{
    auto rig = SpriteRig {};
    rig.draw(std::array {Sprite {10, 20, 0, 2}});

    check(rig.bitmap.get(10, 20) == coordinatePen(2, 0, 0));
    check(rig.bitmap.get(17, 27) == coordinatePen(2, 7, 7));
    check(rig.bitmap.get(9, 20) == untouched);
    check(rig.bitmap.get(18, 27) == untouched);
    check(countPens(rig.bitmap, 2) == 64);
};

auto tEdges = test("Sprites/clippedAtTheBitmapAndCliprect") = []
{
    auto rig = SpriteRig {};
    rig.draw(std::array {Sprite {-3, -2, 0, 1}, Sprite {60, 44, 0, 2}});

    check(rig.bitmap.get(0, 0) == coordinatePen(1, 3, 2));
    check(countPens(rig.bitmap, 1) == 5 * 6);
    check(rig.bitmap.get(63, 47) == coordinatePen(2, 3, 3));
    check(countPens(rig.bitmap, 2) == 4 * 4);

    auto clipped = SpriteRig {};
    auto sprites = std::array {Sprite {10, 10, 0, 3}};
    clipped.drawer.draw(
        clipped.bitmap, {sprites.data(), sprites.size()}, Rect {12, 11, 14, 30});

    check(countPens(clipped.bitmap, 3) == 2 * 7);
    check(clipped.bitmap.get(12, 11) == coordinatePen(3, 2, 1));
    check(clipped.bitmap.get(11, 11) == untouched);
};

auto tFlips = test("Sprites/flipsMirrorTheElement") = []
{
    auto rig = SpriteRig {};
    rig.draw(std::array {Sprite {0, 0, 0, 0, true, false},
                         Sprite {10, 0, 0, 0, false, true},
                         Sprite {20, 0, 0, 0, true, true}});

    check(rig.bitmap.get(1, 2) == coordinatePen(0, 6, 2));
    check(rig.bitmap.get(11, 2) == coordinatePen(0, 1, 5));
    check(rig.bitmap.get(21, 2) == coordinatePen(0, 6, 5));

    // Flipped and clipped: the left edge shows the element's right side.
    auto clipped = SpriteRig {};
    clipped.draw(std::array {Sprite {-2, 0, 0, 0, true, false}});
    check(clipped.bitmap.get(0, 0) == coordinatePen(0, 5, 0));
};

auto tOrder = test("Sprites/overlapOrder") = []
{
    auto sprites = std::array {Sprite {0, 0, 0, 1}, Sprite {4, 4, 0, 2}};

    auto first = SpriteRig {};
    first.draw(sprites);
    check(first.bitmap.get(5, 5) == coordinatePen(1, 5, 5));

    auto last = SpriteRig {};
    last.drawer.setOrder(SpriteOrder::lastOnTop);
    last.draw(sprites);
    check(last.bitmap.get(5, 5) == coordinatePen(2, 1, 1));
};

auto tTransparency = test("Sprites/transparentPixelShowsWhatIsBelow") = []
{
    auto rig = SpriteRig {};
    rig.drawer.setPenMapping({nullptr, 0, 9});
    rig.draw(std::array {Sprite {0, 0, 0, 1}, Sprite {1, 0, 0, 2}});

    // Pixel 9 is (1, 1): sprite 0 lets sprite 1 show through there.
    check(rig.bitmap.get(1, 1) == coordinatePen(2, 0, 1));
    check(rig.bitmap.get(2, 1) == coordinatePen(1, 2, 1));
};

auto tPriority = test("Sprites/priorityBitmapHidesLowerSprites") = []
{
    auto priorities = PriorityBitmap {bitmapWidth, bitmapHeight};
    priorities.fill(2, Rect {0, 0, 4, 48});

    auto rig = SpriteRig {};
    auto sprites = std::array {Sprite {0, 0, 0, 1, false, false, 1},
                               Sprite {0, 10, 0, 2, false, false, 2}};
    rig.drawer.draw(rig.bitmap,
                    {sprites.data(), sprites.size()},
                    rig.bitmap.getBounds(),
                    &priorities);

    check(rig.bitmap.get(3, 0) == untouched);
    check(rig.bitmap.get(4, 0) == coordinatePen(1, 4, 0));
    check(rig.bitmap.get(3, 10) == coordinatePen(2, 3, 0));
};

auto tWrap = test("Sprites/positionsWrapAroundTheCounters") = []
{
    auto rig = SpriteRig {};
    rig.drawer.setWrap(64, 48);
    rig.draw(std::array {Sprite {60, 46, 0, 1}, Sprite {-130, 20, 0, 2}});

    check(rig.bitmap.get(60, 46) == coordinatePen(1, 0, 0));
    check(rig.bitmap.get(0, 46) == coordinatePen(1, 4, 0));
    check(rig.bitmap.get(60, 0) == coordinatePen(1, 0, 2));
    check(rig.bitmap.get(3, 5) == coordinatePen(1, 7, 7));
    check(countPens(rig.bitmap, 1) == 64);

    // -130 wraps to 62.
    check(rig.bitmap.get(62, 20) == coordinatePen(2, 0, 0));
    check(rig.bitmap.get(0, 20) == coordinatePen(2, 2, 0));
    check(countPens(rig.bitmap, 2) == 64);
};

auto tFlipScreen = test("Sprites/flippedScreenMirrorsPositionsAndFlips") = []
{
    auto rig = SpriteRig {};
    rig.drawer.setFlip(true, true);
    rig.draw(std::array {Sprite {10, 20, 0, 1}});

    // At (64 - 10 - 8, 48 - 20 - 8) = (46, 20), turned round.
    check(rig.bitmap.get(46, 20) == coordinatePen(1, 7, 7));
    check(rig.bitmap.get(53, 27) == coordinatePen(1, 0, 0));
};

auto tLineLimit = test("Sprites/lineLimitDropsLaterSpritesOnFullLines") = []
{
    auto sprites = std::array {Sprite {0, 0, 0, 1},
                               Sprite {10, 4, 0, 2},
                               Sprite {20, 6, 0, 3},
                               Sprite {30, 20, 0, 4}};

    auto rig = SpriteRig {};
    rig.drawer.setLineLimit(2);
    rig.draw(sprites);

    // Lines 6 and 7 already hold sprites 1 and 2: sprite 3 loses its top two
    // rows. Sprite 4 is alone on its lines.
    check(countPens(rig.bitmap, 1) == 64);
    check(countPens(rig.bitmap, 2) == 64);
    check(countPens(rig.bitmap, 3) == 48);
    check(rig.bitmap.get(20, 7) == untouched);
    check(rig.bitmap.get(20, 8) == coordinatePen(3, 0, 2));
    check(countPens(rig.bitmap, 4) == 64);

    // The limit follows list order whatever the draw order.
    auto last = SpriteRig {};
    last.drawer.setLineLimit(2);
    last.drawer.setOrder(SpriteOrder::lastOnTop);
    last.draw(sprites);
    check(countPens(last.bitmap, 3) == 48);

    auto unlimited = SpriteRig {};
    unlimited.draw(sprites);
    check(countPens(unlimited.bitmap, 3) == 64);
};

} // namespace SpriteTests
