#pragma once

#include "SoundDevice.h"
#include "StepAverager.h"

#include <array>
#include <cstdint>
#include <functional>

namespace Emulate
{
// General Instrument AY-3-8910 programmable sound generator, and its
// AY-3-8912 (one I/O port) and AY-3-8913 (none) packages. The Yamaha YM2149's
// finer envelope and volume steps are an option.
//
// Three square-wave tone channels, one noise source and one envelope
// generator, mixed per channel and scaled through a logarithmic volume table.
// The chip divides its input clock by 8 and steps once per divided tick:
//
//   tone       f = clock / (16 * TP), TP the 12-bit period (0 acts as 1)
//   noise      the 17-bit LFSR shifts at clock / (16 * NP), NP 5 bits (0 as 1)
//   envelope   a full 16-step ramp takes 256 * EP / clock, EP 16 bits (0 as 1);
//              the 32-step option takes the same time in steps of half the size
//
// Registers, by number (the bits a read returns in brackets):
//
//   0-5   tone periods A, B, C: fine (8 bits), coarse (4)
//   6     noise period (5)
//   7     mixer: bits 0-2 tone off A-C, 3-5 noise off A-C, 6-7 port A/B output
//   8-10  amplitude A-C: bit 4 follows the envelope, else bits 0-3 fixed (5)
//   11-12 envelope period fine, coarse (8 + 8)
//   13    envelope shape: CONTINUE, ATTACK, ALTERNATE, HOLD (4); a write
//         restarts the envelope
//   14-15 I/O port A, B
//
// The output is unipolar, as on the hardware: a silent chip sits at 0 and a
// channel at full volume swings between 0 and its table level, so three
// channels together peak at 32766. A channel whose tone and noise are both off
// outputs its volume as a constant, which is how the chip plays samples.
//
// Every write brings the sound up to the current machine time first, so a
// driver just writes; no separate update() is needed.
struct AY8910Options
{
    // I/O ports bonded out: 2 on the AY-3-8910, 1 (port A) on the AY-3-8912,
    // none on the AY-3-8913. Registers 14 and 15 still latch values when a
    // port is missing.
    int numPorts = 2;

    // A 32-step envelope and 32-entry volume table (YM2149) instead of the
    // AY's 16.
    bool fineEnvelope = false;

    // The upper address nibble the chip answers to (its mask-programmed A7-A4,
    // 0 on the standard parts). Another value latched by an address write
    // deselects the chip until the next address write.
    int chipAddress = 0;
};

class AY8910 : public SoundDevice
{
public:
    using Options = AY8910Options;

    static Options ay8910() { return {}; }
    static Options ay8912() { return {.numPorts = 1}; }
    static Options ay8913() { return {.numPorts = 0}; }
    static Options ym2149() { return {.fineEnvelope = true}; }

    static constexpr int numRegisters = 16;
    static constexpr int numChannels = 3;
    static constexpr int clockDivider = 8;

    // Each channel's level per fixed amplitude 0-15 (AY, about 3 dB a step),
    // and per envelope step 0-31 (the fine option, 1.5 dB a step). Fixed
    // amplitude L uses fineVolumes[2L + 1] in fine mode, 0 for L = 0.
    // clang-format off
    static constexpr std::array<std::int16_t, 16> volumes {
        0, 87, 123, 173, 245, 345, 488, 689, 973, 1375, 1942, 2743, 3875, 5474,
        7732, 10922};

    static constexpr std::array<std::int16_t, 32> fineVolumes {
        0,    61,   73,   87,   103,  123,  146,  173,  206,  245,  291,
        345,  410,  488,  580,  689,  819,  973,  1157, 1375, 1634, 1942,
        2308, 2743, 3261, 3875, 4606, 5474, 6506, 7732, 9190, 10922};

    // The bits each register keeps; the rest read back as 0.
    static constexpr std::array<std::uint8_t, numRegisters> registerMasks {
        0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF,
        0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF};
    // clang-format on

    // `clock` is the chip's input clock (e.g. 1.789772 MHz).
    AY8910(std::string_view name,
           Scheduler& scheduler,
           Clock clock,
           int sampleRate,
           Options optionsToUse = {});

    // Address/data interface, as most boards wire it: an address write
    // latches a register number, data writes and reads go to that register.
    void writeAddress(std::uint8_t address);
    void writeData(std::uint8_t value);
    std::uint8_t readData();

    // The 2-pin bus control (BC2 tied high, as on nearly every board):
    //   BDIR BC1
    //    0    0   inactive, returns 0xFF
    //    0    1   read the latched register, returns its value
    //    1    0   write `data` to the latched register
    //    1    1   latch `data` as the register address
    std::uint8_t busAccess(bool bdir, bool bc1, std::uint8_t data = 0xFF);

    // Direct register access, bypassing the address latch.
    void writeRegister(int index, std::uint8_t value);
    std::uint8_t readRegister(int index);

    // I/O ports. A port in input mode (mixer bit 6/7 clear) reads through
    // read*; a write to an output port's register, or switching a port to
    // output, calls write* with the latched value. Reading a port in output
    // mode returns the latch.
    std::function<std::uint8_t()> readPortA = [] { return std::uint8_t {0xFF}; };
    std::function<std::uint8_t()> readPortB = [] { return std::uint8_t {0xFF}; };
    std::function<void(std::uint8_t)> writePortA = [](std::uint8_t) {};
    std::function<void(std::uint8_t)> writePortB = [](std::uint8_t) {};

    const Options& getOptions() const noexcept { return options; }

    // The envelope's current step: 0-15, or 0-31 with the fine option.
    int getEnvelopeLevel() const noexcept { return envelopeLevel; }

    // The noise LFSR (17 bits); its bit 0 is the noise output.
    std::uint32_t getNoiseShift() const noexcept { return noiseShift; }

    // Advances the chip by one internal step (clock / 8) and returns the
    // mixed level. render() uses it; tests call it to watch the generators
    // step by step.
    int step();

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

protected:
    void render(eacp::Span<std::int16_t> output) override;

private:
    void restartEnvelope() noexcept;
    void stepEnvelope() noexcept;
    void stepNoise() noexcept;
    int channelVolume(int channel) const noexcept;
    bool isOutput(int port) const noexcept;
    void pushPort(int port);

    Options options;
    StepAverager averager;

    std::array<std::uint8_t, numRegisters> registers {};
    std::uint8_t addressLatch = 0;
    bool selected = true;

    std::array<int, numChannels> toneCounters {};
    std::array<bool, numChannels> toneOutputs {};

    // Noise and envelope count at half the step rate.
    bool halfTick = false;
    int noiseCounter = 0;
    std::uint32_t noiseShift = 1;

    int envelopeCounter = 0;
    int envelopeStep = 0;
    int envelopeLevel = 0;
    bool envelopeRising = false;
    bool envelopeHolding = false;
};

} // namespace Emulate
