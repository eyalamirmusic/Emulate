// Technos68k's CPU and sound half on homebrew programs, hand-assembled below:
// the 68000 memory map and the four input words with the DIP switches merged
// in, both interrupt levels and their acknowledge ports, the sound latch
// reaching the Z80 through its NMI, the OKI bank register and the YM2151
// status, and the board's ROM layout with the program interleaved; and the
// sprites: entry parsing, columns, flips, wrapping, the code groups, the list
// latch and its save state; and the plane priority. No commercial ROM is
// needed.

#include <Drivers/Drivers.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace Technos68kTests
{
using namespace nano;
using Emulate::Button;
using Emulate::Technos68k;

namespace
{
constexpr std::uint32_t mainStart = 0x400;
constexpr std::uint32_t level2Handler = 0x500;
constexpr std::uint32_t level3Handler = 0x540;

struct Region
{
    Region() { bytes.resize(Technos68k::soundOffset + Technos68k::soundSize, 0xFF); }

    void putLong(std::uint32_t address, std::uint32_t value)
    {
        putWords(address, {static_cast<std::uint16_t>(value >> 16),
                           static_cast<std::uint16_t>(value)});
    }

    // 68000 words, big-endian, from `address` of the program.
    void putWords(std::uint32_t address, std::initializer_list<std::uint16_t> words)
    {
        for (auto word: words)
        {
            bytes[static_cast<int>(address)] = static_cast<std::uint8_t>(word >> 8);
            bytes[static_cast<int>(address) + 1] = static_cast<std::uint8_t>(word);
            address += 2;
        }
    }

    // Z80 bytes, from `address` of the sound program.
    void putSoundBytes(std::uint32_t address, std::initializer_list<std::uint8_t> values)
    {
        for (auto value: values)
            bytes[Technos68k::soundOffset + static_cast<int>(address++)] = value;
    }

    eacp::Span<const std::uint8_t> span() const
    {
        return {bytes.data(), bytes.size()};
    }

    Emulate::Bytes bytes;
};

// The 68000 side: vectors, a main program that stores to each RAM region,
// copies the four input words to work RAM, sends 55 to the sound latch and
// loops; the level 2 and 3 handlers count into work RAM and acknowledge.
Region makeRegion()
{
    auto region = Region {};
    region.putLong(0x000, 0x1C3000);
    region.putLong(0x004, mainStart);
    region.putLong(0x068, level2Handler);
    region.putLong(0x06C, level3Handler);

    region.putWords(mainStart,
                    {0x46FC, 0x2000,                         // MOVE #$2000,SR
                     0x33FC, 0x1234, 0x001C, 0x0000,         // MOVE.W #$1234,$1C0000
                     0x33FC, 0x5678, 0x0018, 0x0000,         // MOVE.W #$5678,$180000
                     0x33FC, 0x9ABC, 0x000C, 0x2000,         // MOVE.W #$9ABC,$0C2000
                     0x33FC, 0xDEF0, 0x0008, 0x0000,         // MOVE.W #$DEF0,$080000
                     0x33FC, 0x0081, 0x0010, 0x0008,         // MOVE.W #$0081,$100008
                     0x33F9, 0x0014, 0x0020, 0x001C, 0x0010, // MOVE.W $140020,$1C0010
                     0x33F9, 0x0014, 0x0022, 0x001C, 0x0012, // MOVE.W $140022,$1C0012
                     0x33F9, 0x0014, 0x0024, 0x001C, 0x0014, // MOVE.W $140024,$1C0014
                     0x33F9, 0x0014, 0x0026, 0x001C, 0x0016, // MOVE.W $140026,$1C0016
                     0x33FC, 0x3155, 0x0014, 0x000C,         // MOVE.W #$3155,$14000C
                     0x60FE});                               // BRA.S *

    region.putWords(level2Handler,
                    {0x5279, 0x001C, 0x0030, // ADDQ.W #1,$1C0030
                     0x4279, 0x0014, 0x0002, // CLR.W $140002
                     0x4E73});               // RTE

    region.putWords(level3Handler,
                    {0x5279, 0x001C, 0x0032, // ADDQ.W #1,$1C0032
                     0x4279, 0x0014, 0x0000, // CLR.W $140000
                     0x4E73});               // RTE

    // The Z80: selects OKI bank 1, stores the YM2151 status at C010 and
    // waits; its NMI handler stores the latch at C000 and counts at C001.
    region.putSoundBytes(0x0000,
                         {0xF3,             // DI
                          0x31, 0x00, 0xC8, // LD SP,C800h
                          0x3E, 0x01,       // LD A,1
                          0x32, 0x00, 0xE8, // LD (E800h),A
                          0x3A, 0x01, 0xC8, // LD A,(C801h)
                          0x32, 0x10, 0xC0, // LD (C010h),A
                          0x18, 0xFE});     // JR $
    region.putSoundBytes(0x0066,
                         {0xF5,             // PUSH AF
                          0x3A, 0x00, 0xE0, // LD A,(E000h)
                          0x32, 0x00, 0xC0, // LD (C000h),A
                          0x3A, 0x01, 0xC0, // LD A,(C001h)
                          0x3C,             // INC A
                          0x32, 0x01, 0xC0, // LD (C001h),A
                          0xF1,             // POP AF
                          0xED, 0x45});     // RETN
    return region;
}

std::uint16_t wordAt(Emulate::Ram& ram, int offset)
{
    return static_cast<std::uint16_t>(ram[offset] << 8 | ram[offset + 1]);
}

auto tInfo = test("Technos68k/describesTheBoard") = []
{
    auto region = makeRegion();
    auto machine = Technos68k {region.span()};
    auto& info = machine.getInfo();

    check(info.width == 320);
    check(info.height == 240);
    check(machine.getMainCpu().getClock().toHz() == 12'000'000.0);
    check(machine.getSoundCpu().getClock().toHz() == 3'579'545.0);
    check(info.frameRate.toHz() > 57.4 && info.frameRate.toHz() < 57.5);
};

auto tMap = test("Technos68k/mainProgramReachesEveryRegion") = []
{
    auto region = makeRegion();
    auto machine = Technos68k {region.span()};
    machine.runFrame();

    check(wordAt(machine.getWorkRam(), 0) == 0x1234);
    check(wordAt(machine.getPaletteRam(), 0) == 0x5678);
    check(wordAt(machine.getTileRam(), 0x2000) == 0x9ABC);
    check(wordAt(machine.getSpriteRam(), 0) == 0xDEF0);
    check(wordAt(machine.getVideoRegisters(), 8) == 0x0081);
    check(machine.getControl(0x0C) == 0x3155);
};

auto tInputs = test("Technos68k/inputWordsMergeControlsCoinsAndDipSwitches") = []
{
    auto region = makeRegion();
    auto options = Technos68k::Options {};
    options.dipSwitchesA = 0xA5;
    options.dipSwitchesB = 0x5A;
    auto machine = Technos68k {region.span(), options};

    auto& inputs = machine.getInputs();
    inputs.set(Button::p1Right, true);
    inputs.set(Button::p1Button1, true);
    inputs.set(Button::start1, true);
    inputs.set(Button::coin1, true);
    inputs.set(Button::p4Down, true);
    machine.runFrame();

    auto& ram = machine.getWorkRam();

    // P1: controls ~0x91; coins ~1, DIP A bits 6-7 (10) at bits 4-5.
    check(wordAt(ram, 0x10) == 0xEE6E);
    // P2: DIP A bits 0-5.
    check(wordAt(ram, 0x12) == 0xE5FF);
    // P3: DIP B bits 0-5.
    check(wordAt(ram, 0x14) == 0xDAFF);
    // P4: down; DIP B bits 6-7 (01), and bit 2 high outside the vblank.
    check(wordAt(ram, 0x16) == 0xFDF7);
};

auto tInterrupts = test("Technos68k/bothInterruptsComeOnceAFrameUntilAcknowledged") = []
{
    auto region = makeRegion();
    auto machine = Technos68k {region.span()};

    for (auto frame = 0; frame < 5; ++frame)
        machine.runFrame();

    auto& ram = machine.getWorkRam();
    auto midFrames = wordAt(ram, 0x30);
    auto vblanks = wordAt(ram, 0x32);

    check(midFrames == 5);
    check(vblanks == 5);
    check(!machine.isMidFrameIrqRaised());
    check(!machine.isVblankIrqRaised());
};

auto tUnacknowledged = test("Technos68k/anUnacknowledgedVblankStaysRaised") = []
{
    auto region = makeRegion();
    region.putWords(level3Handler, {0x4E73}); // RTE, no acknowledge
    region.putWords(mainStart, {0x46FC, 0x2700, 0x60FE}); // masked, loop
    auto machine = Technos68k {region.span()};

    machine.runFrame();
    check(machine.isVblankIrqRaised());
    check(machine.isMidFrameIrqRaised());
};

auto tLatch = test("Technos68k/soundLatchReachesTheZ80ThroughItsNmi") = []
{
    auto region = makeRegion();
    auto machine = Technos68k {region.span()};
    machine.runFrame();

    auto& soundRam = machine.getSoundRam();
    check(machine.getSoundCommands() == 1);
    check(machine.getSoundLatch() == 0x55);
    check(soundRam[0x000] == 0x55);
    check(soundRam[0x001] == 1);
};

auto tSoundMap = test("Technos68k/z80SelectsTheOkiBankAndReadsTheYmStatus") = []
{
    auto region = makeRegion();
    auto machine = Technos68k {region.span()};

    check(machine.getOki().getBank() == 0);
    machine.runFrame();

    check(machine.getOki().getBank() == 1);
    check(machine.getSoundRam()[0x010] == 0x00);
};

auto tLayout = test("Technos68k/romLayoutInterleavesTheProgramPair") = []
{
    auto driver = Emulate::makeTechnos68kDriver();
    auto& files = driver.roms.files;

    check(driver.board == "technos68k");
    check(files.size() == 15);
    check(files[0].stride == 2 && files[0].lane == 0);
    check(files[1].stride == 2 && files[1].lane == 1);
    check(files[0].size == 0x40000);
    check(driver.roms.regionSize == Technos68k::regionSize);

    for (auto& file: files)
        check(file.crc32.has_value());
};

auto tColours = test("Technos68k/paletteWordsAreFourBitsOfBlueGreenAndRed") = []
{
    check(Technos68k::toColour(0x000F) == Emulate::Rgba {255, 0, 0, 255});
    check(Technos68k::toColour(0x00F0) == Emulate::Rgba {0, 255, 0, 255});
    check(Technos68k::toColour(0x0F00) == Emulate::Rgba {0, 0, 255, 255});
    check(Technos68k::toColour(0xF123) == Emulate::Rgba {0x33, 0x22, 0x11, 255});

    check(Technos68k::getColourIndex(0x0000) == 0);
    check(Technos68k::getColourIndex(0x001E) == 15);
    check(Technos68k::getColourIndex(0x0020) == -1);
    check(Technos68k::getColourIndex(0x0080) == 16);
    check(Technos68k::getColourIndex(0x8002) == Technos68k::background0PenBase + 1);
    check(Technos68k::getColourIndex(0x6000) == Technos68k::background1PenBase);
};

auto tPalette = test("Technos68k/paletteRamBecomesThePalette") = []
{
    auto region = makeRegion();
    auto machine = Technos68k {region.span()};
    auto& ram = machine.getPaletteRam();

    ram[0x2002] = 0x0A;
    ram[0x2003] = 0x50;
    ram[0x2022] = 0x0F;
    machine.updatePalette();

    auto& palette = machine.getPalette();
    check(palette.getSize() == Technos68k::numColours);
    check(palette.getColour(Technos68k::spritePenBase + 1)
          == Emulate::Rgba {0x00, 0x55, 0xAA, 255});
    check(palette.getColour(Technos68k::spritePenBase + 2)
          == Emulate::Rgba {0, 0, 0, 255});
};

auto tTiles = test("Technos68k/graphicsRomsDecodeToTheirLayouts") = []
{
    auto bytes = Emulate::Bytes {};
    bytes.resize(Technos68k::regionSize, 0);

    // Text tile 1, row 0: both pixels of byte 0 (left pixel all four bits),
    // the left pixel's top bit of byte 8.
    constexpr auto text = Technos68k::textOffset + 32;
    bytes[text] = 0x55;
    bytes[text + 8] = 0x40;
    bytes[text + 3] = 0x80;

    // Background tile 2, row 1: the low plane's leftmost bit in the first
    // chip, the second plane's rightmost bit of the left half in the second
    // chip, and the right half's plane 1 of the first chip.
    constexpr auto background = Technos68k::backgroundOffset + 2 * 64 + 2;
    constexpr auto secondChip = Technos68k::backgroundChipSize;
    bytes[background] = 0x80;
    bytes[background + secondChip] = 0x01;
    bytes[background + 32 + 1] = 0x80;

    auto machine = Technos68k {{bytes.data(), bytes.size()}};
    auto& textGfx = machine.getTextGfx();
    auto& backgroundGfx = machine.getBackgroundGfx();

    check(textGfx.getCount() == 4096 && textGfx.getWidth() == 8);
    check(textGfx.getPixel(1, 0, 0) == 15);
    check(textGfx.getPixel(1, 1, 0) == 0);
    check(textGfx.getPixel(1, 2, 0) == 8);
    check(textGfx.getPixel(1, 1, 3) == 8);

    check(backgroundGfx.getCount() == 4096 && backgroundGfx.getWidth() == 16);
    check(backgroundGfx.getPixel(2, 0, 1) == 1);
    check(backgroundGfx.getPixel(2, 7, 1) == 4);
    check(backgroundGfx.getPixel(2, 8, 1) == 2);
    check(backgroundGfx.getPixel(2, 0, 0) == 0);
};

auto tCells = test("Technos68k/layerCellsGiveCodeColourAndFlips") = []
{
    auto text = Technos68k::getTextTile(0x0047, 0x0035);
    check(text.code == 0x547 && text.colour == 3);

    auto layer0 = Technos68k::getBackground0Tile(0x00C5, 0x19C8);
    check(layer0.code == 0x9C8 && layer0.colour == 5);
    check(layer0.flipX && layer0.flipY);

    auto plain = Technos68k::getBackground0Tile(0x000C, 0x0807);
    check(!plain.flipX && !plain.flipY && plain.colour == 12);

    auto layer1 = Technos68k::getBackground1Tile(0xF8C7);
    check(layer1.code == 0x8C7 && layer1.colour == 15);
};

// A sprite list entry in bus order, eight words with the given low bytes and
// junk in every high byte, which the board does not store.
struct SpriteEntry
{
    std::uint8_t y = 0;
    std::uint8_t attributes = 0;
    std::uint16_t code = 0;
    std::uint8_t colour = 0;
    std::uint8_t x = 0;

    std::array<std::uint8_t, Technos68k::spriteEntrySize> bytes() const
    {
        auto lows = std::array<std::uint8_t, 8> {y,
                                                 attributes,
                                                 static_cast<std::uint8_t>(code),
                                                 static_cast<std::uint8_t>(code >> 8),
                                                 colour,
                                                 x,
                                                 0,
                                                 0};
        auto result = std::array<std::uint8_t, Technos68k::spriteEntrySize> {};

        for (auto word = 0; word < 8; ++word)
        {
            result[static_cast<size_t>(word * 2)] = 0xFF;
            result[static_cast<size_t>(word * 2 + 1)] = lows[static_cast<size_t>(word)];
        }

        return result;
    }

    eacp::Vector<Emulate::Sprite> expand() const
    {
        auto entry = bytes();
        auto sprites = eacp::Vector<Emulate::Sprite> {};
        Technos68k::addSprites({entry.data(), entry.size()}, sprites);
        return sprites;
    }
};

auto tSpriteEntry = test("Technos68k/spriteEntryTakesTheLowBytesAndTheNinthBits") = []
{
    // Enabled, y8, x8, flip x; one tile. The high bytes are all FF.
    auto entry = SpriteEntry {0x34, 0x17, 0x1278, 0xF5, 0x56};
    auto sprites = entry.expand();

    check(sprites.size() == 1);
    auto& sprite = sprites[0];
    check(sprite.x == 0x156);
    // 272 - 0x134 - 16 = -52, wrapped at 512.
    check(sprite.y == 460);
    check(sprite.code == 0x1278);
    check(sprite.colour == 5);
    check(sprite.flipX && !sprite.flipY);

    // Without the ninth bits, x and y are the low bytes alone.
    entry.attributes = 0x01;
    sprites = entry.expand();
    check(sprites.size() == 1);
    check(sprites[0].x == 0x56);
    check(sprites[0].y == 272 - 0x34 - 16);
    check(!sprites[0].flipX);

    // Bit 0 clear: nothing, whatever the rest says.
    entry.attributes = 0xFE;
    check(entry.expand().empty());
};

auto tSpriteColumn = test("Technos68k/spriteColumnsGrowUpwardsWithTheNextCodes") = []
{
    // Three tiles (bits 5-7 = 2), bottom at 272 - 32.
    auto sprites = SpriteEntry {0x20, 0x41, 0x0100, 0x03, 0x40}.expand();

    check(sprites.size() == 3);

    for (auto tile = 0; tile < 3; ++tile)
    {
        auto& sprite = sprites[tile];
        check(sprite.code == 0x0100 + tile);
        check(sprite.y == 272 - 0x20 - (tile + 1) * 16);
        check(sprite.x == 0x40 && sprite.colour == 3);
        check(!sprite.flipY);
    }

    // Eight tiles, the most bits 5-7 give.
    check(SpriteEntry {0x20, 0xE1, 0x0100, 0, 0}.expand().size() == 8);
};

auto tSpriteFlipY = test("Technos68k/spriteFlipYReversesTheColumn") = []
{
    auto plain = SpriteEntry {0x20, 0x41, 0x0100, 0, 0x40}.expand();
    auto flipped = SpriteEntry {0x20, 0x49, 0x0100, 0, 0x40}.expand();

    check(flipped.size() == 3);

    for (auto tile = 0; tile < 3; ++tile)
    {
        check(flipped[tile].y == plain[tile].y);
        check(flipped[tile].code == 0x0102 - tile);
        check(flipped[tile].flipY);
    }
};

auto tSpriteWrap = test("Technos68k/spritePositionsAndCodesWrap") = []
{
    // y 264 (0x108): the bottom tile's top at -8, the next at -24.
    auto sprites = SpriteEntry {0x08, 0x23, 0xFFFF, 0, 0}.expand();

    check(sprites.size() == 2);
    check(sprites[0].y == 504);
    check(sprites[1].y == 488);

    // The codes are 16-bit and wrap from FFFF to 0.
    check(sprites[0].code == 0xFFFF);
    check(sprites[1].code == 0x0000);

    // y 511, the largest: the top at 272 - 511 - 16 = -255, so 257.
    auto bottom = SpriteEntry {0xFF, 0x03, 0, 0, 0}.expand();
    check(bottom.size() == 1);
    check(bottom[0].y == 272 - 511 - 16 + 512);
};

const Emulate::RomFile* findFile(const Emulate::RomLayout& roms, std::string_view name)
{
    for (auto& file: roms.files)
        if (file.name.starts_with(name))
            return &file;

    return nullptr;
}

auto tSpriteGroups = test("Technos68k/spriteCodeBit15PicksTheChipOfEachPair") = []
{
    auto driver = Emulate::makeTechnos68kDriver();
    constexpr auto low = Technos68k::spritesOffset;
    constexpr auto chip = Technos68k::spriteChipSize;

    // Codes 0-7FFF in 31j3/j5/j6/j9, 8000-FFFF in 31j2/j4/j7/j8, a plane per
    // pair, the pen's top bit first.
    auto expected = std::initializer_list<std::pair<std::string_view, int>> {
        {"31j3", low},
        {"31j2", low + chip},
        {"31j5", low + 2 * chip},
        {"31j4", low + 3 * chip},
        {"31j6", low + 4 * chip},
        {"31j7", low + 5 * chip},
        {"31j9", low + 6 * chip},
        {"31j8", low + 7 * chip}};

    for (auto& [name, offset]: expected)
    {
        auto* file = findFile(driver.roms, name);
        check(file != nullptr);

        if (file != nullptr)
            check(file->offset == offset && file->size == chip);
    }

    // Code 8001's first row, left pixel: the top bit from the second chip of
    // the first pair, the bottom bit from the second chip of the last.
    auto bytes = Emulate::Bytes {};
    bytes.resize(Technos68k::regionSize, 0);
    constexpr auto tile = 0x0001 * 32;
    bytes[low + chip + tile] = 0x80;
    bytes[low + 7 * chip + tile] = 0x80;
    // Code 0001: the third plane only, the right half's top row.
    bytes[low + 4 * chip + tile + 16] = 0x80;

    auto machine = Technos68k {{bytes.data(), bytes.size()}};
    auto& gfx = machine.getSpriteGfx();

    check(gfx.getCount() == 0x10000 && gfx.getWidth() == 16);
    check(gfx.getPixel(0x8001, 0, 0) == 9);
    check(gfx.getPixel(0x0001, 0, 0) == 0);
    check(gfx.getPixel(0x0001, 8, 0) == 2);
    check(gfx.getPixel(0x8001, 8, 0) == 0);
};

// A main program that builds one sprite entry at 0C2000, latches the list
// with a write to 140008 and loops.
Region makeSpriteRegion()
{
    auto region = makeRegion();
    region.putWords(mainStart,
                    {0x46FC, 0x2700,                 // MOVE #$2700,SR
                     0x33FC, 0x0020, 0x000C, 0x2000, // MOVE.W #$0020,$0C2000
                     0x33FC, 0x0001, 0x000C, 0x2002, // MOVE.W #$0001,$0C2002
                     0x33FC, 0x0034, 0x000C, 0x2004, // MOVE.W #$0034,$0C2004
                     0x33FC, 0x0012, 0x000C, 0x2006, // MOVE.W #$0012,$0C2006
                     0x33FC, 0x0007, 0x000C, 0x2008, // MOVE.W #$0007,$0C2008
                     0x33FC, 0x0040, 0x000C, 0x200A, // MOVE.W #$0040,$0C200A
                     0x4279, 0x0014, 0x0008,         // CLR.W $140008
                     0x60FE});                       // BRA.S *
    return region;
}

auto tSpriteLatch = test("Technos68k/spriteListChangesOnlyOnTheDmaWrite") = []
{
    auto region = makeSpriteRegion();
    auto machine = Technos68k {region.span()};

    check(machine.getSprites().empty());
    machine.runFrame();

    auto sprites = machine.getSprites();
    check(sprites.size() == 1);
    check(sprites[0].code == 0x1234 && sprites[0].colour == 7);
    check(sprites[0].x == 0x40 && sprites[0].y == 272 - 0x20 - 16);

    // The program writes no more: RAM changes stay off the screen.
    auto& tileRam = machine.getTileRam();
    tileRam[Technos68k::spriteListOffset + 11] = 0x80;
    tileRam[Technos68k::spriteListOffset + 3] = 0x00;
    machine.runFrame();

    check(machine.getSpriteList()[11] == 0x40);
    check(machine.getSprites().size() == 1);
    check(machine.getSprites()[0].x == 0x40);
};

auto tSpriteState = test("Technos68k/saveStatesKeepTheLatchedSpriteList") = []
{
    auto region = makeSpriteRegion();
    auto machine = Technos68k {region.span()};
    machine.runFrame();

    // RAM now differs from the latched list.
    auto& tileRam = machine.getTileRam();
    tileRam[Technos68k::spriteListOffset + 11] = 0x80;
    auto state = machine.saveState();

    auto restored = Technos68k {region.span()};
    check(restored.getSprites().empty());
    check(restored.loadState(state));

    auto list = machine.getSpriteList();
    auto restoredList = restored.getSpriteList();
    check(restoredList.size() == list.size());

    for (auto index = 0; index < list.size(); ++index)
        check(restoredList[index] == list[index]);

    check(restored.getSprites().size() == 1);
    check(restored.getSprites()[0].x == 0x40);
    check(restored.getTileRam()[Technos68k::spriteListOffset + 11] == 0x80);
};

auto tPriority = test("Technos68k/priorityBit2PutsLayer1InFrontOfTheSprites") = []
{
    using Plane = Technos68k::Plane;

    // 0x78 (the select screens): layer 0 over layer 1, sprites over both.
    auto select = std::array {Plane::background1, Plane::background0, Plane::sprites, Plane::text};
    // 0x7C (the ring): layer 1's front ropes over the sprites.
    auto ring = std::array {Plane::background0, Plane::sprites, Plane::background1, Plane::text};

    check(Technos68k::getDrawOrder(0x78) == select);
    check(Technos68k::getDrawOrder(0x7B) == select);
    check(Technos68k::getDrawOrder(0x7C) == ring);
    check(Technos68k::getDrawOrder(0x04) == ring);
};
} // namespace
} // namespace Technos68kTests
