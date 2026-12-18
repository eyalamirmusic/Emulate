#pragma once

// Shared by the Namco Z80 maze board tests: the homebrew test program, the
// addresses of the variables it keeps in work RAM, synthetic graphics ROMs
// and colour, lookup and sound PROMs (all generated here, none from a game),
// and a reference model of the picture in the viewed (rotated) orientation,
// written from the board's documented layout independently of the driver.

#include "Common.h"

#include <Drivers/NamcoZ80Maze/NamcoZ80Maze.h>
#include <Drivers/NamcoZ80Maze/NamcoZ80MazeDrivers.h>

#include <array>
#include <cmath>
#include <cstdint>

namespace MazeTestSupport
{
using Emulate::Bytes;
using Emulate::NamcoZ80Maze;
using Emulate::Rgba;

// Work RAM variables of TestRom/MazeBoardTest.asm.
namespace MazeTest
{
constexpr int boots = 0x4C00;
constexpr int vblankCount = 0x4C02;
constexpr int countA = 0x4C04;
constexpr int countB = 0x4C06;
constexpr int input0 = 0x4C08;
constexpr int input1 = 0x4C09;
constexpr int dips = 0x4C0A;
constexpr int ready = 0x4C0B;
constexpr int loops = 0x4C0C;

constexpr std::uint8_t vectorA = 0x10;
constexpr std::uint8_t vectorB = 0x12;
constexpr std::uint8_t vectorPage = 0x0F;
constexpr std::uint8_t readyValue = 0x5A;

// Frames before the program has drawn the map and enabled interrupts.
constexpr int bootFrames = 6;
} // namespace MazeTest

constexpr int viewedWidth = 224;
constexpr int viewedHeight = 288;

inline Bytes loadMazeProgram()
{
    return DriversTestSupport::toBytes(eacp::Files::readFile(EMULATE_MAZE_TEST_ROM));
}

// DI, HALT: a program that leaves the board to the test.
inline Bytes makeHaltProgram()
{
    return Bytes {0xF3, 0x76};
}

// The synthetic art, by viewed pixel (px right, py down). Asymmetric both
// ways, so a mirrored or turned element shows.
inline int tilePixel(int code, int px, int py)
{
    return (code * 7 + px * 3 + py * py + (px > py ? 1 : 0)) & 3;
}

inline int spritePixel(int code, int px, int py)
{
    if ((px + 2 * py + code) % 5 == 0)
        return 0;

    return 1 + (px * py + code + py) % 3;
}

// Puts a 2-bit pixel at a byte's nibble row: bit 1 in the high nibble, bit 0
// in the low, the row from the nibble's top bit down.
inline void putPixel(Bytes& rom, int byte, int rowInNibble, int value)
{
    auto shift = 3 - rowInNibble;
    rom[byte] = static_cast<std::uint8_t>(
        rom[byte] | ((value >> 1) & 1) << (shift + 4) | (value & 1) << shift);
}

// Tiles, as the board's documentation lays them out: 16 bytes each, bytes
// 0-7 the lower four rows and 8-15 the upper four, a byte per column from the
// right.
inline Bytes makeTileRom()
{
    auto rom = Bytes {};
    rom.resize(NamcoZ80Maze::tileRomSize, 0);

    for (auto code = 0; code < 256; ++code)
        for (auto py = 0; py < 8; ++py)
            for (auto px = 0; px < 8; ++px)
            {
                auto half = py < 4 ? 8 : 0;
                auto byte = code * 16 + half + (7 - px);
                putPixel(rom, byte, py % 4, tilePixel(code, px, py));
            }

    return rom;
}

// Sprites: 64 bytes, strips of 8 bytes for viewed rows 12-15, 0-3, 4-7 and
// 8-11 of the right half, then the same for the left half, a byte per column
// from the right.
inline Bytes makeSpriteRom()
{
    constexpr auto stripForRows = std::array<int, 4> {8, 16, 24, 0};

    auto rom = Bytes {};
    rom.resize(NamcoZ80Maze::spriteRomSize, 0);

    for (auto code = 0; code < 64; ++code)
        for (auto py = 0; py < 16; ++py)
            for (auto px = 0; px < 16; ++px)
            {
                auto column = px >= 8 ? 15 - px : 32 + 7 - px;
                auto byte = code * 64 + stripForRows[py / 4] + column;
                putPixel(rom, byte, py % 4, spritePixel(code, px, py));
            }

    return rom;
}

inline Bytes makeColourProm()
{
    auto prom = Bytes {};

    for (auto i = 0; i < NamcoZ80Maze::colourPromSize; ++i)
        prom.add(static_cast<std::uint8_t>((i * 37 + 11) & 0xFF));

    return prom;
}

// Pen colour * 4 + pixel; pixel 0 looks up colour 0 (a sprite's
// transparent pen), the others colours 1-15. The high nibble is noise the
// board ignores.
inline Bytes makeLookupProm()
{
    auto prom = Bytes {};

    for (auto i = 0; i < NamcoZ80Maze::lookupPromSize; ++i)
    {
        auto colour = i % 4 == 0 ? 0 : 1 + (i * 5 + i / 4) % 15;
        prom.add(static_cast<std::uint8_t>(colour | ((i * 3) & 0xF0)));
    }

    return prom;
}

// Eight waveforms of 32 4-bit samples, one period each: 0 a sine, 1 a
// square, 2 a rising saw, 3 a triangle, the rest mixtures. The high nibble is
// noise the board ignores.
inline Bytes makeSoundProm()
{
    constexpr auto sine = std::array<int, 32> {
        8, 9, 11, 12, 13, 14, 15, 15, 15, 15, 15, 14, 13, 12, 11, 9,
        8, 6, 4,  3,  2,  1,  0,  0,  0,  0,  0,  1,  2,  3,  4,  6};
    auto prom = Bytes {};

    for (auto wave = 0; wave < 8; ++wave)
        for (auto i = 0; i < 32; ++i)
        {
            auto square = i < 16 ? 15 : 0;
            auto saw = i / 2;
            auto triangle = i < 16 ? i : 31 - i;
            auto value = 0;

            switch (wave)
            {
                case 0:
                    value = sine[i];
                    break;
                case 1:
                    value = square;
                    break;
                case 2:
                    value = saw;
                    break;
                case 3:
                    value = triangle;
                    break;
                default:
                    value = (sine[i] + (wave * i) % 16) / 2;
                    break;
            }

            prom.add(static_cast<std::uint8_t>(value | ((i * 16 + wave) & 0xF0)));
        }

    return prom;
}

// The board's whole ROM region: a program, then the synthetic ROMs and PROMs.
inline Bytes makeRegion(const Bytes& program)
{
    auto region = Bytes {};
    region.resize(NamcoZ80Maze::regionSize, 0xFF);

    auto put = [&](const Bytes& bytes, int offset)
    {
        for (auto i = 0; i < bytes.size(); ++i)
            region[offset + i] = bytes[i];
    };

    put(program, NamcoZ80Maze::programOffset);
    put(makeTileRom(), NamcoZ80Maze::tileRomOffset);
    put(makeSpriteRom(), NamcoZ80Maze::spriteRomOffset);
    put(makeColourProm(), NamcoZ80Maze::colourPromOffset);
    put(makeLookupProm(), NamcoZ80Maze::lookupPromOffset);
    put(makeSoundProm(), NamcoZ80Maze::soundPromOffset);
    return region;
}

inline Bytes makeProgramRegion()
{
    return makeRegion(loadMazeProgram());
}

inline Bytes makeHaltRegion()
{
    return makeRegion(makeHaltProgram());
}

inline eacp::Span<const std::uint8_t> spanOf(const Bytes& bytes)
{
    return {bytes.data(), bytes.size()};
}

inline Bytes slice(const Bytes& region, int offset, int size)
{
    auto bytes = Bytes {};

    for (auto i = 0; i < size; ++i)
        bytes.add(region[offset + i]);

    return bytes;
}

// Writes a region as the board driver's ROM set: a file per chip, under the
// default file names, in `folder` (which must exist).
inline void writeRomSet(const eacp::FilePath& folder, const Bytes& region)
{
    using DriversTestSupport::writeBytes;

    auto files = Emulate::getNamcoZ80MazeDefaultFiles();

    for (auto index = 0; index < 4; ++index)
        writeBytes(folder / files.program[index],
                   slice(region, index * 0x1000, 0x1000));

    writeBytes(folder / files.tiles,
               slice(region, NamcoZ80Maze::tileRomOffset, NamcoZ80Maze::tileRomSize));
    writeBytes(
        folder / files.sprites,
        slice(region, NamcoZ80Maze::spriteRomOffset, NamcoZ80Maze::spriteRomSize));
    writeBytes(
        folder / files.colourProm,
        slice(region, NamcoZ80Maze::colourPromOffset, NamcoZ80Maze::colourPromSize));
    writeBytes(
        folder / files.lookupProm,
        slice(region, NamcoZ80Maze::lookupPromOffset, NamcoZ80Maze::lookupPromSize));
    writeBytes(
        folder / files.soundProm,
        slice(region, NamcoZ80Maze::soundPromOffset, NamcoZ80Maze::soundPromSize));
}

// A resistor network's level, 0-255, for the set bits: each bit's
// conductance over the network's total.
inline int dacLevel(int bits, std::initializer_list<double> resistors)
{
    auto total = 0.0;
    auto set = 0.0;
    auto bit = 0;

    for (auto resistor: resistors)
    {
        total += 1.0 / resistor;

        if ((bits >> bit & 1) != 0)
            set += 1.0 / resistor;

        ++bit;
    }

    return static_cast<int>(std::lround(set / total * 255.0));
}

inline Rgba expectedColour(std::uint8_t promByte)
{
    auto red = dacLevel(promByte & 7, {1000.0, 470.0, 220.0});
    auto green = dacLevel(promByte >> 3 & 7, {1000.0, 470.0, 220.0});
    auto blue = dacLevel(promByte >> 6 & 3, {470.0, 220.0});
    return {static_cast<std::uint8_t>(red),
            static_cast<std::uint8_t>(green),
            static_cast<std::uint8_t>(blue)};
}

// The video RAM offset of viewed tile (column 0-27, row 0-35), from the
// documented map: the playfield column-major from the top right, the two
// rows at each end right to left, two bytes in.
inline int viewedTileOffset(int column, int row)
{
    if (row < 2)
        return 0x3C0 + row * 32 + (29 - column);

    if (row >= 34)
        return (row - 34) * 32 + (29 - column);

    return 0x40 + (27 - column) * 32 + (row - 2);
}

// The picture the board should show, viewed, from its RAM: tiles, then the
// sprites from 7 down to 0, outside the top and bottom two rows.
struct ReferenceScreen
{
    std::uint8_t videoRam[0x400] {};
    std::uint8_t colourRam[0x400] {};

    struct SpriteRegs
    {
        int x = 0;
        int y = 0;
        int attributes = 0;
        int colour = 0;
    };

    std::array<SpriteRegs, 8> sprites {};

    Rgba colourOf(int pen) const
    {
        static const auto lookup = makeLookupProm();
        static const auto prom = makeColourProm();
        return expectedColour(prom[lookup[pen] & 0x0F]);
    }

    Rgba tileAt(int vx, int vy) const
    {
        auto offset = viewedTileOffset(vx / 8, vy / 8);
        auto code = videoRam[offset];
        auto colour = colourRam[offset] & 0x1F;
        auto pixel = tilePixel(code, vx % 8, vy % 8);
        return colourOf(colour * 4 + pixel);
    }

    eacp::Vector<Rgba> render() const
    {
        static const auto lookup = makeLookupProm();

        auto pixels = eacp::Vector<Rgba> {};
        pixels.resize(viewedWidth * viewedHeight);

        for (auto vy = 0; vy < viewedHeight; ++vy)
            for (auto vx = 0; vx < viewedWidth; ++vx)
                pixels[vy * viewedWidth + vx] = tileAt(vx, vy);

        for (auto index = 7; index >= 0; --index)
        {
            auto& sprite = sprites[index];
            auto left = 239 - sprite.x;
            auto top = 272 - sprite.y;
            auto code = sprite.attributes >> 2;
            auto mirrorX = (sprite.attributes & 1) != 0;
            auto mirrorY = (sprite.attributes & 2) != 0;

            for (auto py = 0; py < 16; ++py)
                for (auto px = 0; px < 16; ++px)
                {
                    auto vx = left + px;
                    auto vy = top + py;

                    if (vx < 0 || vx >= viewedWidth || vy < 16 || vy >= 272)
                        continue;

                    auto sx = mirrorX ? 15 - px : px;
                    auto sy = mirrorY ? 15 - py : py;
                    auto pen =
                        (sprite.colour & 0x3F) * 4 + spritePixel(code, sx, sy);

                    if ((lookup[pen] & 0x0F) == 0)
                        continue;

                    pixels[vy * viewedWidth + vx] = colourOf(pen);
                }
        }

        return pixels;
    }
};

// The machine's last picture as the player sees it.
inline Emulate::Picture viewedPicture(NamcoZ80Maze& machine)
{
    auto viewed = Emulate::Picture {};
    Emulate::rotatePicture(
        machine.getFrame().picture, machine.getInfo().rotation, viewed);
    return viewed;
}

inline int countMismatches(const Emulate::Picture& picture,
                           const eacp::Vector<Rgba>& expected)
{
    auto mismatches = 0;

    for (auto vy = 0; vy < viewedHeight; ++vy)
        for (auto vx = 0; vx < viewedWidth; ++vx)
            mismatches +=
                picture.getPixel(vx, vy) == expected[vy * viewedWidth + vx] ? 0 : 1;

    return mismatches;
}

// The test program's tile pattern: code = offset, colour = offset / 32.
inline void fillTestPattern(ReferenceScreen& screen)
{
    for (auto i = 0; i < 0x400; ++i)
    {
        screen.videoRam[i] = static_cast<std::uint8_t>(i & 0xFF);
        screen.colourRam[i] = static_cast<std::uint8_t>((i >> 5) & 0x1F);
    }
}

// Copies the machine's RAM and sprite registers into a reference.
inline ReferenceScreen captureScreen(NamcoZ80Maze& machine)
{
    auto screen = ReferenceScreen {};

    for (auto i = 0; i < 0x400; ++i)
    {
        screen.videoRam[i] = machine.getVideoRam()[i];
        screen.colourRam[i] = machine.getColourRam()[i];
    }

    for (auto n = 0; n < 8; ++n)
    {
        auto& sprite = screen.sprites[n];
        sprite.x = machine.getSpritePositions()[n * 2];
        sprite.y = machine.getSpritePositions()[n * 2 + 1];
        sprite.attributes = machine.getWorkRam()[0x3F0 + n * 2];
        sprite.colour = machine.getWorkRam()[0x3F1 + n * 2];
    }

    return screen;
}

// Writes a reference's RAM and sprites into the machine through its bus.
inline void writeScreen(NamcoZ80Maze& machine, const ReferenceScreen& screen)
{
    auto& bus = machine.getProgramSpace();

    for (auto i = 0; i < 0x400; ++i)
    {
        bus.write(0x4000 + static_cast<std::uint32_t>(i), screen.videoRam[i]);
        bus.write(0x4400 + static_cast<std::uint32_t>(i), screen.colourRam[i]);
    }

    for (auto n = 0; n < 8; ++n)
    {
        auto& sprite = screen.sprites[n];
        auto index = static_cast<std::uint32_t>(n * 2);
        bus.write(0x5060 + index, static_cast<std::uint8_t>(sprite.x));
        bus.write(0x5061 + index, static_cast<std::uint8_t>(sprite.y));
        bus.write(0x4FF0 + index, static_cast<std::uint8_t>(sprite.attributes));
        bus.write(0x4FF1 + index, static_cast<std::uint8_t>(sprite.colour));
    }
}

inline std::uint8_t readByte(NamcoZ80Maze& machine, int address)
{
    return machine.getWorkRam()[address - 0x4C00];
}

inline int readWord(NamcoZ80Maze& machine, int address)
{
    return readByte(machine, address) | readByte(machine, address + 1) << 8;
}

inline void runFrames(NamcoZ80Maze& machine, int count)
{
    for (auto i = 0; i < count; ++i)
        machine.runFrame();
}

} // namespace MazeTestSupport
