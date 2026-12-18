#include "NamcoZ80Maze.h"

#include <algorithm>
#include <array>

namespace Emulate
{
namespace
{
constexpr auto unused = Button::count;
constexpr auto romMirror = std::uint32_t {0x8000};
constexpr auto tileColourMask = 0x1F;
constexpr auto spriteColourMask = 0x3F;
constexpr auto lookupMask = 0x0F;
constexpr auto spriteXOrigin = 272;
constexpr auto spriteYOrigin = 31;
constexpr auto spriteWrap = 256;

const std::array<Button, 8> in0Buttons {Button::p1Up,
                                        Button::p1Left,
                                        Button::p1Right,
                                        Button::p1Down,
                                        unused,
                                        Button::coin1,
                                        Button::coin2,
                                        Button::service};

const std::array<Button, 8> in1Buttons {Button::p2Up,
                                        Button::p2Left,
                                        Button::p2Right,
                                        Button::p2Down,
                                        unused,
                                        Button::start1,
                                        Button::start2,
                                        unused};

// The board's graphics ROMs hold square elements of 2-bit pixels in strips of
// 8 bytes. In the raster's own orientation (the monitor turns it), a byte is
// one raster line of 4 pixels: its high nibble the pixels' bit 1, its low
// nibble bit 0, raster x 0 of the four in the nibble's top bit. Each group of
// four pixels across has its own strip, the strip of the last group first;
// the lines of an element's lower 8 follow those of its upper 8 one set of
// strips later.
GfxLayout makeStripLayout(int size, int count)
{
    auto groups = size / 4;
    auto stripBits = 8 * 8;

    auto layout = GfxLayout {};
    layout.width = size;
    layout.height = size;
    layout.count = count;
    layout.planeOffsets = {0, 4};
    layout.elementIncrement = size * size * 2;

    for (auto x = 0; x < size; ++x)
    {
        auto strip = (x / 4 + 1) % groups;
        layout.xOffsets.add(strip * stripBits + x % 4);
    }

    for (auto y = 0; y < size; ++y)
        layout.yOffsets.add((y / 8) * groups * stripBits + (y % 8) * 8);

    return layout;
}

ColourPromLayout makeColourLayout()
{
    auto threeBits = std::array<double, 3> {1000.0, 470.0, 220.0};
    auto twoBits = std::array<double, 2> {470.0, 220.0};

    auto layout = ColourPromLayout {};
    layout.red = {0, {0, 1, 2}, ResistorDac {threeBits}};
    layout.green = {0, {3, 4, 5}, ResistorDac {threeBits}};
    layout.blue = {0, {6, 7}, ResistorDac {twoBits}};
    layout.scaling = DacScaling::perChannel;
    return layout;
}

eacp::Span<const std::uint8_t> part(const Bytes& rom, int offset, int size)
{
    return {rom.data() + offset, size};
}
} // namespace

NamcoZ80Maze::NamcoZ80Maze(eacp::Span<const std::uint8_t> region,
                           Options optionsToUse)
    : Machine(makeInfo())
    , options(optionsToUse)
{
    loadRegion(region);
    decodeGraphics();
    mapMemory();

    addProcessor(cpu);
    addDevice(videoRam);
    addDevice(colourRam);
    addDevice(workRam);
    addDevice(spritePositions);
    addSound(sound);
    addDevice(latches);

    cpu.reset();
    latches.reset();
    vblank.startAt(timing.getLineStart(0, vblankLine));
}

RomLayout NamcoZ80Maze::getRomLayout(const RomFiles& files)
{
    constexpr auto chipSize = programSize / 4;

    auto layout = RomLayout {};
    layout.regionSize = regionSize;

    for (auto index = 0; index < 4; ++index)
        layout.files.add({files.program[index], index * chipSize, chipSize});

    layout.files.add({files.tiles, tileRomOffset, tileRomSize});
    layout.files.add({files.sprites, spriteRomOffset, spriteRomSize});
    layout.files.add({files.colourProm, colourPromOffset, colourPromSize});
    layout.files.add({files.lookupProm, lookupPromOffset, lookupPromSize});
    layout.files.add({files.soundProm, soundPromOffset, soundPromSize});
    return layout;
}

MachineInfo NamcoZ80Maze::makeInfo()
{
    auto info = MachineInfo {};
    info.name = "namcoz80maze";
    info.description = "Namco Z80 maze board";
    info.width = rasterWidth;
    info.height = rasterHeight;
    info.frameRate = frameRate;
    info.sampleRate = sampleRate;
    info.numChannels = 1;
    info.rotation = Rotation::clockwise90;
    return info;
}

ScreenTiming NamcoZ80Maze::getScreenTiming()
{
    auto screen = ScreenTiming {};
    screen.frameRate = frameRate;
    screen.totalLines = totalLines;
    screen.visibleLines = rasterHeight;
    return screen;
}

// The raster's first and last two tile columns are the viewed screen's top
// and bottom two rows: 32-byte runs down the raster, 2 bytes in. The 32
// columns between are the viewed playfield, a 32-byte run per raster row.
int NamcoZ80Maze::getTileOffset(int column, int row) noexcept
{
    constexpr auto sideRun = 32;
    constexpr auto hiddenTiles = 2;
    constexpr auto playfieldStart = 0x040;
    constexpr auto topRowsStart = 0x3C0;
    constexpr auto firstBottomColumn = tileColumns - 2;

    if (column < hiddenTiles)
        return topRowsStart + column * sideRun + row + hiddenTiles;

    if (column >= firstBottomColumn)
        return (column - firstBottomColumn) * sideRun + row + hiddenTiles;

    return playfieldStart + row * sideRun + column - hiddenTiles;
}

void NamcoZ80Maze::loadRegion(eacp::Span<const std::uint8_t> region)
{
    rom.resize(regionSize, 0xFF);
    std::copy(region.begin(),
              region.begin() + std::min(region.size(), regionSize),
              rom.begin());
}

void NamcoZ80Maze::decodeGraphics()
{
    tiles.decode(makeStripLayout(8, tileRomSize / 16),
                 part(rom, tileRomOffset, tileRomSize));
    spriteGfx.decode(makeStripLayout(16, spriteRomSize / 64),
                     part(rom, spriteRomOffset, spriteRomSize));

    palette = Palette::fromColourProm(part(rom, colourPromOffset, colourPromSize),
                                      colourPromSize,
                                      makeColourLayout());

    auto lookupProm = part(rom, lookupPromOffset, lookupPromSize);
    tileLookup = ColourLookup::fromProm(lookupProm, lookupPromSize, lookupMask);
    spriteLookup = ColourLookup::fromProm(lookupProm, lookupPromSize, lookupMask);
    spriteLookup.makeColourTransparent(0);

    tilemap.setTileInfoGetter(
        [this](int index)
        {
            auto info = TileInfo {};
            info.code = videoRam[index];
            info.colour = colourRam[index] & tileColourMask;
            return info;
        });

    tilemap.setPenMapping({&tileLookup, 0, -1});
    spriteDrawer.setPenMapping({&spriteLookup, 0, -1});
    spriteDrawer.setOrder(SpriteOrder::firstOnTop);
    spriteDrawer.setWrap(0, spriteWrap);

    sound.setWaveforms(part(rom, soundPromOffset, soundPromSize));
}

void NamcoZ80Maze::mapMemory()
{
    program.mapRom({0x0000, 0x3FFF, romMirror},
                   part(rom, programOffset, programSize));
    program.mapRam({0x4000, 0x43FF, romMirror}, videoRam.getBytes());
    program.mapRam({0x4400, 0x47FF, romMirror}, colourRam.getBytes());
    program.mapRam({0x4C00, 0x4FFF, romMirror}, workRam.getBytes());

    program.mapRead({0x5000, 0x50FF, romMirror},
                    [this](std::uint32_t offset) { return readInputs(offset); });

    program.mapWrite(
        {0x5000, 0x503F, romMirror},
        [this](std::uint32_t offset, std::uint8_t value)
        { writeLatch(static_cast<int>(offset & 7), (value & 1) != 0); });

    program.mapWrite({0x5040, 0x505F, romMirror},
                     [this](std::uint32_t offset, std::uint8_t value)
                     { sound.write(static_cast<int>(offset), value); });

    program.mapWrite({0x5060, 0x506F, romMirror},
                     [this](std::uint32_t offset, std::uint8_t value)
                     { spritePositions[static_cast<int>(offset)] = value; });

    program.ignoreWrites({0x5070, 0x50BF, romMirror});

    program.mapWrite({0x50C0, 0x50FF, romMirror},
                     [this](std::uint32_t, std::uint8_t)
                     { latches.watchdogCount = 0; });

    io.mapWrite({0x00, 0xFF},
                [this](std::uint32_t, std::uint8_t value)
                { latches.vector = value; });
}

std::uint8_t NamcoZ80Maze::readInputs(std::uint32_t offset)
{
    constexpr auto rackTestBit = std::uint8_t {0x10};
    constexpr auto testSwitchBit = std::uint8_t {0x10};
    constexpr auto cabinetBit = std::uint8_t {0x80};

    auto& controls = getInputs();

    switch (offset >> 6)
    {
        case 0:
            return static_cast<std::uint8_t>(~controls.pack(in0Buttons)
                                             | rackTestBit);
        case 1:
        {
            auto value = static_cast<std::uint8_t>(~controls.pack(in1Buttons)
                                                   & ~(testSwitchBit | cabinetBit));

            if (!options.testSwitch)
                value |= testSwitchBit;

            if (options.uprightCabinet)
                value |= cabinetBit;

            return value;
        }
        case 2:
            return options.dipSwitches;
        default:
            return program.getUnmappedValue();
    }
}

void NamcoZ80Maze::writeLatch(int bit, bool value)
{
    switch (bit)
    {
        case 0:
            latches.interruptEnable = value;

            if (!value)
                irq.clear();

            break;
        case 1:
            latches.soundEnable = value;
            sound.setEnabled(value);
            break;
        case 2:
            latches.aux = value;
            break;
        case 3:
            latches.flipScreen = value;
            break;
        case 4:
            latches.lamp1 = value;
            break;
        case 5:
            latches.lamp2 = value;
            break;
        case 6:
            latches.coinLockout = value;
            break;
        default:
            latches.coinCounter = value;
            break;
    }
}

std::uint8_t NamcoZ80Maze::getLatchBits() const noexcept
{
    auto bits = std::array<bool, 8> {latches.interruptEnable,
                                     latches.soundEnable,
                                     latches.aux,
                                     latches.flipScreen,
                                     latches.lamp1,
                                     latches.lamp2,
                                     latches.coinLockout,
                                     latches.coinCounter};
    auto value = 0;

    for (auto bit = 0; bit < 8; ++bit)
        value |= bits[bit] ? 1 << bit : 0;

    return static_cast<std::uint8_t>(value);
}

// The vblank flip-flop requests an interrupt when the latch enables it, with
// the vector last written to the I/O port; the CPU's acknowledge takes it.
void NamcoZ80Maze::onVblank()
{
    if (latches.interruptEnable)
    {
        cpu.setInterruptVector(latches.vector);
        irq.raise();
    }

    auto currentFrame = timing.getFrameAt(getScheduler().getCurrentTime());
    vblank.startAt(timing.getLineStart(currentFrame + 1, vblankLine));

    checkWatchdog();
}

void NamcoZ80Maze::checkWatchdog()
{
    if (options.watchdogFrames <= 0)
        return;

    if (++latches.watchdogCount < options.watchdogFrames)
        return;

    ++latches.watchdogResets;
    resetBoard();
}

// The watchdog pulls the board's reset line: the CPU and the latch.
void NamcoZ80Maze::resetBoard()
{
    irq.clear();
    cpu.reset();
    latches.reset();
}

eacp::Vector<DebugPalette> NamcoZ80Maze::getDebugPalettes()
{
    return {{"colour PROM", &palette}};
}

// Both ROMs' pens go through the 256-entry lookup PROM, four pens a colour.
eacp::Vector<DebugGfxSet> NamcoZ80Maze::getDebugGfxSets()
{
    constexpr auto numColours = lookupPromSize / 4;

    return {{"tiles", &tiles, &palette, &tileLookup, numColours},
            {"sprites", &spriteGfx, &palette, &spriteLookup, numColours}};
}

eacp::Vector<DebugTilemap> NamcoZ80Maze::getDebugTilemaps()
{
    return {{"tiles", &tilemap, &palette}};
}

eacp::Vector<Sprite> NamcoZ80Maze::getSprites()
{
    auto sprites = eacp::Vector<Sprite> {};

    for (auto index = 0; index < numSprites; ++index)
    {
        auto attributes = workRam[spriteAttributesOffset + index * 2];
        auto colour = workRam[spriteAttributesOffset + index * 2 + 1];
        auto x = spritePositions[index * 2];
        auto y = spritePositions[index * 2 + 1];

        auto sprite = Sprite {};
        sprite.x = spriteXOrigin - y;
        sprite.y = x - spriteYOrigin;
        sprite.code = attributes >> 2;
        sprite.colour = colour & spriteColourMask;
        sprite.flipX = (attributes & 0x02) != 0;
        sprite.flipY = (attributes & 0x01) != 0;
        sprites.add(sprite);
    }

    return sprites;
}

void NamcoZ80Maze::renderPicture(Picture& picture)
{
    auto flip = latches.flipScreen;
    tilemap.setFlip(flip, flip);
    spriteDrawer.setFlip(flip, flip);

    auto drawOptions = Tilemap::DrawOptions {};
    drawOptions.opaque = true;
    tilemap.draw(screen, screen.getBounds(), drawOptions);

    spriteList = getSprites();
    spriteDrawer.draw(
        screen, spriteList, {spriteClipLeft, 0, spriteClipRight, rasterHeight});

    renderToPicture(screen, palette, picture);
}

void NamcoZ80Maze::Latches::reset()
{
    interruptEnable = false;
    soundEnable = false;
    aux = false;
    flipScreen = false;
    lamp1 = false;
    lamp2 = false;
    coinLockout = false;
    coinCounter = false;
    watchdogCount = 0;
    sound.setEnabled(false);
}

void NamcoZ80Maze::Latches::reflect(Miro::Reflector& ref)
{
    MIRO_FIELDS(ref,
                interruptEnable,
                soundEnable,
                aux,
                flipScreen,
                lamp1,
                lamp2,
                coinLockout,
                coinCounter,
                vector,
                watchdogCount,
                watchdogResets)
}

} // namespace Emulate
