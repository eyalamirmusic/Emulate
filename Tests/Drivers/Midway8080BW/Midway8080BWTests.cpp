// Midway8080BW on the homebrew board test program: the picture read out of
// video RAM and how it sits on the rotated monitor, the shifter, the two
// interrupts at their lines, the input ports, sound triggers starting sample
// playback, and the watchdog.

#include "Common.h"

#include <NanoTest/NanoTest.h>

namespace Midway8080BWTests
{
using namespace nano;
using namespace DriversTestSupport;
using Emulate::Button;
using Emulate::Picture;
using Emulate::Rgba;
using Emulate::Rotation;
using Emulate::Time;

namespace
{
constexpr Rgba white {255, 255, 255};
constexpr Rgba black {0, 0, 0};

bool isLit(const Picture& picture, int x, int y)
{
    return picture.getPixel(x, y) == white;
}

// Where raster pixel (x, y) appears on the monitor as the cabinet mounts it,
// turned anticlockwise: raster lines run bottom to top, left to right.
struct ScreenPoint
{
    int x = 0;
    int y = 0;
};

ScreenPoint toScreen(int rasterX, int rasterY)
{
    return {rasterY, Midway8080BW::rasterWidth - 1 - rasterX};
}

void runFrames(Midway8080BW& machine, int count)
{
    for (auto i = 0; i < count; ++i)
        machine.runFrame();
}

void boot(Midway8080BW& machine)
{
    runFrames(machine, BoardTest::bootFrames);
}

bool isSilent(const Emulate::AudioBlock& audio)
{
    for (auto sample: audio.samples)
        if (sample != 0)
            return false;

    return true;
}

auto tInfo = test("Midway8080BW/describesARotatedRasterAt60Hz") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};
    auto& info = machine.getInfo();

    check(info.width == 256);
    check(info.height == 224);
    check(info.rotation == Rotation::anticlockwise90);
    check(info.frameRate == Emulate::Clock::fromHz(60));
    check(machine.getCpu().getClock().toHz() == 1'996'800.0);
};

auto tPicture = test("Midway8080BW/drawsVideoRamOneBitAPixelLsbFirst") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};
    boot(machine);

    auto& picture = machine.getFrame().picture;

    for (auto y = 0; y < 224; ++y)
    {
        check(isLit(picture, 0, y));
        check(isLit(picture, 255, y));
    }

    for (auto x = 0; x < 256; ++x)
    {
        check(isLit(picture, x, 0));
        check(isLit(picture, x, 223));
    }

    // The marker byte 0x05 at line 10, byte 2: bits 0 and 2 are x 16 and 18.
    check(isLit(picture, 16, 10));
    check(!isLit(picture, 17, 10));
    check(isLit(picture, 18, 10));
    check(picture.getPixel(19, 10) == black);
    check(!isLit(picture, 15, 10));

    // Every pixel matches its bit in video RAM.
    auto mismatches = 0;

    for (auto y = 0; y < 224; ++y)
        for (auto x = 0; x < 256; ++x)
        {
            auto byte = readByte(machine, 0x2400 + y * 32 + x / 8);
            auto bit = (byte >> (x % 8) & 1) != 0;
            mismatches += bit != isLit(picture, x, y) ? 1 : 0;
        }

    check(mismatches == 0);
};

auto tOrientation = test("Midway8080BW/firstVideoByteIsBottomLeftOnTheMonitor") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};
    boot(machine);

    // Byte 2400 is raster x 0-7 of line 0: up from the bottom-left corner.
    auto first = toScreen(0, 0);
    check(first.x == 0);
    check(first.y == 255);

    auto upward = toScreen(7, 0);
    check(upward.x == 0);
    check(upward.y == 248);

    // The last byte, 3FFF, is the top right; the end of line 0 the top left.
    auto last = toScreen(255, 223);
    check(last.x == 223);
    check(last.y == 0);

    auto endOfFirstLine = toScreen(255, 0);
    check(endOfFirstLine.x == 0);
    check(endOfFirstLine.y == 0);

    // The marker at raster line 10 is a column 10 pixels from the left.
    auto marker = toScreen(16, 10);
    check(marker.x == 10);
    check(marker.y == 239);
    check(isLit(machine.getFrame().picture, 16, 10));
};

auto tShifter = test("Midway8080BW/shifterReturnsTheWindowAtEachAmount") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};
    boot(machine);

    check(machine.getShiftRegister() == BoardTest::shiftValue);
    check(readByte(machine, BoardTest::shiftOk) == 0x01);

    for (auto amount = 0; amount < 8; ++amount)
    {
        auto expected = (BoardTest::shiftValue >> (8 - amount)) & 0xFF;
        check(readByte(machine, BoardTest::shiftResults + amount) == expected);
    }
};

auto tInterruptsPerFrame = test("Midway8080BW/twoInterruptsEveryFrame") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};
    boot(machine);

    auto mid = readWord(machine, BoardTest::midCount);
    auto vblank = readWord(machine, BoardTest::vblankCount);
    runFrames(machine, 30);

    check(readWord(machine, BoardTest::midCount) == mid + 30);
    check(readWord(machine, BoardTest::vblankCount) == vblank + 30);
};

auto tInterruptLines = test("Midway8080BW/interruptsArriveAtLines96And224") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};
    boot(machine);

    auto timing = Midway8080BW::getScreenTiming();
    auto frame = machine.getFrameNumber();
    auto& scheduler = machine.getScheduler();
    auto margin = Time::fromMicroseconds(100);

    auto mid = readWord(machine, BoardTest::midCount);
    auto vblank = readWord(machine, BoardTest::vblankCount);

    auto midLine = timing.getLineStart(frame, Midway8080BW::midScreenLine);
    scheduler.runUntil(midLine - Time::fromMicroseconds(1));
    check(readWord(machine, BoardTest::midCount) == mid);

    scheduler.runUntil(midLine + margin);
    check(readWord(machine, BoardTest::midCount) == mid + 1);
    check(readWord(machine, BoardTest::vblankCount) == vblank);

    auto vblankLine = timing.getLineStart(frame, Midway8080BW::vblankLine);
    check(vblankLine == timing.getVblankStart(frame));

    scheduler.runUntil(vblankLine - Time::fromMicroseconds(1));
    check(readWord(machine, BoardTest::vblankCount) == vblank);

    scheduler.runUntil(vblankLine + margin);
    check(readWord(machine, BoardTest::vblankCount) == vblank + 1);
    check(readWord(machine, BoardTest::midCount) == mid + 1);

    // The rest of the frame runs as usual.
    machine.runFrame();
    check(machine.getFrameNumber() == frame + 1);
};

auto tBlockMoves = test("Midway8080BW/vblankHandlerMovesTheBlock") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};
    boot(machine);

    auto lineOf = [&]
    { return (readWord(machine, BoardTest::blockAddress) - 0x2400) / 32; };

    auto line = lineOf();
    machine.runFrame();
    check(lineOf() == line + 1);

    auto& picture = machine.getFrame().picture;
    check(isLit(picture, 128, line + 1));
    check(isLit(picture, 135, line + 8));
    check(!isLit(picture, 128, line));
    check(!isLit(picture, 136, line + 1));
};

auto tInputs = test("Midway8080BW/inputPortsCarryButtonsAndSwitches") = []
{
    auto rom = loadTestRom();
    auto options = Midway8080BW::Options {};
    options.dipSwitches = {0xFF, 0xFF};

    auto machine = Midway8080BW {rom, {}, options};
    boot(machine);

    check(readByte(machine, BoardTest::input0) == 0x0F);
    check(readByte(machine, BoardTest::input1) == 0x08);
    check(readByte(machine, BoardTest::input2) == 0x8B);

    auto& inputs = machine.getInputs();
    inputs.set(Button::coin1, true);
    inputs.set(Button::start2, true);
    inputs.set(Button::p1Button1, true);
    inputs.set(Button::p1Right, true);
    inputs.set(Button::p2Left, true);
    inputs.set(Button::tilt, true);
    machine.setDipSwitches({0x00, 0x02});
    machine.runFrame();

    check(readByte(machine, BoardTest::input0) == (0x0E | 0x10 | 0x40));
    check(readByte(machine, BoardTest::input1)
          == (0x08 | 0x01 | 0x02 | 0x10 | 0x40));
    check(readByte(machine, BoardTest::input2) == (0x02 | 0x04 | 0x20));

    inputs.clear();
    inputs.set(Button::p1Left, true);
    inputs.set(Button::p2Button1, true);
    inputs.set(Button::p2Right, true);
    machine.runFrame();

    check(readByte(machine, BoardTest::input1) == (0x08 | 0x20));
    check(readByte(machine, BoardTest::input2) == (0x02 | 0x10 | 0x40));
};

auto tSoundTrigger = test("Midway8080BW/soundBitStartsItsSample") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom, makeBoardSamples()};
    boot(machine);

    check(isSilent(machine.getFrame().audio));
    check(!machine.getSounds().isPlaying(1));

    // 1P Shot sets port 3 bit 1, sound 1, a one-shot.
    machine.getInputs().set(Button::p1Button1, true);
    machine.runFrame();

    check(machine.getSounds().isPlaying(1));
    check(!isSilent(machine.getFrame().audio));
    check(machine.getSounds().getTriggers() == 0x02);

    // Released, the one-shot plays on to its end (2300 samples at 22.05 kHz,
    // about 6 frames), then stops.
    machine.getInputs().clear();
    machine.runFrame();
    check(machine.getSounds().isPlaying(1));

    runFrames(machine, 8);
    check(!machine.getSounds().isPlaying(1));
    check(isSilent(machine.getFrame().audio));

    // 1P Left sets port 5 bit 0, sound 5.
    machine.getInputs().set(Button::p1Left, true);
    machine.runFrame();
    check(machine.getSounds().isPlaying(5));
    check(machine.getSounds().getTriggers() == 1u << 5);
};

auto tSilentWithoutSamples = test("Midway8080BW/silentWithNoSamples") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};
    boot(machine);

    machine.getInputs().set(Button::p1Button1, true);
    machine.getInputs().set(Button::p1Left, true);
    runFrames(machine, 5);

    check(machine.getSounds().getTriggers() == (0x02u | 1u << 5));
    check(machine.getFrame().audio.getNumFrames() == 800);
    check(isSilent(machine.getFrame().audio));
};

auto tWatchdogFed = test("Midway8080BW/watchdogStaysQuietWhileFed") = []
{
    auto rom = loadTestRom();
    auto machine = Midway8080BW {rom};
    runFrames(machine, 300);

    check(machine.getWatchdogResets() == 0);
    check(readByte(machine, BoardTest::boots) == 1);
    check(machine.getWatchdogCount() <= 1);
};

auto tWatchdogBites = test("Midway8080BW/watchdogResetsAHungCpu") = []
{
    auto rom = loadTestRom();
    auto options = Midway8080BW::Options {};
    options.watchdogFrames = 30;

    auto machine = Midway8080BW {rom, {}, options};
    boot(machine);
    check(readByte(machine, BoardTest::boots) == 1);

    // 1P Start makes the program disable interrupts and halt.
    machine.getInputs().set(Button::start1, true);
    runFrames(machine, 2);
    machine.getInputs().clear();

    check(machine.getCpu().getRegisters().halted);
    runFrames(machine, 25);
    check(machine.getWatchdogResets() == 0);
    check(readByte(machine, BoardTest::boots) == 1);

    runFrames(machine, 10);
    check(machine.getWatchdogResets() == 1);
    check(readByte(machine, BoardTest::boots) == 2);

    // Restarted, the program feeds it again.
    runFrames(machine, 100);
    check(machine.getWatchdogResets() == 1);
    check(readByte(machine, BoardTest::shiftOk) == 0x01);
};

auto tWatchdogOff = test("Midway8080BW/watchdogCanBeTurnedOff") = []
{
    auto rom = loadTestRom();
    auto options = Midway8080BW::Options {};
    options.watchdogFrames = 0;

    auto machine = Midway8080BW {rom, {}, options};
    boot(machine);
    machine.getInputs().set(Button::start1, true);
    runFrames(machine, 200);

    check(machine.getWatchdogResets() == 0);
    check(readByte(machine, BoardTest::boots) == 1);
};
} // namespace
} // namespace Midway8080BWTests
