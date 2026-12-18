#include "Technos68k.h"

#include <algorithm>
#include <array>

namespace Emulate
{
namespace
{
constexpr auto unused = Button::count;

// Each player's control byte (the low byte of their input word), bit 0 first.
const std::array<std::array<Button, 8>, 4> playerButtons {{
    {Button::p1Right,
     Button::p1Left,
     Button::p1Up,
     Button::p1Down,
     Button::p1Button1,
     Button::p1Button2,
     Button::p1Button3,
     Button::start1},
    {Button::p2Right,
     Button::p2Left,
     Button::p2Up,
     Button::p2Down,
     Button::p2Button1,
     Button::p2Button2,
     Button::p2Button3,
     Button::start2},
    {Button::p3Right,
     Button::p3Left,
     Button::p3Up,
     Button::p3Down,
     Button::p3Button1,
     Button::p3Button2,
     Button::p3Button3,
     Button::start3},
    {Button::p4Right,
     Button::p4Left,
     Button::p4Up,
     Button::p4Down,
     Button::p4Button1,
     Button::p4Button2,
     Button::p4Button3,
     Button::start4},
}};

// The high byte of 140020: coins and service, active low; bits 4-5 are DIP
// switches, merged in by readInputs().
const std::array<Button, 8> systemButtons {
    Button::coin1, Button::coin2, Button::service, unused, unused, unused, unused, unused};

constexpr auto vblankBit = 0x04;
constexpr auto soundLatchOffset = 0x0C;
constexpr auto vblankAckOffset = 0x00;
constexpr auto midFrameAckOffset = 0x02;

eacp::Span<const std::uint8_t> part(const Bytes& rom, int offset, int size)
{
    return {rom.data() + offset, size};
}

std::uint16_t keepLanes(std::uint16_t old, std::uint16_t value, std::uint16_t lanes)
{
    return static_cast<std::uint16_t>((old & ~lanes) | (value & lanes));
}

// The 68000's word at `offset` of a RAM it maps, high byte first.
std::uint16_t readWord(const Ram& ram, int offset)
{
    return static_cast<std::uint16_t>(ram[offset] << 8 | ram[offset + 1]);
}

std::uint8_t expand4(int value)
{
    return static_cast<std::uint8_t>((value & 0x0F) * 0x11);
}

constexpr auto codeMask = 0x0FFF;
constexpr auto paletteMask = 0x0F;
constexpr auto flipXBit = 0x40;
constexpr auto flipYBit = 0x80;

constexpr auto layer0ScrollX = 0x0;
constexpr auto layer0ScrollY = 0x2;
constexpr auto layer1ScrollX = 0x4;
constexpr auto layer1ScrollY = 0x6;
constexpr auto flipRegister = 0xB;

constexpr auto spriteDmaOffset = 0x08;
constexpr auto layer1InFrontBit = 0x04;

// A sprite entry's words (the low byte of each) and attribute bits.
constexpr auto spriteYWord = 0;
constexpr auto spriteAttributesWord = 1;
constexpr auto spriteCodeWord = 2;
constexpr auto spriteColourWord = 4;
constexpr auto spriteXWord = 5;

constexpr auto spriteEnableBit = 0x01;
constexpr auto spriteYHighBit = 0x02;
constexpr auto spriteXHighBit = 0x04;
constexpr auto spriteFlipYBit = 0x08;
constexpr auto spriteFlipXBit = 0x10;
constexpr auto spriteHeightShift = 5;
constexpr auto spriteHeightMask = 0x07;
constexpr auto spriteCodeMask = 0xFFFF;
// Sprite y counts upwards: an entry's bottom edge is this many lines above y.
constexpr auto spriteYBase = 272;
} // namespace

Technos68k::Technos68k(eacp::Span<const std::uint8_t> region, Options optionsToUse)
    : Machine(makeInfo())
    , options(optionsToUse)
{
    loadRegion(region);
    setUpVideo();
    mapMainCpu();
    mapSoundCpu();

    oki.setRom(part(rom, samplesOffset, samplesSize));

    ym2151.irqChanged = [this](bool asserted) { soundIrq.set(asserted); };

    addProcessor(mainCpu);
    addProcessor(soundCpu);
    addDevice(spriteRam);
    addDevice(tileRam);
    addDevice(videoRegisters);
    addDevice(paletteRam);
    addDevice(workRam);
    addDevice(soundRam);
    addSound(ym2151);
    addSound(oki);
    addDevice(board);

    mainCpu.reset();
    soundCpu.reset();
    board.reset();

    vblank.startAt(timing.getLineStart(0, height));
    midFrame.startAt(timing.getLineStart(0, midFrameLine));
}

RomLayout Technos68k::getRomLayout(const RomFiles& files)
{
    constexpr auto programChipSize = programSize / 2;

    auto layout = RomLayout {};
    layout.regionSize = regionSize;

    layout.files.add({files.programEven, programOffset, programChipSize, {}, {}, 2, 0});
    layout.files.add({files.programOdd, programOffset, programChipSize, {}, {}, 2, 1});
    layout.files.add({files.sound, soundOffset, soundSize});
    layout.files.add({files.samples, samplesOffset, samplesSize});
    layout.files.add({files.text, textOffset, textSize});

    for (auto index = 0; index < 2; ++index)
        layout.files.add({files.background[index],
                          backgroundOffset + index * backgroundChipSize,
                          backgroundChipSize});

    // Each plane is a pair of chips, codes 0-7FFF then 8000-FFFF. 31j6 and
    // 31j7 are the third plane's pair the other way round: 31j7's data lines
    // up with 31j2, 31j4 and 31j8 (codes 8000-FFFF), 31j6's with the rest.
    constexpr auto spriteSlots = std::array {1, 0, 3, 2, 4, 5, 7, 6};

    for (auto index = 0; index < 8; ++index)
        layout.files.add({files.sprites[index],
                          spritesOffset + spriteSlots[index] * spriteChipSize,
                          spriteChipSize});

    return layout;
}

MachineInfo Technos68k::makeInfo()
{
    auto info = MachineInfo {};
    info.name = "technos68k";
    info.description = "Technos 68000 board";
    info.width = width;
    info.height = height;
    info.frameRate = frameRate;
    info.sampleRate = sampleRate;
    info.numChannels = 1;
    return info;
}

ScreenTiming Technos68k::getScreenTiming()
{
    auto screen = ScreenTiming {};
    screen.frameRate = frameRate;
    screen.totalLines = totalLines;
    screen.visibleLines = height;
    return screen;
}

std::uint16_t Technos68k::getControl(int offset) const noexcept
{
    return board.control[static_cast<size_t>((offset >> 1) & 0x0F)];
}

void Technos68k::loadRegion(eacp::Span<const std::uint8_t> region)
{
    rom.resize(regionSize, 0xFF);
    std::copy(region.begin(),
              region.begin() + std::min(region.size(), regionSize),
              rom.begin());
}

Rgba Technos68k::toColour(std::uint16_t word) noexcept
{
    return {expand4(word), expand4(word >> 4), expand4(word >> 8), 255};
}

int Technos68k::getColourIndex(int offset) noexcept
{
    auto inPalette = offset % paletteStride;

    if (inPalette >= coloursPerPalette * 2)
        return -1;

    return offset / paletteStride * coloursPerPalette + inPalette / 2;
}

TileInfo Technos68k::getTextTile(std::uint16_t first, std::uint16_t second) noexcept
{
    auto info = TileInfo {};
    info.code = (first & 0xFF) | (second & 0x0F) << 8;
    info.colour = (second >> 4) & paletteMask;
    return info;
}

TileInfo Technos68k::getBackground0Tile(std::uint16_t first,
                                        std::uint16_t second) noexcept
{
    auto info = TileInfo {};
    info.code = second & codeMask;
    info.colour = first & paletteMask;
    info.flipX = (first & flipXBit) != 0;
    info.flipY = (first & flipYBit) != 0;
    return info;
}

TileInfo Technos68k::getBackground1Tile(std::uint16_t word) noexcept
{
    auto info = TileInfo {};
    info.code = word & codeMask;
    info.colour = (word >> 12) & paletteMask;
    return info;
}

// 8x8, 32 bytes a tile. Row y is bytes y, y + 8, y + 16 and y + 24, two
// pixels each: the left one in the odd bits, each pixel's bits two apart.
GfxLayout Technos68k::makeTextLayout()
{
    auto layout = GfxLayout {};
    layout.width = 8;
    layout.height = 8;
    layout.count = textSize / 32;
    layout.planeOffsets = {0, 2, 4, 6};
    layout.xOffsets = {1, 0, 65, 64, 129, 128, 193, 192};
    layout.yOffsets = {0, 8, 16, 24, 32, 40, 48, 56};
    layout.elementIncrement = 32 * 8;
    return layout;
}

// 16x16, 64 bytes a tile in each chip: two planes from each, a row as two
// bytes (a plane each), the right eight pixels 32 bytes after the left.
GfxLayout Technos68k::makeBackgroundLayout()
{
    constexpr auto bothChips = 2 * backgroundChipSize;
    constexpr auto half = romFraction(bothChips, 1, 2);

    auto layout = GfxLayout {};
    layout.width = 16;
    layout.height = 16;
    layout.count = backgroundChipSize / 64;
    layout.planeOffsets = {half + 8, half, 8, 0};

    for (auto x = 0; x < 16; ++x)
        layout.xOffsets.add(x < 8 ? x : 256 + x - 8);

    for (auto y = 0; y < 16; ++y)
        layout.yOffsets.add(y * 16);

    layout.elementIncrement = 64 * 8;
    return layout;
}

// 16x16, 32 bytes a tile in each quarter of the eight chips, a plane each:
// a row as one byte, top row first, the right eight pixels 16 bytes after
// the left. The first quarter (31j3/31j2) holds the pen's top bit and the last
// (31j9/31j8) its bottom bit: that order gives the smoothest shading.
GfxLayout Technos68k::makeSpriteLayout()
{
    constexpr auto allChips = 8 * spriteChipSize;

    auto layout = GfxLayout {};
    layout.width = spriteTileSize;
    layout.height = spriteTileSize;
    layout.count = allChips / 4 / 32;
    layout.planeOffsets = {0,
                           romFraction(allChips, 1, 4),
                           romFraction(allChips, 2, 4),
                           romFraction(allChips, 3, 4)};

    for (auto x = 0; x < 16; ++x)
        layout.xOffsets.add(x < 8 ? x : 128 + x - 8);

    // Rows are stored top first. A column builds upwards (see addSprites), so
    // a tile's last row continues into the first row of the code before it.
    for (auto y = 0; y < 16; ++y)
        layout.yOffsets.add(y * 8);

    layout.elementIncrement = 32 * 8;
    return layout;
}

void Technos68k::addSprites(eacp::Span<const std::uint8_t> entry,
                            eacp::Vector<Sprite>& sprites)
{
    auto low = [entry](int word) { return int {entry[static_cast<size_t>(word * 2 + 1)]}; };

    auto attributes = low(spriteAttributesWord);

    if ((attributes & spriteEnableBit) == 0)
        return;

    auto x = low(spriteXWord) | ((attributes & spriteXHighBit) != 0 ? 0x100 : 0);
    auto y = low(spriteYWord) | ((attributes & spriteYHighBit) != 0 ? 0x100 : 0);
    // The game writes its 16-bit code as word 3's low byte (high half) and
    // word 2's (low half), see C5AE-C5B6. The high bytes are not stored.
    auto code = low(spriteCodeWord + 1) << 8 | low(spriteCodeWord);
    auto numTiles = ((attributes >> spriteHeightShift) & spriteHeightMask) + 1;
    auto flipY = (attributes & spriteFlipYBit) != 0;

    // A column grows upwards from its y: the first code is its bottom tile and
    // the next codes stack above it. Flip y mirrors the whole column, putting
    // the first code at the top.
    for (auto tile = 0; tile < numTiles; ++tile)
    {
        auto sprite = Sprite {};
        sprite.x = x;
        auto top = spriteYBase - y - (tile + 1) * spriteTileSize;
        sprite.y = (top + 2 * spriteWrap) % spriteWrap;
        sprite.code = (code + (flipY ? numTiles - 1 - tile : tile)) & spriteCodeMask;
        sprite.colour = low(spriteColourWord) & paletteMask;
        sprite.flipX = (attributes & spriteFlipXBit) != 0;
        sprite.flipY = flipY;
        sprites.add(sprite);
    }
}

eacp::Vector<Sprite> Technos68k::getSprites() const
{
    auto sprites = eacp::Vector<Sprite> {};

    for (auto index = 0; index < numSprites; ++index)
        addSprites({board.spriteList.data() + index * spriteEntrySize, spriteEntrySize},
                   sprites);

    return sprites;
}

void Technos68k::setUpVideo()
{
    textGfx.decode(makeTextLayout(), part(rom, textOffset, textSize));
    backgroundGfx.decode(makeBackgroundLayout(),
                         part(rom, backgroundOffset, 2 * backgroundChipSize));
    spriteGfx.decode(makeSpriteLayout(), part(rom, spritesOffset, 8 * spriteChipSize));

    spriteDrawer.setPenMapping({nullptr, spritePenBase, 0});
    spriteDrawer.setOrder(SpriteOrder::lastOnTop);
    spriteDrawer.setWrap(spriteWrap, spriteWrap);

    textLayer.setTileInfoGetter(
        [this](int index)
        { return getTextTile(readWord(tileRam, index * 4), readWord(tileRam, index * 4 + 2)); });

    background0.setTileInfoGetter(
        [this](int index)
        {
            auto offset = background0Offset + index * 4;
            return getBackground0Tile(readWord(spriteRam, offset),
                                      readWord(spriteRam, offset + 2));
        });

    background1.setTileInfoGetter(
        [this](int index)
        { return getBackground1Tile(readWord(spriteRam, background1Offset + index * 2)); });

    textLayer.setPenMapping({nullptr, textPenBase, 0});
    background0.setPenMapping({nullptr, background0PenBase, 0});
    background1.setPenMapping({nullptr, background1PenBase, 0});
}

void Technos68k::updatePalette()
{
    for (auto offset = 0; offset < paletteRamSize; offset += 2)
    {
        auto index = getColourIndex(offset);

        if (index >= 0)
            palette.setColour(index, toColour(readWord(paletteRam, offset)));
    }
}

std::array<Technos68k::Plane, 4> Technos68k::getDrawOrder(std::uint16_t priority) noexcept
{
    if ((priority & layer1InFrontBit) != 0)
        return {Plane::background0, Plane::sprites, Plane::background1, Plane::text};

    return {Plane::background1, Plane::background0, Plane::sprites, Plane::text};
}

bool Technos68k::isFlipped() const noexcept
{
    return (videoRegisters[flipRegister] & 1) != 0;
}

void Technos68k::updateLayers()
{
    auto flip = isFlipped();

    for (auto* layer: {&textLayer, &background0, &background1})
        layer->setFlip(flip, flip);

    spriteDrawer.setFlip(flip, flip);

    background0.setScrollX(readWord(videoRegisters, layer0ScrollX));
    background0.setScrollY(readWord(videoRegisters, layer0ScrollY));
    background1.setScrollX(readWord(videoRegisters, layer1ScrollX));
    background1.setScrollY(readWord(videoRegisters, layer1ScrollY));
}

void Technos68k::renderPicture(Picture& picture)
{
    updatePalette();
    updateLayers();

    spriteTiles = getSprites();

    // The back plane is always a background layer, drawn whole.
    auto order = getDrawOrder(getControl(priorityOffset));

    for (auto plane: order)
    {
        auto drawOptions = Tilemap::DrawOptions {};
        drawOptions.opaque = plane == order.front();

        switch (plane)
        {
            case Plane::background0:
                background0.draw(screen, screen.getBounds(), drawOptions);
                break;
            case Plane::background1:
                background1.draw(screen, screen.getBounds(), drawOptions);
                break;
            case Plane::sprites:
                spriteDrawer.draw(screen, spriteTiles);
                break;
            case Plane::text:
                textLayer.draw(screen);
                break;
        }
    }

    renderToPicture(screen, palette, picture);
}

eacp::Vector<DebugPalette> Technos68k::getDebugPalettes()
{
    updatePalette();
    return {{"palette RAM", &palette}};
}

// Any of the palettes can colour any set: the text's are 0-15, the sprites'
// 64-79, background layer 0's 256-271 and layer 1's 192-207.
eacp::Vector<DebugGfxSet> Technos68k::getDebugGfxSets()
{
    constexpr auto numPalettes = numColours / coloursPerPalette;

    return {{"text", &textGfx, &palette, nullptr, numPalettes},
            {"background", &backgroundGfx, &palette, nullptr, numPalettes},
            {"sprites", &spriteGfx, &palette, nullptr, numPalettes}};
}

eacp::Vector<DebugTilemap> Technos68k::getDebugTilemaps()
{
    updatePalette();
    updateLayers();

    return {{"text", &textLayer, &palette},
            {"background 0", &background0, &palette},
            {"background 1", &background1, &palette}};
}

void Technos68k::mapMainCpu()
{
    program.mapRom({0x000000, 0x07FFFF}, part(rom, programOffset, programSize));
    program.mapRam({0x080000, 0x083FFF}, spriteRam.getBytes());
    program.mapRam({0x0C0000, 0x0C3FFF}, tileRam.getBytes());
    program.mapRam({0x100000, 0x10000F}, videoRegisters.getBytes());

    // Write-only: the program's CLR.W of the acknowledge ports reads them
    // first, as a 68000 does, and gets the open bus.
    program.mapReadWrite16(
        {0x140000, 0x14001F},
        [](std::uint32_t) { return std::uint16_t {0xFFFF}; },
        [this](std::uint32_t offset, std::uint16_t value, std::uint16_t lanes)
        { writeControl(offset, value, lanes); });

    program.mapRead16({0x140020, 0x140027},
                      [this](std::uint32_t offset) { return readInputs(offset); });

    program.mapRam({0x180000, 0x18FFFF}, paletteRam.getBytes());
    program.mapRam({0x1C0000, 0x1C3FFF}, workRam.getBytes());
}

void Technos68k::mapSoundCpu()
{
    soundProgram.mapRom({0x0000, 0xBFFF}, part(rom, soundOffset, 0xC000));
    soundProgram.mapRam({0xC000, 0xC7FF}, soundRam.getBytes());

    soundProgram.mapReadWrite(
        {0xC800, 0xC801},
        [this](std::uint32_t offset) { return ym2151.read(static_cast<int>(offset)); },
        [this](std::uint32_t offset, std::uint8_t value)
        { ym2151.write(static_cast<int>(offset), value); });

    soundProgram.mapReadWrite(
        {0xD800, 0xD800},
        [this](std::uint32_t) { return oki.readStatus(); },
        [this](std::uint32_t, std::uint8_t value) { oki.write(value); });

    soundProgram.mapRead({0xE000, 0xE000},
                         [this](std::uint32_t) { return board.soundLatch; });

    soundProgram.mapWrite({0xE800, 0xE800},
                          [this](std::uint32_t, std::uint8_t value)
                          { oki.setBank(value & 1); });
}

// Four words, one per player: the controls in the low byte, and in the high
// bytes the coins, the DIP switches and the vblank. The program inverts the
// DIP bits into one word (1E2E): bank A from 140022 bits 0-5 and 140020 bits
// 4-5, bank B from 140024 bits 0-5 and 140026 bits 0-1.
std::uint16_t Technos68k::readInputs(std::uint32_t offset)
{
    auto& controls = getInputs();
    auto player = static_cast<int>(offset >> 1);
    auto low = static_cast<std::uint8_t>(~controls.pack(playerButtons[player]));
    auto dipA = options.dipSwitchesA;
    auto dipB = options.dipSwitchesB;
    auto high = 0xFF;

    switch (player)
    {
        case 0:
            high = (~controls.pack(systemButtons) & 0x0F) | ((dipA >> 2) & 0x30) | 0xC0;
            break;
        case 1:
            high = (dipA & 0x3F) | 0xC0;
            break;
        case 2:
            high = (dipB & 0x3F) | 0xC0;
            break;
        default:
        {
            auto inVblank = timing.isInVblank(getScheduler().getCurrentTime());
            high = ((dipB >> 6) & 0x03) | (inVblank ? 0 : vblankBit) | 0xF8;
            break;
        }
    }

    return static_cast<std::uint16_t>((high & 0xFF) << 8 | low);
}

void Technos68k::writeControl(std::uint32_t offset,
                              std::uint16_t value,
                              std::uint16_t lanes)
{
    auto& word = board.control[offset >> 1];
    word = keepLanes(word, value, lanes);

    switch (offset)
    {
        case vblankAckOffset:
            vblankIrq.clear();
            break;
        case midFrameAckOffset:
            midFrameIrq.clear();
            break;
        case spriteDmaOffset:
            std::copy_n(tileRam.getBytes().data() + spriteListOffset,
                        spriteListSize,
                        board.spriteList.begin());
            break;
        case soundLatchOffset:
            if ((lanes & ByteLanes::lower) != 0)
                writeSoundLatch(static_cast<std::uint8_t>(value));
            break;
        default:
            break;
    }
}

// The Z80 must see the command at the time the 68000 wrote it, so the latch
// and its NMI wait for the Z80 to catch up.
void Technos68k::writeSoundLatch(std::uint8_t value)
{
    getScheduler().synchronize(
        [this, value]
        {
            board.soundLatch = value;
            ++board.soundCommands;
            soundNmi.raise();
            soundNmi.clear();
        });
}

void Technos68k::onVblank()
{
    vblankIrq.raise();

    auto currentFrame = timing.getFrameAt(getScheduler().getCurrentTime());
    vblank.startAt(timing.getLineStart(currentFrame + 1, height));
}

void Technos68k::onMidFrame()
{
    midFrameIrq.raise();

    auto currentFrame = timing.getFrameAt(getScheduler().getCurrentTime());
    midFrame.startAt(timing.getLineStart(currentFrame + 1, midFrameLine));
}

void Technos68k::BoardState::reset()
{
    control.fill(0);
    spriteList.fill(0);
    soundLatch = 0;
}

void Technos68k::BoardState::reflect(Miro::Reflector& ref)
{
    MIRO_FIELDS(ref, control, spriteList, soundLatch, soundCommands)
}

} // namespace Emulate
