// A whole synthetic scene, the way a driver composes a frame: 2bpp tiles and
// 3bpp sprites decoded from generated ROMs, a resistor-DAC palette and lookup
// PROMs, a scrolled opaque background, a row-scrolled transparent foreground
// and 64 sprites with a line limit, into a 256x224 picture. Its hash is pinned
// so every machine and compiler must draw it identically; a benchmark of the
// same frame is printed, not checked.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <array>
#include <chrono>
#include <cinttypes>
#include <cstdio>

namespace SceneTests
{
using namespace nano;
using namespace VideoTestSupport;
using Emulate::ColourLookup;
using Emulate::ColourPromLayout;
using Emulate::DacScaling;
using Emulate::Palette;
using Emulate::Picture;
using Emulate::ResistorDac;
using Emulate::Rotation;
using Emulate::Sprite;
using Emulate::SpriteDrawer;
using Emulate::TileInfo;
using Emulate::Tilemap;
namespace TilemapScans = Emulate::TilemapScans;

namespace
{
constexpr std::uint64_t expectedSceneHash = 0xdce0cde5928b614e;
constexpr std::uint64_t expectedRotatedHash = 0xb91efadfa25fc656;

using Bytes = eacp::Vector<std::uint8_t>;

// A fixed 32-bit LCG: the same bytes everywhere.
class Generator
{
public:
    explicit Generator(std::uint32_t seed)
        : state(seed)
    {
    }

    std::uint8_t next() noexcept
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<std::uint8_t>(state >> 24);
    }

    Bytes bytes(int count)
    {
        auto result = Bytes {};

        for (auto i = 0; i < count; ++i)
            result.add(next());

        return result;
    }

private:
    std::uint32_t state;
};

eacp::Span<const std::uint8_t> spanOf(const Bytes& bytes)
{
    return {bytes.data(), bytes.getSize()};
}

GfxLayout tileLayout()
{
    auto layout = GfxLayout {};
    layout.count = 256;
    layout.planeOffsets = {0, Emulate::romFraction(4096, 1, 2)};
    layout.xOffsets = {0, 1, 2, 3, 4, 5, 6, 7};
    layout.yOffsets = {0, 8, 16, 24, 32, 40, 48, 56};
    layout.elementIncrement = 64;
    return layout;
}

GfxLayout spriteLayout()
{
    auto layout = GfxLayout {};
    layout.width = 16;
    layout.height = 16;
    layout.count = 64;
    layout.planeOffsets = {
        0, Emulate::romFraction(6144, 1, 3), Emulate::romFraction(6144, 2, 3)};

    for (auto i = 0; i < 16; ++i)
    {
        layout.xOffsets.add(i);
        layout.yOffsets.add(i * 16);
    }

    layout.elementIncrement = 256;
    return layout;
}

ColourPromLayout colourLayout()
{
    auto three = std::array<double, 3> {1000.0, 470.0, 220.0};
    auto two = std::array<double, 2> {470.0, 220.0};

    auto layout = ColourPromLayout {};
    layout.red = {0, {0, 1, 2}, ResistorDac {three, 1000.0}};
    layout.green = {0, {3, 4, 5}, ResistorDac {three, 1000.0}};
    layout.blue = {0, {6, 7}, ResistorDac {two, 1000.0}};
    layout.scaling = DacScaling::shared;
    return layout;
}

struct Scene
{
    Scene()
    {
        auto generator = Generator {0x1234'5678u};
        tiles.decode(tileLayout(), spanOf(generator.bytes(4096)));
        sprites.decode(spriteLayout(), spanOf(generator.bytes(6144)));
        palette =
            Palette::fromColourProm(spanOf(generator.bytes(32)), 32, colourLayout());
        tileLookup = ColourLookup::fromProm(spanOf(generator.bytes(256)), 256, 0x1F);
        spriteLookup =
            ColourLookup::fromProm(spanOf(generator.bytes(128)), 128, 0x1F);
        spriteLookup.makeColourTransparent(0);

        videoRam = generator.bytes(2048);
        colourRam = generator.bytes(2048);
        spriteRam = generator.bytes(64 * 4);

        background.setTileInfoGetter([this](int index) { return tileAt(index); });
        background.setPenMapping({&tileLookup, 0, -1});
        background.setScrollX(5);
        background.setScrollY(9);

        foreground.setTileInfoGetter([this](int index)
                                     { return tileAt(1024 + index); });
        foreground.setPenMapping({&tileLookup, 0, 0});
        foreground.setNumScrollRows(32);

        for (auto row = 0; row < 32; ++row)
            foreground.setRowScroll(row, row * 3);

        spriteDrawer.setPenMapping({&spriteLookup, 0, 0});
        spriteDrawer.setWrap(256, 256);
        spriteDrawer.setLineLimit(8);
    }

    TileInfo tileAt(int index) const
    {
        auto attributes = colourRam[index];
        return {videoRam[index],
                attributes & 0x3F,
                (attributes & 0x40) != 0,
                (attributes & 0x80) != 0};
    }

    void readSprites()
    {
        for (auto i = 0; i < 64; ++i)
        {
            auto* entry = spriteRam.data() + i * 4;
            spriteList[i] = {entry[0] - 8,
                             entry[1] - 16,
                             entry[2] & 0x3F,
                             entry[3] & 0x0F,
                             (entry[3] & 0x40) != 0,
                             (entry[3] & 0x80) != 0};
        }
    }

    void render(Picture& picture)
    {
        readSprites();
        background.draw(bitmap, bitmap.getBounds(), {.opaque = true});
        foreground.draw(bitmap);
        spriteDrawer.draw(bitmap, {spriteList.data(), spriteList.size()});
        renderToPicture(bitmap, palette, picture);
    }

    GfxSet tiles;
    GfxSet sprites;
    Palette palette;
    ColourLookup tileLookup;
    ColourLookup spriteLookup;
    Bytes videoRam;
    Bytes colourRam;
    Bytes spriteRam;
    Tilemap background {tiles, 32, 32, TilemapScans::rowMajor};
    Tilemap foreground {tiles, 32, 32, TilemapScans::columnMajor};
    SpriteDrawer spriteDrawer {sprites};
    std::array<Sprite, 64> spriteList {};
    IndexedBitmap bitmap {256, 224};
};
} // namespace

auto tSceneHash = test("Scene/syntheticSceneHashIsPinned") = []
{
    auto scene = Scene {};
    auto picture = Picture {};
    scene.render(picture);

    auto rotated = Picture {};
    rotatePicture(picture, Rotation::anticlockwise90, rotated);

    std::printf("Video scene hash 0x%016" PRIx64 ", rotated 0x%016" PRIx64 "\n",
                picture.hash(),
                rotated.hash());

    check(picture.getWidth() == 256 && picture.getHeight() == 224);
    check(rotated.getWidth() == 224 && rotated.getHeight() == 256);
    check(picture.hash() == expectedSceneHash);
    check(rotated.hash() == expectedRotatedHash);

    // Rendering again gives the same frame.
    auto again = Picture {};
    scene.render(again);
    check(again.hash() == picture.hash());
};

auto tBenchmark = test("Scene/benchmarkPrintsFrameTime") = []
{
    using Clock = std::chrono::steady_clock;

    auto scene = Scene {};
    auto picture = Picture {};
    scene.render(picture);

    constexpr auto frames = 300;
    auto start = Clock::now();

    for (auto i = 0; i < frames; ++i)
    {
        scene.background.setScrollX(i);
        scene.render(picture);
    }

    auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start);
    std::printf("Video benchmark: 256x224, 2 layers + 64 sprites + palette: "
                "%.1f us/frame over %d frames\n",
                elapsed.count() / frames,
                frames);

    auto timePart = [&](const char* name, auto&& part)
    {
        auto partStart = Clock::now();

        for (auto i = 0; i < frames; ++i)
            part();

        auto partTime =
            std::chrono::duration<double, std::micro>(Clock::now() - partStart);
        std::printf("  %s: %.1f us\n", name, partTime.count() / frames);
    };

    auto& bitmap = scene.bitmap;
    timePart(
        "background",
        [&]
        { scene.background.draw(bitmap, bitmap.getBounds(), {.opaque = true}); });
    timePart("foreground", [&] { scene.foreground.draw(bitmap); });
    timePart(
        "foreground opaque",
        [&]
        { scene.foreground.draw(bitmap, bitmap.getBounds(), {.opaque = true}); });
    timePart("sprites",
             [&]
             {
                 scene.spriteDrawer.draw(
                     bitmap, {scene.spriteList.data(), scene.spriteList.size()});
             });
    timePart("palette", [&] { renderToPicture(bitmap, scene.palette, picture); });
    timePart("line by line",
             [&]
             {
                 for (auto line = 0; line < 224; ++line)
                     scene.foreground.draw(bitmap,
                                           Rect::ofLines(256, line, line + 1));
             });

    check(picture.getWidth() == 256);
};

} // namespace SceneTests
