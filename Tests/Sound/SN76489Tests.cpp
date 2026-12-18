// SN76489: the latch/data byte protocol, tone frequencies measured at the
// output, the period 0 and 1 cases per variant, the noise shift register's
// sequences and periods per variant, the noise rates (including tone 3), the
// 2 dB attenuator, and the READY delay.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <bit>
#include <cmath>

namespace SN76489Tests
{
using namespace nano;
using namespace SoundTestSupport;
using Emulate::SN76489;

namespace
{
constexpr auto snClock = Clock::fromHz(3'579'545);

struct SnRig
{
    explicit SnRig(SN76489::Options options = {})
        : chip("sn", scheduler, snClock, sampleRate, options)
    {
    }

    Scheduler scheduler;
    SN76489 chip;
};

void setTone(SN76489& chip, int channel, int period)
{
    chip.write(static_cast<std::uint8_t>(0x80 | (channel << 5) | (period & 0x0F)));
    chip.write(static_cast<std::uint8_t>((period >> 4) & 0x3F));
}

void setAttenuation(SN76489& chip, int channel, int attenuation)
{
    chip.write(static_cast<std::uint8_t>(0x90 | (channel << 5) | attenuation));
}

auto tLatchData = test("SN76489/latchAndDataBytes") = []
{
    auto rig = SnRig {};
    auto& chip = rig.chip;

    // Latch tone 1 low nibble, then the high six bits.
    chip.write(0x8E);
    check(chip.getTonePeriod(0) == 0x00E);
    chip.write(0x0F);
    check(chip.getTonePeriod(0) == 0x0FE);

    // A second data byte replaces the high bits only.
    chip.write(0x3F);
    check(chip.getTonePeriod(0) == 0x3FE);

    // A latch byte replaces the low nibble only.
    chip.write(0x81);
    check(chip.getTonePeriod(0) == 0x3F1);

    // Tone 3, volume 2.
    setTone(chip, 2, 0x123);
    check(chip.getTonePeriod(2) == 0x123);
    chip.write(0xB5);
    check(chip.getAttenuation(1) == 5);

    // A data byte after a volume latch sets the volume's 4 bits.
    chip.write(0x03);
    check(chip.getAttenuation(1) == 3);
    check(chip.getTonePeriod(1) == 0);

    // Noise control, by latch and by data byte.
    chip.write(0xE5);
    check(chip.getNoiseControl() == 5);
    chip.write(0x02);
    check(chip.getNoiseControl() == 2);
    chip.write(0xFA);
    check(chip.getAttenuation(3) == 10);
};

auto tResetState = test("SN76489/resetIsSilent") = []
{
    auto rig = SnRig {};

    for (auto channel = 0; channel < 4; ++channel)
        check(rig.chip.getAttenuation(channel) == 15);

    auto samples = renderFor(rig.scheduler, rig.chip, Time::fromMilliseconds(10));
    check(isConstant(samples) && samples[0] == 0);
};

auto tToneFrequency = test("SN76489/toneFrequencyIsClockOver32N") = []
{
    for (auto period: {0x0FE, 0x3FF, 0x020})
    {
        auto rig = SnRig {};
        setTone(rig.chip, 1, period);
        setAttenuation(rig.chip, 1, 0);

        auto samples = renderFor(rig.scheduler, rig.chip, Time::fromSeconds(1));
        auto expected = 3'579'545.0 / (32.0 * period);

        check(std::abs(measureFrequency(samples) - expected) < expected * 0.001);
        check(maximum(samples) > SN76489::volumes[0] - 50);
        check(minimum(samples) < 50);
    }
};

int stepsBetweenFlips(SN76489& chip, int maxSteps)
{
    auto first = chip.step();

    for (auto i = 1; i <= maxSteps; ++i)
        if (auto level = chip.step(); level != first)
        {
            // A flip: now measure the whole half period it starts.
            auto count = 1;

            while (chip.step() == level && count < maxSteps)
                ++count;

            return count;
        }

    return 0;
}

auto tZeroPeriod = test("SN76489/periodZeroIs1024OnTiAndHighOnSega") = []
{
    auto ti = SnRig {SN76489::sn76489()};
    setTone(ti.chip, 0, 0);
    setAttenuation(ti.chip, 0, 0);
    check(stepsBetweenFlips(ti.chip, 5000) == 1024);

    for (auto period: {0, 1})
    {
        auto sega = SnRig {SN76489::segaPsg()};
        setTone(sega.chip, 0, period);
        setAttenuation(sega.chip, 0, 4);

        auto samples =
            renderFor(sega.scheduler, sega.chip, Time::fromMilliseconds(5));
        check(isConstant(samples));
        check(samples[0] == SN76489::volumes[4]);
    }

    // Period 1 on the TI part flips every step: a half-level after averaging.
    auto tiOne = SnRig {SN76489::sn76489()};
    setTone(tiOne.chip, 0, 1);
    setAttenuation(tiOne.chip, 0, 0);
    check(stepsBetweenFlips(tiOne.chip, 10) == 1);

    auto samples = renderFor(tiOne.scheduler, tiOne.chip, Time::fromMilliseconds(5));
    check(std::abs(mean(samples) - SN76489::volumes[0] / 2.0) < 10.0);
};

// Counts noise shifts until the register returns to its seed.
int noisePeriod(SN76489::Options options, int control, int limit)
{
    auto rig = SnRig {options};

    // Tone 3 at period 1 flips every step (on the Sega part too, where only
    // its audible output is held), so it clocks the noise every other step.
    setTone(rig.chip, 2, 1);
    rig.chip.write(static_cast<std::uint8_t>(0xE0 | control | 0x03));

    auto seed = rig.chip.getNoiseShift();

    for (auto shift = 1; shift <= limit; ++shift)
    {
        rig.chip.step();
        rig.chip.step();

        if (rig.chip.getNoiseShift() == seed)
            return shift;
    }

    return 0;
}

auto tNoisePeriods = test("SN76489/noisePeriodsPerVariant") = []
{
    // TI: 15 bits tapped at 0 and 1, a maximal sequence.
    check(noisePeriod(SN76489::sn76489(), 0x04, 70'000) == 32'767);
    check(noisePeriod(SN76489::sn76489(), 0x00, 100) == 15);

    // Sega: 16 bits tapped at 0 and 3.
    check(noisePeriod(SN76489::segaPsg(), 0x04, 70'000) == 57'337);
    check(noisePeriod(SN76489::segaPsg(), 0x00, 100) == 16);
};

auto tNoiseSequence = test("SN76489/whiteNoiseFeedsTheParityOfItsTaps") = []
{
    auto rig = SnRig {SN76489::segaPsg()};
    setTone(rig.chip, 2, 1);
    rig.chip.write(0xE7);

    auto expected = 0x8000u;
    check(rig.chip.getNoiseShift() == expected);

    for (auto shift = 0; shift < 300; ++shift)
    {
        auto feedback =
            static_cast<unsigned>(std::popcount(expected & 0x0009u)) & 1u;
        expected = (expected >> 1) | (feedback << 15);

        rig.chip.step();
        rig.chip.step();
        check(rig.chip.getNoiseShift() == expected);
    }
};

auto tPeriodicNoise = test("SN76489/periodicNoiseIsOneHighBitInWidth") = []
{
    auto rig = SnRig {};
    setTone(rig.chip, 2, 1);
    rig.chip.write(0xE3);
    setAttenuation(rig.chip, 3, 0);

    // Bit 0 is high once every 15 shifts.
    auto highs = 0;

    for (auto shift = 0; shift < 150; ++shift)
    {
        rig.chip.step();
        rig.chip.step();
        highs += static_cast<int>(rig.chip.getNoiseShift() & 1u);
    }

    check(highs == 10);
};

auto tNoiseRates = test("SN76489/noiseShiftsAtClockOver512And1024And2048") = []
{
    for (auto rate = 0; rate < 3; ++rate)
    {
        auto rig = SnRig {};
        rig.chip.write(static_cast<std::uint8_t>(0xE4 | rate));

        auto shifts = 0;
        auto previous = rig.chip.getNoiseShift();
        auto stepsPerShift = 32 << rate;

        for (auto i = 0; i < stepsPerShift * 50; ++i)
        {
            rig.chip.step();

            if (rig.chip.getNoiseShift() != previous)
                ++shifts;

            previous = rig.chip.getNoiseShift();
        }

        check(shifts == 50);
    }
};

auto tNoiseFromTone3 = test("SN76489/noiseCanFollowToneThree") = []
{
    auto rig = SnRig {};
    setTone(rig.chip, 2, 40);
    rig.chip.write(0xE7);

    // One shift per tone 3 cycle: 2 * 40 steps.
    auto shifts = 0;
    auto previous = rig.chip.getNoiseShift();

    for (auto i = 0; i < 80 * 25; ++i)
    {
        rig.chip.step();

        if (rig.chip.getNoiseShift() != previous)
            ++shifts;

        previous = rig.chip.getNoiseShift();
    }

    check(shifts == 25);
};

auto tNoiseReset = test("SN76489/writingNoiseControlResetsTheRegister") = []
{
    auto rig = SnRig {};
    rig.chip.write(0xE4);

    for (auto i = 0; i < 1000; ++i)
        rig.chip.step();

    check(rig.chip.getNoiseShift() != 0x4000u);
    rig.chip.write(0x04);
    check(rig.chip.getNoiseShift() == 0x4000u);
};

auto tAttenuation = test("SN76489/attenuationIs2dBPerStep") = []
{
    for (auto i = 1; i < 15; ++i)
    {
        auto db = 20.0
                  * std::log10(static_cast<double>(SN76489::volumes[i - 1])
                               / SN76489::volumes[i]);
        check(std::abs(db - 2.0) < 0.05);
    }

    check(SN76489::volumes[15] == 0);
    check(SN76489::volumes[0] * 4 <= 32767);

    // On the Sega part a held tone shows the table directly.
    for (auto attenuation = 0; attenuation < 16; ++attenuation)
    {
        auto rig = SnRig {SN76489::segaPsg()};
        setTone(rig.chip, 0, 1);
        setAttenuation(rig.chip, 0, attenuation);

        auto samples = renderFor(rig.scheduler, rig.chip, Time::fromMilliseconds(2));
        check(isConstant(samples));
        check(samples[0] == SN76489::volumes[attenuation]);
    }
};

auto tReady = test("SN76489/readyIsLowFor32Clocks") = []
{
    auto rig = SnRig {};
    auto delay = rig.chip.getReadyDelay().getPicoseconds();

    // 32 / 3.579545 MHz = 8.9397 us.
    check(std::abs(delay - 8'939'700) < 1'000);
};

} // namespace
} // namespace SN76489Tests
