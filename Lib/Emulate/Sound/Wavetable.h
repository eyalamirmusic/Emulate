#pragma once

#include "SoundDevice.h"
#include "StepAverager.h"

#include <eacp/Core/Utils/Containers.h>

#include <array>
#include <cstdint>

namespace Emulate
{
// A 3-voice wavetable sound generator of the kind on early-80s Z80 arcade
// boards: each voice steps a 20-bit phase accumulator by its frequency once per
// sample clock, and the accumulator's top 5 bits index a 32-sample waveform of
// 4-bit samples read from a sound PROM, scaled by the voice's 4-bit volume.
//
//   f = stepRate * frequency / 2^20, stepRate the clock passed in (commonly
//   the board's 3.072 MHz / 32 = 96 kHz)
//
// The registers are nibbles, as on those boards, at addresses 0x00-0x1F (only
// the low 4 bits of each write count):
//
//   0x00-0x04  voice 1 accumulator, bits 0-19, low nibble first
//   0x05       voice 1 waveform (bits 0-2)
//   0x06-0x09  voice 2 accumulator, bits 4-19
//   0x0A       voice 2 waveform
//   0x0B-0x0E  voice 3 accumulator, bits 4-19
//   0x0F       voice 3 waveform
//   0x10-0x14  voice 1 frequency, bits 0-19
//   0x15       voice 1 volume
//   0x16-0x19  voice 2 frequency, bits 4-19
//   0x1A       voice 2 volume
//   0x1B-0x1E  voice 3 frequency, bits 4-19
//   0x1F       voice 3 volume
//
// Voices 2 and 3 have no low frequency nibble on that layout; setFrequency()
// sets all 20 bits of any voice for boards that wire the chip differently.
//
// The waveform PROM is the caller's: none ships here. Waveform w is PROM bytes
// w * 32 to w * 32 + 31, of which the low 4 bits are the sample. The PROM is
// not part of the save state.
//
// The output is unipolar, as the hardware's DAC: 0 is silence and three voices
// at full scale peak at 32400.
class Wavetable : public SoundDevice
{
public:
    static constexpr int numVoices = 3;
    static constexpr int samplesPerWaveform = 32;
    static constexpr int numRegisters = 32;
    static constexpr int frequencyBits = 20;
    static constexpr int outputScale = 48;

    // `stepRate` is the rate the accumulators advance at.
    Wavetable(std::string_view name,
              Scheduler& scheduler,
              Clock stepRate,
              int sampleRate);

    // Copies the PROM: any whole number of 32-byte waveforms. Waveform
    // selects wrap around the number supplied.
    void setWaveforms(eacp::Span<const std::uint8_t> prom);

    // A nibble register write, by the layout above.
    void write(int address, std::uint8_t value);

    void setFrequency(int voice, std::uint32_t value);
    void setVolume(int voice, int value);
    void setWaveform(int voice, int value);

    // The board's sound-enable latch: off, the output is 0 and the
    // accumulators keep running.
    void setEnabled(bool shouldBeEnabled);

    std::uint32_t getFrequency(int voice) const noexcept
    {
        return voices[voice].frequency;
    }
    std::uint32_t getAccumulator(int voice) const noexcept
    {
        return voices[voice].accumulator;
    }
    int getVolume(int voice) const noexcept { return voices[voice].volume; }
    int getWaveform(int voice) const noexcept { return voices[voice].waveform; }
    bool isEnabled() const noexcept { return enabled; }

    // Advances every voice by one sample clock and returns the mixed level.
    int step();

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

protected:
    void render(eacp::Span<std::int16_t> output) override;

private:
    struct Voice
    {
        MIRO_REFLECT(accumulator, frequency, volume, waveform)

        std::uint32_t accumulator = 0;
        std::uint32_t frequency = 0;
        int volume = 0;
        int waveform = 0;
    };

    static void
        setNibble(std::uint32_t& value, int nibble, std::uint8_t data) noexcept;

    StepAverager averager;
    eacp::Vector<std::uint8_t> waveforms;
    std::array<Voice, numVoices> voices {};
    bool enabled = true;
};

} // namespace Emulate
