#pragma once

#include "../Common/RomLoader.h"

#include <Emulate/CPU/Z80Processor.h>
#include <Emulate/Emulate.h>

#include <array>
#include <cstdint>
#include <string>

namespace Emulate
{
struct NamcoZ80MazeOptions
{
    MIRO_REFLECT(dipSwitches, uprightCabinet, testSwitch, watchdogFrames)

    // The eight-way DIP switch bank as it reads at 5080, bit for bit.
    std::uint8_t dipSwitches = 0xFF;

    // IN1 bit 7: 1 for an upright cabinet, 0 for a cocktail table.
    bool uprightCabinet = true;

    // The service-mode switch on IN1 bit 4 (active low: on reads 0).
    bool testSwitch = false;

    // Vblanks without a watchdog write before the board resets; 0 turns the
    // watchdog off.
    int watchdogFrames = 16;
};

// The file names of a ROM set on this board, by chip: four 4K program ROMs
// (0000, 1000, 2000, 3000), the 4K tile and 4K sprite graphics ROMs, the
// 32-byte colour PROM, the 256-byte colour lookup PROM and the 256-byte sound
// waveform PROM.
struct NamcoZ80MazeRomFiles
{
    MIRO_REFLECT(program, tiles, sprites, colourProm, lookupProm, soundProm)

    std::array<std::string, 4> program;
    std::string tiles;
    std::string sprites;
    std::string colourProm;
    std::string lookupProm;
    std::string soundProm;
};

// The Namco Z80 maze board of 1980 and its licensed variants: a Z80 at 3.072
// MHz, 1K of tile codes and 1K of tile colours, 1K of work RAM ending in the
// sprite attributes, eight 16x16 hardware sprites, a 32-colour PROM behind a
// 256-entry colour lookup PROM, a 3-voice wavetable sound generator at 96 kHz,
// an IM 2 vblank interrupt whose vector is latched from an OUT, a vblank-clocked
// watchdog, two input ports and a DIP switch bank. The monitor is mounted
// sideways, turned clockwise: the board's raster is 288x224 and the player
// sees a 224x288 picture of 28x36 tiles.
//
// Nothing game-specific is built in: the caller supplies every ROM and PROM
// as one region (layout below) and the options.
//
// Memory map (A15 is not decoded, so everything repeats at 8000):
//   0000-3FFF  program ROM
//   4000-43FF  tile codes (video RAM)
//   4400-47FF  tile colours (colour RAM, low 5 bits used)
//   4C00-4FFF  work RAM; 4FF0-4FFF the sprite attributes, two bytes each:
//              code << 2 | flip bits, then the colour (low 6 bits)
//   5000 read  IN0: 0 P1 up, 1 P1 left, 2 P1 right, 3 P1 down, 4 rack test
//              (unwired, high), 5 coin 1, 6 coin 2, 7 service coin
//   5040 read  IN1: 0 P2 up, 1 P2 left, 2 P2 right, 3 P2 down, 4 the test
//              switch, 5 1P start, 6 2P start, 7 cabinet (1 upright)
//   5080 read  the DIP switches
//   (each read repeats over its 64 bytes; inputs are active low)
//   5000-5007  the latch, bit 0 of the data: 0 interrupt enable, 1 sound
//              enable, 2 unused, 3 flip screen, 4-5 the start lamps, 6 coin
//              lockout, 7 coin counter (repeats to 503F)
//   5040-505F  the sound generator's 32 nibble registers
//   5060-506F  the sprite positions, two bytes each: x then y
//   50C0-50FF  watchdog reset
//   I/O, any port: OUT sets the vector byte the board puts on the data bus
//   when the CPU acknowledges the vblank interrupt (the low byte of the IM 2
//   table address).
//
// Video, in the viewed (rotated) orientation, columns 0-27 left to right and
// rows 0-35 top to bottom:
//   rows 2-33:   0x040 + (27 - column) * 32 + (row - 2): column-major, from
//                the top-right corner down each column
//   rows 0-1:    0x3C0 + row * 32 + (29 - column)
//   rows 34-35:  0x000 + (row - 34) * 32 + (29 - column)
// The top and bottom pairs of rows are 32 bytes each, of which the first two
// and last two are off screen. getTileOffset() gives the same mapping in the
// board's own raster terms.
//
// Sprites, viewed: sprite n's top-left corner is at (239 - x, 272 - y), x
// counting from the right, y from the bottom. Flip bit 0 mirrors it left to
// right, bit 1 top to bottom. Sprite 0 is drawn over the others. Sprites never
// show in the top or bottom two tile rows (the raster's first and last 16
// columns), and wrap around the 8-bit x counter. Not modelled: the hardware's
// one-pixel lag on the lowest-numbered sprites, and the sprite position
// offsets of the flipped (cocktail) screen, which here mirrors the unflipped
// positions.
//
// Graphics ROMs, as the board reads them (each pixel 2 bits): an 8x8 tile is
// 16 bytes; bytes 0-7 hold the tile's lower four viewed rows and bytes 8-15
// its upper four, each byte one viewed column from right to left, its low
// nibble the pixels' bit 0 and high nibble their bit 1, the top row in the
// nibble's highest bit. A 16x16 sprite is 64 bytes, eight strips of 8 bytes
// laid out the same way: viewed rows 12-15, 0-3, 4-7 and 8-11 of the right
// half in bytes 0, 8, 16 and 24, and of the left half 32 bytes on.
//
// Colour: a tile pixel's pen is colour * 4 + pixel, looked up in the lookup
// PROM (low 4 bits used: the first 16 palette colours). A sprite pixel whose
// lookup is colour 0 is transparent. Palette colour i is colour PROM byte i:
// bits 0-2 red, 3-5 green (1K, 470 and 220 ohm resistors), 6-7 blue (470 and
// 220 ohm).
//
// A debugger sees the palette, both graphics ROMs and the tile layer
// (DebugViews).
class NamcoZ80Maze
    : public Machine
    , public DebugViews
{
public:
    // The ROM region the constructor takes: every ROM and PROM, in order.
    static constexpr int programSize = 0x4000;
    static constexpr int tileRomSize = 0x1000;
    static constexpr int spriteRomSize = 0x1000;
    static constexpr int colourPromSize = 32;
    static constexpr int lookupPromSize = 256;
    static constexpr int soundPromSize = 256;

    static constexpr int programOffset = 0;
    static constexpr int tileRomOffset = programOffset + programSize;
    static constexpr int spriteRomOffset = tileRomOffset + tileRomSize;
    static constexpr int colourPromOffset = spriteRomOffset + spriteRomSize;
    static constexpr int lookupPromOffset = colourPromOffset + colourPromSize;
    static constexpr int soundPromOffset = lookupPromOffset + lookupPromSize;
    static constexpr int regionSize = soundPromOffset + soundPromSize;

    static constexpr int videoRamSize = 0x400;
    static constexpr int workRamSize = 0x400;
    static constexpr int numSprites = 8;
    static constexpr int spriteAttributesOffset = 0x3F0;

    // The raster as the board makes it, before the monitor's turn.
    static constexpr int rasterWidth = 288;
    static constexpr int rasterHeight = 224;
    static constexpr int tileColumns = rasterWidth / 8;
    static constexpr int tileRows = rasterHeight / 8;
    static constexpr int spriteClipLeft = 16;
    static constexpr int spriteClipRight = rasterWidth - 16;
    static constexpr int totalLines = 264;
    static constexpr int pixelsPerLine = 384;
    static constexpr int vblankLine = rasterHeight;

    static constexpr int sampleRate = 48'000;

    static constexpr Clock masterClock = Clock::fromHz(18'432'000);
    static constexpr Clock cpuClock = Clock::fromHz(18'432'000, 6);
    static constexpr Clock pixelClock = Clock::fromHz(18'432'000, 3);
    static constexpr int pixelsPerFrame = pixelsPerLine * totalLines;
    static constexpr Clock frameRate = Clock::fromHz(6'144'000, pixelsPerFrame);
    static constexpr Clock soundStepRate = Clock::fromHz(18'432'000, 6 * 32);

    using Options = NamcoZ80MazeOptions;
    using RomFiles = NamcoZ80MazeRomFiles;

    // `region` is regionSize bytes laid out as above; a shorter one reads as
    // 0xFF past its end.
    explicit NamcoZ80Maze(eacp::Span<const std::uint8_t> region,
                          Options options = {});

    static RomLayout getRomLayout(const RomFiles& files);
    static MachineInfo makeInfo();
    static ScreenTiming getScreenTiming();

    // The video RAM offset of raster tile (column, row), 36 x 28 of them, the
    // raster's top-left first: the viewed mapping above, turned.
    static int getTileOffset(int column, int row) noexcept;

    void setOptions(const Options& newOptions) noexcept { options = newOptions; }

    Z80Processor& getCpu() noexcept { return cpu; }
    AddressSpace& getProgramSpace() noexcept { return program; }
    Ram& getVideoRam() noexcept { return videoRam; }
    Ram& getColourRam() noexcept { return colourRam; }
    Ram& getWorkRam() noexcept { return workRam; }
    Ram& getSpritePositions() noexcept { return spritePositions; }
    Wavetable& getSound() noexcept { return sound; }
    const Palette& getPalette() const noexcept { return palette; }
    const ColourLookup& getTileLookup() const noexcept { return tileLookup; }

    // The sprites as the next picture draws them, in raster coordinates.
    eacp::Vector<Sprite> getSprites();

    // The latch bits and the interrupt vector, for tests.
    bool isInterruptEnabled() const noexcept { return latches.interruptEnable; }
    bool isSoundEnabled() const noexcept { return latches.soundEnable; }
    bool isFlipped() const noexcept { return latches.flipScreen; }
    std::uint8_t getLatchBits() const noexcept;
    std::uint8_t getInterruptVector() const noexcept { return latches.vector; }
    int getWatchdogCount() const noexcept { return latches.watchdogCount; }
    std::int64_t getWatchdogResets() const noexcept
    {
        return latches.watchdogResets;
    }

    DebugViews* getDebugViews() noexcept override { return this; }
    eacp::Vector<DebugPalette> getDebugPalettes() override;
    eacp::Vector<DebugGfxSet> getDebugGfxSets() override;
    eacp::Vector<DebugTilemap> getDebugTilemaps() override;

protected:
    void renderPicture(Picture& picture) override;

private:
    // The addressable latch, the interrupt vector and the watchdog. A reset
    // (the reset button, the watchdog) clears the latch, which silences the
    // sound generator.
    struct Latches : Device
    {
        explicit Latches(Wavetable& soundToUse)
            : Device("latches")
            , sound(soundToUse)
        {
        }

        void reset() override;
        void reflect(Miro::Reflector& ref) override;

        bool interruptEnable = false;
        bool soundEnable = false;
        bool aux = false;
        bool flipScreen = false;
        bool lamp1 = false;
        bool lamp2 = false;
        bool coinLockout = false;
        bool coinCounter = false;
        std::uint8_t vector = 0xFF;
        int watchdogCount = 0;
        std::int64_t watchdogResets = 0;

        Wavetable& sound;
    };

    void loadRegion(eacp::Span<const std::uint8_t> region);
    void decodeGraphics();
    void mapMemory();

    std::uint8_t readInputs(std::uint32_t offset);
    void writeLatch(int bit, bool value);

    void onVblank();
    void checkWatchdog();
    void resetBoard();

    Bytes rom;
    Options options;
    ScreenTiming timing = getScreenTiming();

    GfxSet tiles;
    GfxSet spriteGfx;
    Palette palette;
    ColourLookup tileLookup;
    ColourLookup spriteLookup;
    Tilemap tilemap {tiles,
                     tileColumns,
                     tileRows,
                     [](int column, int row, int, int)
                     { return getTileOffset(column, row); }};
    SpriteDrawer spriteDrawer {spriteGfx};
    IndexedBitmap screen {rasterWidth, rasterHeight};
    eacp::Vector<Sprite> spriteList;

    Ram videoRam {"videoRam", videoRamSize};
    Ram colourRam {"colourRam", videoRamSize};
    Ram workRam {"workRam", workRamSize};
    Ram spritePositions {"spritePositions", numSprites * 2};
    AddressSpace program {"program", 16};
    AddressSpace io {"io", 8};
    Z80Processor cpu {"maincpu", cpuClock, program, io};
    InterruptLine irq {getScheduler(), cpu, Z80Processor::interruptLine};
    Wavetable sound {"wavetable", getScheduler(), soundStepRate, sampleRate};
    Latches latches {sound};
    Timer vblank {getScheduler(), "vblank", [this] { onVblank(); }};
};

} // namespace Emulate
