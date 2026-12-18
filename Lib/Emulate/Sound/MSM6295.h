#pragma once

#include "SoundDevice.h"
#include "StepAverager.h"

#include <eacp/Core/Utils/Containers.h>

#include <array>
#include <cstdint>

namespace Emulate
{
// The OKI/Dialogic 4-bit ADPCM decoder, as the MSM6295 runs it for each voice:
// a 12-bit signal and an index into a 49-entry step-size table. Each 4-bit
// code (bit 3 the sign, bits 2-0 the magnitude) adds
//
//   d = step/8 + (b2 ? step : 0) + (b1 ? step/2 : 0) + (b0 ? step/4 : 0)
//
// to the signal, negated when the sign bit is set, with the result clamped to
// -2048..2047; then the index moves by -1 for magnitudes 0-3 and by +2, +4,
// +6, +8 for 4-7, clamped to 0..48. A phrase starts from signal 0, index 0.
struct OkiAdpcm
{
    static constexpr int numSteps = 49;
    static constexpr int minSignal = -2048;
    static constexpr int maxSignal = 2047;

    // clang-format off
    static constexpr std::array<int, numSteps> stepSizes {
        16,   17,   19,   21,   23,   25,   28,   31,   34,   37,
        41,   45,   50,   55,   60,   66,   73,   80,   88,   97,
        107,  118,  130,  143,  157,  173,  190,  209,  230,  253,
        279,  307,  337,  371,  408,  449,  494,  544,  598,  658,
        724,  796,  876,  963,  1060, 1166, 1282, 1411, 1552};

    static constexpr std::array<int, 8> indexShifts {-1, -1, -1, -1, 2, 4, 6, 8};
    // clang-format on

    MIRO_REFLECT(signal, stepIndex)

    // Decodes one 4-bit code (the low 4 bits of `code`) and returns the new
    // signal.
    int decode(int code) noexcept;

    void reset() noexcept;

    int signal = 0;
    int stepIndex = 0;
};

// OKI MSM6295 4-channel mixing ADPCM voice synthesis LSI.
//
// Four voices play phrases of 4-bit ADPCM (see OkiAdpcm) from an external
// sample ROM with an 18-bit (256 KB) address space. Every voice decodes one
// code per sample period, high nibble of each byte first, at clock / 132 with
// the SS pin high or clock / 165 with it low (a 1 MHz clock gives 7575.76 Hz
// or 6060.61 Hz).
//
// The ROM starts with a table of 128 phrases, 8 bytes each: a 3-byte start
// address and a 3-byte end address, both most significant byte first and
// masked to 18 bits, then 2 unused bytes. A voice plays bytes start..end
// inclusive, wrapping at the top of the 18-bit space, then stops.
//
// Commands are bytes written to the chip:
//
//   1ppppppp  latch phrase p; the next byte starts it
//   vvvvaaaa  (after a phrase byte) start the latched phrase on each voice
//             whose bit is set in v (bit 4 voice 1 .. bit 7 voice 4) at
//             attenuation a; a voice already playing ignores the start
//   0vvvv---  (otherwise) stop each voice whose bit is set (bit 3 voice 1
//             .. bit 6 voice 4)
//
// Attenuation 0-8 is 0, 3.2, 6, 9.2, 12, 14.5, 18, 24 and 30 dB. The datasheet
// leaves 9-15 undefined; they play silent here.
//
// The status read returns the busy voices in bits 0-3 (bit 0 voice 1) and
// bits 4-7 high.
//
// Banking: boards with more than 256 KB of samples latch the higher ROM
// address bits themselves. setBank() is that latch: bank b puts ROM bytes
// b * 256 KB onward at chip address 0, phrase table included, wrapping around
// the ROM supplied.
//
// The output is bipolar: each voice's 12-bit signal scaled by its attenuation,
// four voices at full scale reaching -32768..32752. Writes, status reads, bank
// and pin changes bring the sound up to the current machine time first.
//
// The ROM is the caller's and is not part of the save state; the bank and SS
// pin are.
class MSM6295 : public SoundDevice
{
public:
    static constexpr int numVoices = 4;
    static constexpr int numPhrases = 128;
    static constexpr int phraseEntryBytes = 8;
    static constexpr int addressBits = 18;
    static constexpr std::uint32_t addressSpace = 1u << addressBits;
    static constexpr std::uint32_t addressMask = addressSpace - 1;
    static constexpr int numAttenuations = 9;
    static constexpr int dividerSsHigh = 132;
    static constexpr int dividerSsLow = 165;

    // Each attenuation's gain, in 256ths: 10^(-dB / 20) rounded.
    static constexpr std::array<int, 16> gains {
        256, 177, 128, 89, 64, 48, 32, 16, 8, 0, 0, 0, 0, 0, 0, 0};

    // `clock` is the chip's input clock (e.g. 1 MHz); `ssPinHigh` selects
    // clock / 132 (true) or clock / 165 (false).
    MSM6295(std::string_view name,
            Scheduler& scheduler,
            Clock clock,
            int sampleRate,
            bool ssPinHigh = true);

    // Copies the sample ROM, any size (more than 256 KB is reached through
    // setBank()).
    void setRom(eacp::Span<const std::uint8_t> rom);

    void write(std::uint8_t value);
    std::uint8_t readStatus();

    // The board's bank latch: which 256 KB window of the ROM the chip sees.
    void setBank(int bank);
    int getBank() const noexcept { return bank; }

    // The SS pin; boards that switch it under software control call this.
    void setSsPin(bool high);
    bool getSsPin() const noexcept { return ssHigh; }

    // The current step rate, clock / 132 or clock / 165.
    Clock getStepRate() const noexcept;

    bool isPlaying(int voice) const noexcept { return voices[voice].playing; }
    int getAttenuation(int voice) const noexcept
    {
        return voices[voice].attenuation;
    }
    std::uint32_t getAddress(int voice) const noexcept
    {
        return voices[voice].address;
    }
    int getSignal(int voice) const noexcept { return voices[voice].adpcm.signal; }

    // A byte of the ROM at an 18-bit chip address, through the current bank.
    std::uint8_t readRom(std::uint32_t address) const noexcept;

    // Advances every voice by one sample period and returns the mixed level.
    // render() uses it; tests call it to watch the voices.
    int step();

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

protected:
    void render(eacp::Span<std::int16_t> output) override;

private:
    struct Voice
    {
        MIRO_REFLECT(playing, address, end, lowNibble, attenuation, adpcm)

        bool playing = false;
        std::uint32_t address = 0;
        std::uint32_t end = 0;
        bool lowNibble = false;
        int attenuation = 0;
        OkiAdpcm adpcm;
    };

    void start(int voice, int phrase, int attenuation);
    std::uint32_t readAddress(std::uint32_t at) const noexcept;
    StepAverager& averager() noexcept { return ssHigh ? averagerHigh : averagerLow; }

    Clock inputClock;
    StepAverager averagerHigh;
    StepAverager averagerLow;
    eacp::Vector<std::uint8_t> sampleRom;

    std::array<Voice, numVoices> voices {};
    int latchedPhrase = -1;
    int bank = 0;
    bool ssHigh = true;
};

} // namespace Emulate
