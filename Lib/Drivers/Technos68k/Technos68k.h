#pragma once

#include "../Common/RomLoader.h"

#include <Emulate/CPU/M68000Processor.h>
#include <Emulate/CPU/Z80Processor.h>
#include <Emulate/Emulate.h>

#include <array>
#include <cstdint>
#include <string>

namespace Emulate
{
struct Technos68kOptions
{
    MIRO_REFLECT(dipSwitchesA, dipSwitchesB)

    // The two eight-way DIP switch banks as the board reads them, bit for
    // bit (a switch that is off reads 1). The program inverts them into one
    // word, bank A the high byte: see readInputs().
    std::uint8_t dipSwitchesA = 0xFF;
    std::uint8_t dipSwitchesB = 0xFF;
};

// The file names of a ROM set on this board, by chip: the 68000 program as an
// even and an odd 256K chip, the Z80 sound program (64K), the 8x8 text tiles
// (128K), two 256K chips of 16x16 background tiles, eight 1M chips of sprites
// and the 512K of OKI samples.
struct Technos68kRomFiles
{
    MIRO_REFLECT(programEven, programOdd, sound, text, background, sprites, samples)

    std::string programEven;
    std::string programOdd;
    std::string sound;
    std::string text;
    std::array<std::string, 2> background;
    std::array<std::string, 8> sprites;
    std::string samples;
};

// Technos's 68000 board of 1991: a 68000 at 12 MHz (24 MHz / 2) and a Z80 at
// 3.579545 MHz driving a YM2151 and an OKI MSM6295 with two banks of samples.
//
// The CPUs, the sound, the tile layers, the sprites and the plane priority
// are emulated; raster timing is not yet. Every address
// below was found by disassembling the program ROMs with our own
// disassembler (addresses are the 68000's), by headless traces that log any
// access to unmapped space, and by dumps of the video RAM while the game
// runs.
//
// 68000 memory map:
//   000000-07FFFF  program ROM. Even bytes from the chip whose first word
//                  gives sensible reset vectors (SSP 1C3BD4, PC 000654).
//   080000-083FFF  background RAM (cleared at 1F90 as 080000 and 082000):
//                  080000-080FFF  layer 0, 32 x 32 cells of two words
//                  082000-0827FF  layer 1, 32 x 32 cells of one word
//                  (see "Video" below; the rest is never seen used)
//   0C0000-0C3FFF  text and sprite RAM:
//                  0C0000-0C1FFF  the 8x8 text layer, 64 x 32 cells of two
//                                 words (cleared at 1FFE)
//                  0C2000-0C2FFF  sprite list, 256 entries of 8 words (see
//                                 "Sprites" below)
//                  0C3000-0C3FFF  filled with FFC5FF04 at 1FD0, then unused
//   100000-10000F  video registers, words: 0 and 2 layer 0's scroll x and y,
//                  4 and 6 layer 1's; 8 = 0081 and C = 0050 at start-up
//                  (2016, meaning unknown); bit 0 of the byte at 10000B is
//                  the screen flip (DIP B bit 6, 2046)
//   140000 write   acknowledges IRQ 3 (end of the IRQ 3 handler, 0902)
//   140002 write   acknowledges IRQ 2 (end of the IRQ 2 handler, 0480)
//   14000C write   sound latch: the low byte goes to the Z80, with an NMI
//                  (the high byte is always 31, 2078)
//   140010 write   the plane priority (see "Video" below)
//   140004-14001F  other writes, kept for the video half: 06 = 00AB,
//                  12 = 00F7, 14 = 0001 at start-up; 08 is
//                  written at the start of each frame's IRQ 3 handler (0858),
//                  before the program rebuilds the sprite list: taken here as
//                  the sprite DMA, which latches the list the picture shows;
//                  16 cleared at the start of the IRQ 2 handler
//   140020-140027  inputs, four words, one per player. The low byte is the
//                  player's controls, active low: 0 right, 1 left, 2 up,
//                  3 down (0-1 are the horizontal pair, E67C), 4 and 5 the
//                  two buttons (1C44), 6 the second start (A54), 7 start
//                  (98C). The high bytes, active low too: 140020 bit 0
//                  coin 1, 1 coin 2, 2 service (IRQ 2 handler at 0434);
//                  bits 4-5 DIP A 6-7. 140022 bits 0-5 DIP A 0-5, 140024
//                  bits 0-5 DIP B 0-5, 140026 bits 0-1 DIP B 6-7 (1E2E);
//                  140026 bit 2 is the vblank, 0 inside it (the program
//                  waits for 1 then 0 before touching video, 1BBC).
//   180000-18FFFF  palette RAM: see "Video" below (184000 is cleared at
//                  reset, 29FE)
//   1C0000-1C3FFF  work RAM (stack at 1C3BD4, user stack at 1C3FD4)
//
// Video. A 320 x 240 picture of three tile layers and the sprites. The word
// at 140010 picks the order, back to front:
//   bit 2 clear  layer 1, layer 0, sprites, text (0x78: the title, the game
//                and player select screens; 0x7B: set at 76FC, A92C, B118)
//   bit 2 set    layer 0, sprites, layer 1, text (0x7C: the ring, where layer
//                1 holds the front ropes)
// The program writes 140010 from a table at 260C4 indexed by its scene
// number (1C007E), 0x78 for scene 3 and 0x7C for the others, then overrides
// it for some scenes. What bits 0-1 (0x7B) change is not known yet. The back
// layer is drawn opaque; the other layer's pen 0 is transparent.
//
// Palette RAM holds 16-colour palettes 0x80 bytes apart, of which the program
// only ever writes the first 0x20 bytes (the loops at 29CE and 2A7E write
// 8 longs, then skip 0x60), so colour c of palette p is the word at
// 180000 + p * 0x80 + c * 2: here palette entry p * 16 + c. A colour is
// xxxxBBBBGGGGRRRR (skin tones and the title's reds come out right that way,
// and no word has its top four bits set). Each layer has its own block of
// 16 palettes, set by the program at 29B6: the text at 180000, background
// layer 0 at 188000, layer 1 at 186000 and the sprites at 182000 (2A16
// loads 186000 and 188000 per arena; in a match 182000's palettes are the
// only others set, and the sprites' colours pick among them).
//
// The cells, each picking one of 16 palettes:
//   text      first word: bits 0-7 the code's low byte; second word: bits
//             0-3 the code's high bits, 4-7 the palette (both always 0 in
//             what the game shows, so tentative); pixel 0 transparent
//   layer 0   first word: bits 0-3 the palette, 6 flip x, 7 flip y; second
//             word bits 0-11 the code; pixel 0 transparent when in front
//   layer 1   bits 0-11 the code, 12-15 the palette; pixel 0 transparent
//             when in front
//
// Graphics ROMs, as drawn from their contents: the text tiles (8x8, 32
// bytes each) put a row's eight pixels in four bytes 8 apart, two pixels a
// byte with each pixel's four bits interleaved; the background tiles
// (16x16) take two planes from each half of the pair of chips, a row as two
// bytes, the right eight pixels 32 bytes after the left; the sprite tiles
// (16x16, 65536 of them) take one plane from each quarter of the eight
// chips, 32 bytes a tile: a row is a byte, the left eight pixels' sixteen
// rows first, then the right eight's.
//
// Sprites. The list is built at 2846; C552 and C968 write entries. Each
// entry, by word (only the low bytes are stored):
//   0  bits 0-7 of y, counting up from the bottom: the sprite's bottom edge
//      is spriteYBase - y
//   1  attributes: bit 0 enable (2846 clears this byte in the entries past
//      the end of the list), 1 bit 8 of y, 2 bit 8 of x (both from the
//      program's 9-bit position, C598), 3 flip y, 4 flip x (C5A8 flips it
//      with the object's facing), 5-7 the height in tiles less one
//   2  bits 0-7 of the code
//   3  bits 8-15 of the code (C5AE-C5B6)
//   4  bits 0-3 the palette (bit 7 is always set: perhaps priority)
//   5  bits 0-7 of x, the left edge
// A sprite taller than a tile is a column that grows upwards: the first
// code is its bottom tile and the codes count up towards the top. Flip y
// mirrors the column, putting the first code at the top. Positions are
// 9-bit and wrap at 512. Of two overlapping sprites, the later in the list
// shows.
//
// Interrupts, from the autovector table at 64-7C: level 2 at 0434 (coins and
// service, debounced), level 3 at 0826 (the frame: game logic, sprites,
// input), every other level at 090C (a bare RTE); level 7's vector slot holds
// code, so it is never raised. The program runs with the mask at 1 (06CC),
// later 0. Here IRQ 3 is the vblank and IRQ 2 is raised once a frame at line
// 0x78 (mid-screen, a guess); each is held until acknowledged.
//
// Z80 memory map (sound ROM disassembled the same way):
//   0000-BFFF  ROM
//   C000-C7FF  RAM (stack at C800, command ring at C500)
//   C800-C801  YM2151 address / data and status. The program polls the timer
//              flags (03E0); the chip's IRQ is wired to INT, whose handler
//              at 0038 is a bare RETI.
//   D800       OKI MSM6295 (stop-all 0x78 at start-up)
//   E000 read  the sound latch. Each 68000 write raises an NMI; the handler
//              at 0066 copies the latch into the ring at C500.
//   E800 write the OKI bank: bit 0 picks the 256K half of the sample ROM
//
// The 68000's word handlers see the board's I/O in bus order (the even
// address is the high byte).
//
// A debugger sees the palette, the three decoded graphics ROMs and the three
// layers (DebugViews).
class Technos68k
    : public Machine
    , public DebugViews
{
public:
    // The ROM region the constructor takes, in order.
    static constexpr int programSize = 0x80000;
    static constexpr int soundSize = 0x10000;
    static constexpr int samplesSize = 0x80000;
    static constexpr int textSize = 0x20000;
    static constexpr int backgroundChipSize = 0x40000;
    static constexpr int spriteChipSize = 0x100000;

    static constexpr int programOffset = 0;
    static constexpr int soundOffset = programOffset + programSize;
    static constexpr int samplesOffset = soundOffset + soundSize;
    static constexpr int textOffset = samplesOffset + samplesSize;
    static constexpr int backgroundOffset = textOffset + textSize;
    static constexpr int spritesOffset = backgroundOffset + 2 * backgroundChipSize;
    static constexpr int regionSize = spritesOffset + 8 * spriteChipSize;

    static constexpr int spriteRamSize = 0x4000;
    static constexpr int tileRamSize = 0x4000;
    static constexpr int videoRegistersSize = 0x10;
    static constexpr int paletteRamSize = 0x10000;
    static constexpr int workRamSize = 0x4000;
    static constexpr int soundRamSize = 0x800;

    // Not measured: a 6 MHz pixel clock (24 MHz / 4) and 384 x 272 clocks a
    // frame, 57.44 Hz, for a 320 x 240 picture.
    static constexpr int width = 320;
    static constexpr int height = 240;
    static constexpr int pixelsPerLine = 384;
    static constexpr int totalLines = 272;
    static constexpr int midFrameLine = 0x78;

    // The layers' maps, in cells, and the palette.
    static constexpr int textColumns = 64;
    static constexpr int textRows = 32;
    static constexpr int backgroundColumns = 32;
    static constexpr int backgroundRows = 32;
    static constexpr int background0Offset = 0x0000;
    static constexpr int background1Offset = 0x2000;

    // The sprite list in the text and sprite RAM (0C2000), and its entries.
    static constexpr int spriteListOffset = 0x2000;
    static constexpr int spriteEntrySize = 16;
    static constexpr int numSprites = 256;
    static constexpr int spriteListSize = numSprites * spriteEntrySize;
    static constexpr int spriteWrap = 512;
    static constexpr int spriteTileSize = 16;

    static constexpr int coloursPerPalette = 16;
    static constexpr int paletteStride = 0x80;
    static constexpr int numColours = paletteRamSize / paletteStride * coloursPerPalette;

    // The first palette entry of each layer's 16 palettes.
    static constexpr int textPenBase = 0x0000 / paletteStride * coloursPerPalette;
    static constexpr int background0PenBase = 0x8000 / paletteStride * coloursPerPalette;
    static constexpr int background1PenBase = 0x6000 / paletteStride * coloursPerPalette;
    static constexpr int spritePenBase = 0x2000 / paletteStride * coloursPerPalette;

    static constexpr int sampleRate = 48'000;

    static constexpr Clock cpuClock = Clock::fromHz(24'000'000, 2);
    static constexpr Clock soundClock = Clock::fromHz(3'579'545);
    static constexpr Clock okiClock = Clock::fromHz(1'056'000);
    static constexpr Clock frameRate =
        Clock::fromHz(6'000'000, pixelsPerLine * totalLines);

    using Options = Technos68kOptions;
    using RomFiles = Technos68kRomFiles;

    // `region` is regionSize bytes laid out as above; a shorter one reads as
    // 0xFF past its end.
    explicit Technos68k(eacp::Span<const std::uint8_t> region, Options options = {});

    static RomLayout getRomLayout(const RomFiles& files);
    static MachineInfo makeInfo();
    static ScreenTiming getScreenTiming();

    // A palette RAM word as a colour: xxxxBBBBGGGGRRRR.
    static Rgba toColour(std::uint16_t word) noexcept;

    // The palette entry a palette RAM byte offset sets, or -1 for the bytes
    // between palettes.
    static int getColourIndex(int offset) noexcept;

    // The cells as the layers read them: see "Video" above.
    static TileInfo getTextTile(std::uint16_t first, std::uint16_t second) noexcept;
    static TileInfo getBackground0Tile(std::uint16_t first,
                                       std::uint16_t second) noexcept;
    static TileInfo getBackground1Tile(std::uint16_t word) noexcept;

    // The control word (140000 + this) that orders the planes.
    static constexpr int priorityOffset = 0x10;

    enum class Plane
    {
        background0,
        background1,
        sprites,
        text
    };

    // The planes back to front for a value of the priority word: see "Video"
    // above. The first is drawn opaque.
    static std::array<Plane, 4> getDrawOrder(std::uint16_t priority) noexcept;

    // Appends the tiles of one sprite list entry (spriteEntrySize bytes in
    // bus order) to `sprites`, top to bottom; nothing if it is disabled.
    static void addSprites(eacp::Span<const std::uint8_t> entry,
                           eacp::Vector<Sprite>& sprites);

    static GfxLayout makeTextLayout();
    static GfxLayout makeBackgroundLayout();
    static GfxLayout makeSpriteLayout();

    void setOptions(const Options& newOptions) noexcept { options = newOptions; }

    M68000Processor& getMainCpu() noexcept { return mainCpu; }
    Z80Processor& getSoundCpu() noexcept { return soundCpu; }
    AddressSpace& getProgramSpace() noexcept { return program; }
    AddressSpace& getSoundSpace() noexcept { return soundProgram; }
    YM2151& getYM2151() noexcept { return ym2151; }
    MSM6295& getOki() noexcept { return oki; }

    Ram& getSpriteRam() noexcept { return spriteRam; }
    Ram& getTileRam() noexcept { return tileRam; }
    Ram& getVideoRegisters() noexcept { return videoRegisters; }
    Ram& getPaletteRam() noexcept { return paletteRam; }
    Ram& getWorkRam() noexcept { return workRam; }
    Ram& getSoundRam() noexcept { return soundRam; }

    // The 140000-14001F writes as last written, a word each, for the video
    // half and for tests.
    std::uint16_t getControl(int offset) const noexcept;

    std::uint8_t getSoundLatch() const noexcept { return board.soundLatch; }
    std::int64_t getSoundCommands() const noexcept { return board.soundCommands; }
    bool isMidFrameIrqRaised() const noexcept { return midFrameIrq.isRaised(); }
    bool isVblankIrqRaised() const noexcept { return vblankIrq.isRaised(); }

    const GfxSet& getTextGfx() const noexcept { return textGfx; }
    const GfxSet& getBackgroundGfx() const noexcept { return backgroundGfx; }
    const GfxSet& getSpriteGfx() const noexcept { return spriteGfx; }

    // The sprite list as the last sprite DMA (a write to 140008) latched it,
    // and the tiles it draws.
    eacp::Span<const std::uint8_t> getSpriteList() const noexcept
    {
        return {board.spriteList.data(), board.spriteList.size()};
    }
    eacp::Vector<Sprite> getSprites() const;

    // The palette as of the last picture (or updatePalette()).
    const Palette& getPalette() const noexcept { return palette; }
    void updatePalette();

    bool isFlipped() const noexcept;

    DebugViews* getDebugViews() noexcept override { return this; }
    eacp::Vector<DebugPalette> getDebugPalettes() override;
    eacp::Vector<DebugGfxSet> getDebugGfxSets() override;
    eacp::Vector<DebugTilemap> getDebugTilemaps() override;

protected:
    void renderPicture(Picture& picture) override;

private:
    // The latches between the CPUs and the board's control writes.
    struct BoardState : Device
    {
        BoardState()
            : Device("board")
        {
        }

        void reset() override;
        void reflect(Miro::Reflector& ref) override;

        std::array<std::uint16_t, 16> control {};
        std::array<std::uint8_t, spriteListSize> spriteList {};
        std::uint8_t soundLatch = 0;
        std::int64_t soundCommands = 0;
    };

    void loadRegion(eacp::Span<const std::uint8_t> region);
    void setUpVideo();
    void updateLayers();
    void mapMainCpu();
    void mapSoundCpu();

    std::uint16_t readInputs(std::uint32_t offset);
    void writeControl(std::uint32_t offset, std::uint16_t value, std::uint16_t lanes);
    void writeSoundLatch(std::uint8_t value);

    void onVblank();
    void onMidFrame();

    Bytes rom;
    Options options;
    ScreenTiming timing = getScreenTiming();

    GfxSet textGfx;
    GfxSet backgroundGfx;
    GfxSet spriteGfx;
    SpriteDrawer spriteDrawer {spriteGfx};
    eacp::Vector<Sprite> spriteTiles;
    Palette palette {numColours};
    Tilemap textLayer {textGfx, textColumns, textRows, TilemapScans::rowMajor};
    Tilemap background0 {
        backgroundGfx, backgroundColumns, backgroundRows, TilemapScans::rowMajor};
    Tilemap background1 {
        backgroundGfx, backgroundColumns, backgroundRows, TilemapScans::rowMajor};
    IndexedBitmap screen {width, height};

    Ram spriteRam {"spriteRam", spriteRamSize};
    Ram tileRam {"tileRam", tileRamSize};
    Ram videoRegisters {"videoRegisters", videoRegistersSize};
    Ram paletteRam {"paletteRam", paletteRamSize};
    Ram workRam {"workRam", workRamSize};
    Ram soundRam {"soundRam", soundRamSize};

    AddressSpace program {"maincpu", 24};
    M68000Processor mainCpu {"maincpu", cpuClock, program};
    InterruptLine midFrameIrq {getScheduler(), mainCpu, M68000Processor::interruptLine(2)};
    InterruptLine vblankIrq {getScheduler(), mainCpu, M68000Processor::interruptLine(3)};

    AddressSpace soundProgram {"audiocpu", 16};
    AddressSpace soundIo {"audioio", 8};
    Z80Processor soundCpu {"audiocpu", soundClock, soundProgram, soundIo};
    InterruptLine soundIrq {getScheduler(), soundCpu, Z80Processor::interruptLine};
    InterruptLine soundNmi {getScheduler(), soundCpu, Z80Processor::nmiLine};

    YM2151 ym2151 {"ym2151", getScheduler(), soundClock, sampleRate};
    MSM6295 oki {"oki", getScheduler(), okiClock, sampleRate, true};
    BoardState board;

    Timer vblank {getScheduler(), "vblank", [this] { onVblank(); }};
    Timer midFrame {getScheduler(), "midFrame", [this] { onMidFrame(); }};
};

} // namespace Emulate
