#pragma once

#include "SoundDevice.h"
#include "StepAverager.h"

#include <array>
#include <cstdint>

namespace Emulate
{
// Texas Instruments SN76489 digital complex sound generator, and the noise
// variants built from it (the SN76489A, and the PSG inside Sega's video chips)
// as options.
//
// Three square-wave tone channels and one noise channel, each with a 4-bit
// attenuator in 2 dB steps (15 is off). The chip divides its input clock by 16
// and steps once per divided tick:
//
//   tone    a 10-bit counter counts down from the period and the output flips
//           each time it runs out: f = clock / (32 * N)
//   noise   a shift register clocked at clock / 512, / 1024, / 2048, or on
//           each rising edge of tone channel 3's output; white noise feeds
//           back the parity of its tapped bits, periodic noise feeds bit 0
//           straight back, and bit 0 is the output
//
// Writes are bytes. A byte with bit 7 set latches a register (bits 6-5 the
// channel, bit 4 volume rather than tone/noise) and sets its low 4 bits; a
// byte with bit 7 clear is data for the latched register: bits 5-0 are a
// tone period's high 6 bits, or bits 3-0 replace a volume or the noise
// control. Any write to the noise control resets the shift register.
//
// READY: the chip takes 32 input clocks to latch a byte and pulls READY low
// meanwhile. The emulation takes the write at once; a driver that must stall
// its CPU (a Z80's WAIT tied to READY) uses getReadyDelay().
//
// The output is unipolar, as on the hardware: a silent chip sits at 0, and
// four channels at full volume peak at 32764. A tone with a period of 0 or 1 on
// the Sega variant holds its output high, so its volume becomes a constant
// level: how sample playback works on those machines.
struct SN76489Options
{
    // The shift register's width (15 or 16) and its white-noise taps.
    int noiseWidth = 15;
    std::uint32_t whiteNoiseTaps = 0x0003;

    // True (TI): a tone period of 0 counts as 1024. False (Sega): periods 0
    // and 1 hold the tone output high.
    bool zeroPeriodIsMaximum = true;

    // The input clock divider.
    int clockDivider = 16;
};

class SN76489 : public SoundDevice
{
public:
    using Options = SN76489Options;

    // The TI parts: a 15-bit register tapped at bits 0 and 1.
    static Options sn76489() { return {}; }
    static Options sn76489a() { return {}; }

    // The PSG in Sega's video chips: 16 bits tapped at 0 and 3, and periods
    // 0 and 1 are a constant level.
    static Options segaPsg()
    {
        return {.noiseWidth = 16,
                .whiteNoiseTaps = 0x0009,
                .zeroPeriodIsMaximum = false};
    }

    static constexpr int numTones = 3;
    static constexpr int numChannels = 4;
    static constexpr int readyClocks = 32;

    // Each channel's level per attenuation 0-15: 2 dB a step, 15 silent.
    // clang-format off
    static constexpr std::array<std::int16_t, 16> volumes {
        8191, 6506, 5168, 4105, 3261, 2590, 2057, 1634,
        1298, 1031, 819,  651,  517,  411,  326,  0};
    // clang-format on

    // `clock` is the chip's input clock (e.g. 3.579545 MHz).
    SN76489(std::string_view name,
            Scheduler& scheduler,
            Clock clock,
            int sampleRate,
            Options optionsToUse = {});

    void write(std::uint8_t value);

    // How long READY stays low after a write.
    Time getReadyDelay() const noexcept;

    int getTonePeriod(int channel) const noexcept { return periods[channel]; }
    int getAttenuation(int channel) const noexcept { return attenuations[channel]; }
    int getNoiseControl() const noexcept { return noiseControl; }

    // The noise shift register; its bit 0 is the noise output.
    std::uint32_t getNoiseShift() const noexcept { return noiseShift; }

    const Options& getOptions() const noexcept { return options; }

    // Advances the chip by one internal step (clock / 16) and returns the
    // mixed level. render() uses it; tests use it to watch the generators.
    int step();

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

protected:
    void render(eacp::Span<std::int16_t> output) override;

private:
    void setNoiseControl(int value) noexcept;
    void shiftNoise() noexcept;
    bool isHeldHigh(int channel) const noexcept;

    Options options;
    Clock inputClock;
    StepAverager averager;

    std::array<int, numTones> periods {};
    std::array<int, numChannels> attenuations {};
    int noiseControl = 0;
    int latched = 0;

    // Index 3 is the noise channel's own divider.
    std::array<int, numChannels> counters {};
    std::array<bool, numChannels> outputs {};
    std::uint32_t noiseShift = 0;
};

} // namespace Emulate
