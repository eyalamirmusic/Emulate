// Wavetable: the nibble register layout, voice frequency from the 20-bit
// accumulator measured at the output, waveform selection from a caller's PROM,
// the volume scale, and the enable latch.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <cmath>

namespace WavetableTests
{
using namespace nano;
using namespace SoundTestSupport;
using Emulate::Wavetable;

namespace
{
constexpr auto wavetableRate = Clock::fromHz(3'072'000, 32);

// A test PROM: waveform 0 a square (15 then 0), 1 a rising ramp, 2 a
// constant 9, 3 index-tagged (sample = index & 15).
eacp::Vector<std::uint8_t> makeProm()
{
    auto prom = eacp::Vector<std::uint8_t> {};

    for (auto i = 0; i < 32; ++i)
        prom.add(static_cast<std::uint8_t>(i < 16 ? 0xF : 0x0));

    for (auto i = 0; i < 32; ++i)
        prom.add(static_cast<std::uint8_t>(0xF0 | (i / 2)));

    for (auto i = 0; i < 32; ++i)
        prom.add(9);

    for (auto i = 0; i < 32; ++i)
        prom.add(static_cast<std::uint8_t>(i & 0x0F));

    return prom;
}

struct WavetableRig
{
    WavetableRig()
        : chip("wavetable", scheduler, wavetableRate, sampleRate)
    {
        auto prom = makeProm();
        chip.setWaveforms({prom.data(), prom.size()});
    }

    Scheduler scheduler;
    Wavetable chip;
};

auto tRegisters = test("Wavetable/nibbleRegistersFollowTheLayout") = []
{
    auto rig = WavetableRig {};
    auto& chip = rig.chip;

    // Voice 1 frequency: 5 nibbles, low first, only the low 4 bits count.
    for (auto i = 0; i < 5; ++i)
        chip.write(0x10 + i, static_cast<std::uint8_t>(0xF0 | (i + 1)));

    check(chip.getFrequency(0) == 0x54321u);

    // Voices 2 and 3: nibbles 1-4.
    for (auto i = 0; i < 4; ++i)
    {
        chip.write(0x16 + i, static_cast<std::uint8_t>(0xA + i));
        chip.write(0x1B + i, static_cast<std::uint8_t>(0x1 + i));
    }

    check(chip.getFrequency(1) == 0xDCBA0u);
    check(chip.getFrequency(2) == 0x43210u);

    chip.write(0x15, 7);
    chip.write(0x1A, 8);
    chip.write(0x1F, 0x19);
    check(chip.getVolume(0) == 7);
    check(chip.getVolume(1) == 8);
    check(chip.getVolume(2) == 9);

    chip.write(0x05, 3);
    chip.write(0x0A, 0xF);
    chip.write(0x0F, 1);
    check(chip.getWaveform(0) == 3);
    check(chip.getWaveform(1) == 7);
    check(chip.getWaveform(2) == 1);

    // Accumulators are writable at 0x00-0x04, 0x06-0x09 and 0x0B-0x0E.
    chip.write(0x00, 0x1);
    chip.write(0x04, 0x8);
    chip.write(0x06, 0x2);
    chip.write(0x0E, 0x3);
    check(chip.getAccumulator(0) == 0x80001u);
    check(chip.getAccumulator(1) == 0x00020u);
    check(chip.getAccumulator(2) == 0x30000u);
};

auto tFrequency = test("Wavetable/frequencyIsRateTimesValueOver2To20") = []
{
    for (auto value: {0x2000u, 0x0800u, 0x3E81u})
    {
        auto rig = WavetableRig {};
        rig.chip.setFrequency(0, value);
        rig.chip.setVolume(0, 15);
        rig.chip.setWaveform(0, 0);

        auto samples = renderFor(rig.scheduler, rig.chip, Time::fromSeconds(1));
        auto expected = 96'000.0 * value / (1 << 20);

        check(std::abs(measureFrequency(samples) - expected) < expected * 0.001);
        check(maximum(samples) == 15 * 15 * Wavetable::outputScale);
        check(minimum(samples) == 0);
    }
};

auto tWaveformIndex = test("Wavetable/topFiveBitsIndexTheWaveform") = []
{
    auto rig = WavetableRig {};
    rig.chip.setWaveform(0, 3);
    rig.chip.setVolume(0, 1);

    // 2^15 per step walks one sample per step.
    rig.chip.setFrequency(0, 1u << 15);

    for (auto i = 1; i < 70; ++i)
    {
        auto level = rig.chip.step();
        check(level == (i % 32 & 0x0F) * Wavetable::outputScale);
    }
};

auto tVolume = test("Wavetable/levelIsSampleTimesVolume") = []
{
    for (auto volume = 0; volume < 16; ++volume)
    {
        auto rig = WavetableRig {};
        rig.chip.setWaveform(1, 2);
        rig.chip.setVolume(1, volume);

        auto samples = renderFor(rig.scheduler, rig.chip, Time::fromMilliseconds(2));
        check(isConstant(samples));
        check(samples[0] == 9 * volume * Wavetable::outputScale);
    }
};

auto tMix = test("Wavetable/voicesAddUp") = []
{
    auto rig = WavetableRig {};

    for (auto voice = 0; voice < 3; ++voice)
    {
        rig.chip.setWaveform(voice, 2);
        rig.chip.setVolume(voice, 15);
    }

    auto samples = renderFor(rig.scheduler, rig.chip, Time::fromMilliseconds(2));
    check(isConstant(samples));
    check(samples[0] == 3 * 9 * 15 * Wavetable::outputScale);

    rig.chip.setEnabled(false);
    samples = renderFor(rig.scheduler, rig.chip, Time::fromMilliseconds(2));
    check(isConstant(samples) && samples[0] == 0);
};

auto tNoProm = test("Wavetable/silentWithoutAProm") = []
{
    auto scheduler = Scheduler {};
    auto chip = Wavetable {"wavetable", scheduler, wavetableRate, sampleRate};
    chip.setVolume(0, 15);
    chip.setFrequency(0, 0x1000);

    auto samples = renderFor(scheduler, chip, Time::fromMilliseconds(2));
    check(isConstant(samples) && samples[0] == 0);
};

} // namespace
} // namespace WavetableTests
