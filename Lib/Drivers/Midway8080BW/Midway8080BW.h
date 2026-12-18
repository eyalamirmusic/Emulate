#pragma once

#include "../Common/RomLoader.h"
#include "../Common/SamplePlayer.h"

#include <Emulate/CPU/I8080Processor.h>
#include <Emulate/Emulate.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace Emulate
{
// Switch settings as the input ports read them: only the DIP bits of each
// port's mask are used.
struct Midway8080BWDipSwitches
{
    MIRO_REFLECT(port0, port2)

    std::uint8_t port0 = 0;
    std::uint8_t port2 = 0;
};

struct Midway8080BWOptions
{
    MIRO_REFLECT(dipSwitches, watchdogFrames, loopingSounds)

    Midway8080BWDipSwitches dipSwitches;

    // Vblanks without a watchdog write before the CPU is reset; 0 turns the
    // watchdog off.
    int watchdogFrames = 128;

    // Sounds that repeat while their bit is held rather than playing once, bit
    // n for sound n.
    std::uint32_t loopingSounds = 0x001;
};

// The Midway 8080 black-and-white board, as used by a family of 1978-80 arcade
// games: an 8080 at 1.9968 MHz, 8K of ROM at 0000, 8K of RAM at 2000 (1K of
// work RAM, then 7K of video RAM), a 256x224 1-bit raster on a monitor turned
// anticlockwise, RST 1 at line 96 and RST 2 at line 224, a hardware shifter
// on the I/O ports, a watchdog, and discrete sounds driven by two output
// ports (played here as samples).
//
// Nothing game-specific is built in: the caller supplies the ROM bytes, the
// samples (optional) and the DIP switches. loadRoms() and loadSamples() with
// the layouts below read them from a folder or a zip.
//
// I/O ports (address lines 0-2 decoded, so each repeats every 8):
//   in 0: bit 0 DIP, bits 1-3 high, 4 P1 button, 5 P1 left, 6 P1 right
//   in 1: 0 coin, 1 2P start, 2 1P start, 3 high, 4 P1 button, 5 left, 6 right
//   in 2: bits 0, 1, 3, 7 DIP, 2 tilt, 4 P2 button, 5 P2 left, 6 P2 right
//   in 3: the shifter's result
//   out 2: the shift amount (bits 0-2)
//   out 3: sounds 0-4 (bits 0-4), sound amplifier enable (bit 5)
//   out 4: shifter data: the new byte goes high, the old high byte low
//   out 5: sounds 5-9 (bits 0-4)
//   out 6 (or in 6): watchdog reset
//
// A debugger sees its two colours as a palette (DebugViews), and peeking the
// ports reads them without resetting the watchdog.
class Midway8080BW
    : public Machine
    , public DebugViews
{
public:
    static constexpr int romSize = 0x2000;
    static constexpr int ramSize = 0x2000;
    static constexpr int videoOffset = 0x0400;
    static constexpr int rasterWidth = 256;
    static constexpr int rasterHeight = 224;
    static constexpr int bytesPerLine = rasterWidth / 8;
    static constexpr int totalLines = 262;
    static constexpr int midScreenLine = 96;
    static constexpr int vblankLine = 224;
    static constexpr int numSounds = 10;
    static constexpr int sampleRate = 48'000;

    static constexpr std::uint8_t port0DipMask = 0x01;
    static constexpr std::uint8_t port2DipMask = 0x8B;

    static constexpr Clock cpuClock = Clock::fromHz(19'968'000, 10);

    using DipSwitches = Midway8080BWDipSwitches;
    using Options = Midway8080BWOptions;

    // `rom` is up to romSize bytes, from address 0. `samples` has a sample per
    // sound, in getSampleNames() order; missing or empty ones are silent.
    explicit Midway8080BW(eacp::Span<const std::uint8_t> rom,
                          const SampleSet& samples = {},
                          Options options = {});

    // The ROM as four 2K chips in sockets H, G, F and E (0000, 0800, 1000,
    // 1800), named by the caller, or as one 8K image.
    static RomLayout
        getRomLayout(const std::array<std::string_view, 4>& socketFiles);
    static RomLayout getSingleRomLayout(std::string_view fileName);

    // The sample files the board looks for, one per sound: "port3bit0.wav" to
    // "port3bit4.wav", then "port5bit0.wav" to "port5bit4.wav".
    static eacp::Vector<std::string> getSampleNames();

    static MachineInfo makeInfo();
    static ScreenTiming getScreenTiming();

    void setDipSwitches(DipSwitches newSwitches) noexcept { dips = newSwitches; }

    Ram& getRam() noexcept { return ram; }
    I8080Processor& getCpu() noexcept { return cpu; }
    SamplePlayer& getSounds() noexcept { return sounds; }

    // The shifter's 16 bits and amount, and the watchdog's count, for tests.
    std::uint16_t getShiftRegister() const noexcept { return latches.shiftData; }
    int getWatchdogCount() const noexcept { return latches.watchdogCount; }
    std::int64_t getWatchdogResets() const noexcept
    {
        return latches.watchdogResets;
    }

    DebugViews* getDebugViews() noexcept override { return this; }
    eacp::Vector<DebugPalette> getDebugPalettes() override;

protected:
    void renderPicture(Picture& picture) override;

private:
    // The board's I/O state: the shifter, the sound latches and the watchdog.
    struct Latches : Device
    {
        Latches()
            : Device("latches")
        {
        }

        void reset() override;
        void reflect(Miro::Reflector& ref) override;

        std::uint16_t shiftData = 0;
        int shiftAmount = 0;
        std::uint8_t sound3 = 0;
        std::uint8_t sound5 = 0;
        int watchdogCount = 0;
        std::int64_t watchdogResets = 0;
    };

    void mapMemory();
    void mapPorts();
    void setUpSounds(const SampleSet& samples, std::uint32_t loopingSounds);

    std::uint8_t readPort(std::uint32_t port);
    void writePort(std::uint32_t port, std::uint8_t value);
    std::uint8_t readShifter() const noexcept;
    void updateSounds();

    void onMidScreen();
    void onVblank();
    void interrupt(int vector);
    void armForNextFrame(Timer& timer, int line);
    void checkWatchdog();

    Bytes rom;
    Options options;
    DipSwitches dips;
    ScreenTiming timing = getScreenTiming();

    // The picture's two colours, dark then lit, for a debugger.
    Palette colours;

    Ram ram {"ram", ramSize};
    AddressSpace program {"program", 16};
    AddressSpace io {"io", 8};
    I8080Processor cpu {"maincpu", cpuClock, program, io};
    InterruptLine irq {getScheduler(), cpu, I8080Processor::interruptLine};
    Latches latches;
    SamplePlayer sounds {"samples", getScheduler(), sampleRate, numSounds};
    Timer midScreen {getScheduler(), "midScreen", [this] { onMidScreen(); }};
    Timer vblank {getScheduler(), "vblank", [this] { onVblank(); }};
};

} // namespace Emulate
