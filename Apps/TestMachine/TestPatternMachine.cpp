#include "TestPatternMachine.h"

#include <iterator>

namespace Emulate
{
namespace
{
constexpr Rgba colourBars[] = {{192, 192, 192},
                               {192, 192, 0},
                               {0, 192, 192},
                               {0, 192, 0},
                               {192, 0, 192},
                               {192, 0, 0},
                               {0, 0, 192},
                               {16, 16, 16}};

constexpr int numColourBars = static_cast<int>(std::size(colourBars));
constexpr int boxSize = 16;

// Back and forth across `span` positions, one per frame.
int bounce(std::int64_t frame, int span) noexcept
{
    auto period = span * 2;
    auto position = static_cast<int>(frame % period);
    return position < span ? position : period - position;
}

void drawColourBars(Picture& picture, int top, int bottom) noexcept
{
    auto width = picture.getWidth();

    for (auto y = top; y < bottom; ++y)
        for (auto x = 0; x < width; ++x)
            picture.setPixel(x, y, colourBars[x * numColourBars / width]);
}

void drawCheckerboard(Picture& picture,
                      int top,
                      int bottom,
                      std::int64_t frame) noexcept
{
    auto scroll = static_cast<int>(frame % 256);

    for (auto y = top; y < bottom; ++y)
    {
        for (auto x = 0; x < picture.getWidth(); ++x)
        {
            auto value = ((x + scroll) ^ y) & 0xff;
            auto isLight = (((x + scroll) / 8 + y / 8) & 1) != 0;
            auto shade =
                static_cast<std::uint8_t>(isLight ? 160 + value / 4 : value / 4);
            picture.setPixel(x, y, {shade, shade, shade});
        }
    }
}

void drawBox(Picture& picture, int left, int top) noexcept
{
    for (auto y = top; y < top + boxSize; ++y)
        for (auto x = left; x < left + boxSize; ++x)
            picture.setPixel(x, y, {255, 255, 255});
}
} // namespace

TestPatternMachine::TestPatternMachine()
    : Machine(makeInfo())
{
    addSound(tone);
}

MachineInfo TestPatternMachine::makeInfo()
{
    auto info = MachineInfo {};
    info.name = name;
    info.description = "Test pattern: colour bars, a bouncing box and a tone";
    info.width = 256;
    info.height = 224;
    info.frameRate = Clock::fromHz(60);
    info.sampleRate = 48000;
    info.numChannels = 1;
    return info;
}

void TestPatternMachine::renderPicture(Picture& picture)
{
    auto number = getFrameNumber();
    auto width = picture.getWidth();
    auto height = picture.getHeight();
    auto barsBottom = height * 2 / 3;

    drawColourBars(picture, 0, barsBottom);
    drawCheckerboard(picture, barsBottom, height, number);
    drawBox(picture,
            bounce(number, width - boxSize),
            bounce(number * 3, height - boxSize));
}
} // namespace Emulate
