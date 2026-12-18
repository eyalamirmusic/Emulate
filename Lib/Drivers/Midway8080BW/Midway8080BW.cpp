#include "Midway8080BW.h"

#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cassert>

namespace Emulate
{
namespace
{
constexpr auto unused = Button::count;
constexpr auto alwaysHigh = std::uint8_t {0x0E};
constexpr auto port1AlwaysHigh = std::uint8_t {0x08};
constexpr auto ampEnableBit = std::uint8_t {0x20};
constexpr auto soundBits = std::uint8_t {0x1F};
constexpr auto portMirror = std::uint32_t {0xF8};
constexpr auto romMirror = std::uint32_t {0x8000};

constexpr Rgba lit {255, 255, 255};
constexpr Rgba dark {0, 0, 0};

const std::array<Button, 8> port0Buttons {unused,
                                          unused,
                                          unused,
                                          unused,
                                          Button::p1Button1,
                                          Button::p1Left,
                                          Button::p1Right,
                                          unused};

const std::array<Button, 8> port1Buttons {Button::coin1,
                                          Button::start2,
                                          Button::start1,
                                          unused,
                                          Button::p1Button1,
                                          Button::p1Left,
                                          Button::p1Right,
                                          unused};

const std::array<Button, 8> port2Buttons {unused,
                                          unused,
                                          Button::tilt,
                                          unused,
                                          Button::p2Button1,
                                          Button::p2Left,
                                          Button::p2Right,
                                          unused};
} // namespace

Midway8080BW::Midway8080BW(eacp::Span<const std::uint8_t> romToUse,
                           const SampleSet& samples,
                           Options optionsToUse)
    : Machine(makeInfo())
    , options(optionsToUse)
    , dips(optionsToUse.dipSwitches)
{
    assert(romToUse.size() <= romSize);

    rom.resize(romSize, 0xFF);
    std::copy(romToUse.begin(),
              romToUse.begin() + std::min(romToUse.size(), romSize),
              rom.begin());

    mapMemory();
    mapPorts();
    setUpSounds(samples, options.loopingSounds);

    colours.setSize(2);
    colours.setColour(0, dark);
    colours.setColour(1, lit);

    addProcessor(cpu);
    addDevice(ram);
    addDevice(latches);
    addSound(sounds);

    cpu.reset();
    midScreen.startAt(timing.getLineStart(0, midScreenLine));
    vblank.startAt(timing.getLineStart(0, vblankLine));
}

RomLayout
    Midway8080BW::getRomLayout(const std::array<std::string_view, 4>& socketFiles)
{
    constexpr auto chipSize = romSize / 4;

    auto layout = RomLayout {};
    layout.regionSize = romSize;

    for (auto index = 0; index < 4; ++index)
        layout.files.add(
            {std::string(socketFiles[index]), index * chipSize, chipSize});

    return layout;
}

RomLayout Midway8080BW::getSingleRomLayout(std::string_view fileName)
{
    auto layout = RomLayout {};
    layout.regionSize = romSize;
    layout.files.add({std::string(fileName), 0, romSize});
    return layout;
}

eacp::Vector<std::string> Midway8080BW::getSampleNames()
{
    auto names = eacp::Vector<std::string> {};

    for (auto port: {3, 5})
        for (auto bit = 0; bit < 5; ++bit)
            names.add(eacp::Strings::format("port{}bit{}.wav", port, bit));

    return names;
}

MachineInfo Midway8080BW::makeInfo()
{
    auto info = MachineInfo {};
    info.name = "midway8080bw";
    info.description = "Midway 8080 black-and-white board";
    info.width = rasterWidth;
    info.height = rasterHeight;
    info.frameRate = Clock::fromHz(60);
    info.sampleRate = sampleRate;
    info.numChannels = 1;
    info.rotation = Rotation::anticlockwise90;
    return info;
}

ScreenTiming Midway8080BW::getScreenTiming()
{
    auto screen = ScreenTiming {};
    screen.frameRate = Clock::fromHz(60);
    screen.totalLines = totalLines;
    screen.visibleLines = rasterHeight;
    return screen;
}

void Midway8080BW::mapMemory()
{
    // A15 is not decoded. Below it, A13 or A14 selects RAM, A0-A12 address it,
    // so RAM answers at 2000, 4000 and 6000.
    program.mapRom({0x0000, 0x1FFF, romMirror}, rom);
    program.mapRam({0x2000, 0x3FFF, romMirror | 0x4000}, ram.getBytes());
    program.mapRam({0x4000, 0x5FFF, romMirror}, ram.getBytes());
}

void Midway8080BW::mapPorts()
{
    io.mapRead({0x00, 0x07, portMirror},
               [this](std::uint32_t port) { return readPort(port); });
    io.mapWrite({0x00, 0x07, portMirror},
                [this](std::uint32_t port, std::uint8_t value)
                { writePort(port, value); });

    // Every read but port 6's (the watchdog reset) is free of side effects.
    io.mapPeek({0x00, 0x07, portMirror},
               [this](std::uint32_t port)
               { return port == 6 ? io.getUnmappedValue() : readPort(port); });
}

eacp::Vector<DebugPalette> Midway8080BW::getDebugPalettes()
{
    return {{"monochrome", &colours}};
}

void Midway8080BW::setUpSounds(const SampleSet& samples, std::uint32_t loopingSounds)
{
    for (auto index = 0; index < numSounds; ++index)
    {
        if (index < samples.size())
            sounds.setSample(index, samples[index]);

        sounds.setLooping(index, (loopingSounds >> index & 1) != 0);
    }
}

std::uint8_t Midway8080BW::readPort(std::uint32_t port)
{
    auto& controls = getInputs();

    switch (port)
    {
        case 0:
            return static_cast<std::uint8_t>((dips.port0 & port0DipMask) | alwaysHigh
                                             | controls.pack(port0Buttons));
        case 1:
            return static_cast<std::uint8_t>(port1AlwaysHigh
                                             | controls.pack(port1Buttons));
        case 2:
            return static_cast<std::uint8_t>((dips.port2 & port2DipMask)
                                             | controls.pack(port2Buttons));
        case 3:
            return readShifter();
        case 6:
            latches.watchdogCount = 0;
            return io.getUnmappedValue();
        default:
            return io.getUnmappedValue();
    }
}

void Midway8080BW::writePort(std::uint32_t port, std::uint8_t value)
{
    switch (port)
    {
        case 2:
            latches.shiftAmount = value & 0x07;
            break;
        case 3:
            latches.sound3 = value;
            updateSounds();
            break;
        case 4:
            latches.shiftData =
                static_cast<std::uint16_t>(value << 8 | latches.shiftData >> 8);
            break;
        case 5:
            latches.sound5 = value;
            updateSounds();
            break;
        case 6:
            latches.watchdogCount = 0;
            break;
        default:
            break;
    }
}

std::uint8_t Midway8080BW::readShifter() const noexcept
{
    return static_cast<std::uint8_t>(latches.shiftData >> (8 - latches.shiftAmount));
}

void Midway8080BW::updateSounds()
{
    auto triggers = static_cast<std::uint32_t>(latches.sound3 & soundBits)
                    | static_cast<std::uint32_t>(latches.sound5 & soundBits) << 5;

    sounds.setTriggers(triggers);
    sounds.setEnabled((latches.sound3 & ampEnableBit) != 0);
}

void Midway8080BW::onMidScreen()
{
    interrupt(1);
    armForNextFrame(midScreen, midScreenLine);
}

void Midway8080BW::onVblank()
{
    interrupt(2);
    armForNextFrame(vblank, vblankLine);
    checkWatchdog();
}

// The board's interrupt flip-flop is set at the line and cleared when the CPU
// acknowledges it, which the core's latched INT request models.
void Midway8080BW::interrupt(int vector)
{
    constexpr auto rstOpcode = std::uint8_t {0xC7};
    cpu.setInterruptOpcode(static_cast<std::uint8_t>(rstOpcode | vector << 3));
    irq.raise();
}

void Midway8080BW::armForNextFrame(Timer& timer, int line)
{
    auto currentFrame = timing.getFrameAt(getScheduler().getCurrentTime());
    timer.startAt(timing.getLineStart(currentFrame + 1, line));
}

void Midway8080BW::checkWatchdog()
{
    if (options.watchdogFrames <= 0)
        return;

    if (++latches.watchdogCount < options.watchdogFrames)
        return;

    latches.watchdogCount = 0;
    ++latches.watchdogResets;
    cpu.reset();
}

void Midway8080BW::renderPicture(Picture& picture)
{
    auto* video = ram.data() + videoOffset;

    for (auto y = 0; y < rasterHeight; ++y)
    {
        auto* line = video + y * bytesPerLine;

        for (auto x = 0; x < rasterWidth; ++x)
        {
            auto isLit = (line[x / 8] >> (x % 8) & 1) != 0;
            picture.setPixel(x, y, isLit ? lit : dark);
        }
    }
}

void Midway8080BW::Latches::reset()
{
    shiftData = 0;
    shiftAmount = 0;
    sound3 = 0;
    sound5 = 0;
    watchdogCount = 0;
}

void Midway8080BW::Latches::reflect(Miro::Reflector& ref)
{
    MIRO_FIELDS(
        ref, shiftData, shiftAmount, sound3, sound5, watchdogCount, watchdogResets)
}

} // namespace Emulate
