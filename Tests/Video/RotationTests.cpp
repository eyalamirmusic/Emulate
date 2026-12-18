// Rotation: a 3x2 picture with every pixel distinct, turned each way the
// monitor can be mounted, and the display size a machine's info implies.

#include "Common.h"

#include <NanoTest/NanoTest.h>

namespace RotationTests
{
using namespace nano;
using Emulate::MachineInfo;
using Emulate::Picture;
using Emulate::PictureSize;
using Emulate::Rgba;
using Emulate::Rotation;

namespace
{
Rgba tag(int x, int y)
{
    return {static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y), 7, 255};
}

// Pixel (x, y) is tagged (x, y): a rotated pixel's tag says where it came from.
Picture makeTagged()
{
    auto picture = Picture {3, 2};

    for (auto y = 0; y < 2; ++y)
        for (auto x = 0; x < 3; ++x)
            picture.setPixel(x, y, tag(x, y));

    return picture;
}
} // namespace

auto tNone = test("Rotation/noneCopies") = []
{
    auto source = makeTagged();
    auto turned = Picture {};
    rotatePicture(source, Rotation::none, turned);
    check(turned.getWidth() == 3 && turned.getHeight() == 2);
    check(turned.hash() == source.hash());
};

auto tClockwise = test("Rotation/clockwisePutsTopLeftAtTopRight") = []
{
    auto turned = Picture {};
    rotatePicture(makeTagged(), Rotation::clockwise90, turned);

    check(turned.getWidth() == 2 && turned.getHeight() == 3);
    check(turned.getPixel(1, 0) == tag(0, 0));
    check(turned.getPixel(0, 0) == tag(0, 1));
    check(turned.getPixel(1, 2) == tag(2, 0));
    check(turned.getPixel(0, 2) == tag(2, 1));
};

auto tAnticlockwise = test("Rotation/anticlockwisePutsTopLeftAtBottomLeft") = []
{
    auto turned = Picture {};
    rotatePicture(makeTagged(), Rotation::anticlockwise90, turned);

    check(turned.getWidth() == 2 && turned.getHeight() == 3);
    check(turned.getPixel(0, 2) == tag(0, 0));
    check(turned.getPixel(0, 0) == tag(2, 0));
    check(turned.getPixel(1, 0) == tag(2, 1));
    check(turned.getPixel(1, 2) == tag(0, 1));
};

auto tUpsideDown = test("Rotation/upsideDownTurnsHalfway") = []
{
    auto turned = Picture {};
    rotatePicture(makeTagged(), Rotation::upsideDown, turned);

    check(turned.getWidth() == 3 && turned.getHeight() == 2);
    check(turned.getPixel(0, 0) == tag(2, 1));
    check(turned.getPixel(2, 1) == tag(0, 0));
};

auto tRoundTrip = test("Rotation/clockwiseThenAnticlockwiseIsIdentity") = []
{
    auto source = makeTagged();
    auto once = Picture {};
    auto back = Picture {};
    rotatePicture(source, Rotation::clockwise90, once);
    rotatePicture(once, Rotation::anticlockwise90, back);
    check(back.hash() == source.hash());
};

auto tDisplaySize = test("Rotation/displaySizeFollowsTheMount") = []
{
    auto info = MachineInfo {};
    info.width = 256;
    info.height = 224;
    check(getDisplaySize(info) == PictureSize {256, 224});

    info.rotation = Rotation::anticlockwise90;
    check(getDisplaySize(info) == PictureSize {224, 256});

    info.rotation = Rotation::upsideDown;
    check(getDisplaySize(info) == PictureSize {256, 224});
};

} // namespace RotationTests
