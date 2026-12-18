// AY-3-8910: tone frequencies from the datasheet formula, measured at the
// output; the 17-bit noise LFSR's period; all 16 envelope shapes in both step
// resolutions; the volume tables; the mixer's enable bits; register masks; the
// I/O ports per package; and the BDIR/BC1 bus protocol.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <array>
#include <cmath>
#include <string>

namespace AY8910Tests
{
using namespace nano;
using namespace SoundTestSupport;
using Emulate::AY8910;

namespace
{
constexpr auto ayClock = Clock::fromHz(2'000'000);

struct AyRig
{
    explicit AyRig(AY8910::Options options = {})
        : chip("ay", scheduler, ayClock, sampleRate, options)
    {
    }

    Scheduler scheduler;
    AY8910 chip;
};

// Tone A alone at full volume, the others silent.
void playToneA(AY8910& chip, int period)
{
    chip.writeRegister(0, static_cast<std::uint8_t>(period & 0xFF));
    chip.writeRegister(1, static_cast<std::uint8_t>(period >> 8));
    chip.writeRegister(7, 0b0011'1110);
    chip.writeRegister(8, 15);
}

auto tToneFrequency = test("AY8910/toneFrequencyFollowsTheDatasheet") = []
{
    for (auto period: {1000, 250, 71})
    {
        auto rig = AyRig {};
        playToneA(rig.chip, period);

        auto samples = renderFor(rig.scheduler, rig.chip, Time::fromSeconds(1));
        auto expected = 2'000'000.0 / (16.0 * period);

        check(samples.size() == sampleRate);
        check(std::abs(measureFrequency(samples) - expected) < expected * 0.001);
        check(minimum(samples) < 100);
        check(maximum(samples) > AY8910::volumes[15] - 100);
    }
};

auto tToneSteps = test("AY8910/toneFlipsEveryPeriodSteps") = []
{
    // Period 0 behaves as 1: the output flips on every divided clock.
    for (auto period: {0, 1, 5, 4095})
    {
        auto rig = AyRig {};
        playToneA(rig.chip, period);

        auto expected = period == 0 ? 1 : period;
        auto previous = rig.chip.step();
        auto flips = 0;
        auto sinceFlip = 0;
        auto regular = true;

        for (auto i = 0; i < expected * 8; ++i)
        {
            auto level = rig.chip.step();
            ++sinceFlip;

            if (level != previous)
            {
                regular = regular && (flips == 0 || sinceFlip == expected);
                ++flips;
                sinceFlip = 0;
            }

            previous = level;
        }

        check(regular);
        check(flips >= 7);
    }
};

auto tNoisePeriod = test("AY8910/noiseLfsrHasPeriod131071") = []
{
    auto rig = AyRig {};
    rig.chip.writeRegister(6, 1);

    // Period 1: one shift every two steps.
    auto seed = rig.chip.getNoiseShift();
    auto period = 0;

    for (auto shift = 1; shift <= 140'000 && period == 0; ++shift)
    {
        rig.chip.step();
        rig.chip.step();

        check(rig.chip.getNoiseShift() < (1u << 17));

        if (rig.chip.getNoiseShift() == seed)
            period = shift;
    }

    check(seed == 1u);
    check(period == 131'071);
};

auto tNoiseSequence = test("AY8910/noiseFeedsBitZeroXorBitThreeIntoBit16") = []
{
    auto rig = AyRig {};
    rig.chip.writeRegister(6, 1);

    auto expected = 1u;

    for (auto shift = 0; shift < 200; ++shift)
    {
        auto feedback = (expected ^ (expected >> 3)) & 1u;
        expected = (expected >> 1) | (feedback << 16);

        rig.chip.step();
        rig.chip.step();
        check(rig.chip.getNoiseShift() == expected);
    }
};

auto tNoiseRate = test("AY8910/noiseShiftsAtClockOver16TimesPeriod") = []
{
    auto rig = AyRig {};
    rig.chip.writeRegister(6, 31);

    auto shifts = 0;
    auto previous = rig.chip.getNoiseShift();

    // 62 divided steps per shift: clock / 8 / 62 = clock / (16 * 31).
    for (auto i = 0; i < 62 * 100; ++i)
    {
        rig.chip.step();

        if (rig.chip.getNoiseShift() != previous)
            ++shifts;

        previous = rig.chip.getNoiseShift();
    }

    check(shifts == 100);
};

// The envelope as the datasheet draws it: the first ramp's direction, then
// what follows it.
enum class After
{
    zero,
    top,
    repeat,
    alternate
};

struct Shape
{
    bool rising;
    After after;
};

Shape describeShape(int shape)
{
    if (shape < 4)
        return {false, After::zero};

    if (shape < 8)
        return {true, After::zero};

    constexpr std::array<Shape, 8> continuing {{
        {false, After::repeat},
        {false, After::zero},
        {false, After::alternate},
        {false, After::top},
        {true, After::repeat},
        {true, After::top},
        {true, After::alternate},
        {true, After::zero},
    }};

    return continuing[shape - 8];
}

eacp::Vector<int> expectedEnvelope(int shape, int steps, int length)
{
    auto description = describeShape(shape);
    auto top = steps - 1;
    auto levels = eacp::Vector<int> {};
    auto rising = description.rising;

    for (auto cycle = 0; levels.size() < length; ++cycle)
    {
        if (cycle > 0 && description.after != After::repeat
            && description.after != After::alternate)
        {
            levels.add(description.after == After::top ? top : 0);
            continue;
        }

        if (cycle > 0 && description.after == After::alternate)
            rising = !rising;

        for (auto i = 0; i < steps; ++i)
            levels.add(rising ? i : top - i);
    }

    levels.resize(length);
    return levels;
}

void checkEnvelopeShapes(bool fine)
{
    auto steps = fine ? 32 : 16;
    auto length = steps * 5;

    for (auto shape = 0; shape < 16; ++shape)
    {
        auto rig = AyRig {fine ? AY8910::ym2149() : AY8910::ay8910()};
        rig.chip.writeRegister(11, 1);
        rig.chip.writeRegister(12, 0);
        rig.chip.writeRegister(13, static_cast<std::uint8_t>(shape));

        // Period 1: the envelope steps on every other divided clock, or on
        // every one with the fine envelope.
        auto stepsPerLevel = fine ? 1 : 2;
        auto levels = eacp::Vector<int> {};
        levels.add(rig.chip.getEnvelopeLevel());

        while (levels.size() < length)
        {
            for (auto i = 0; i < stepsPerLevel; ++i)
                rig.chip.step();

            levels.add(rig.chip.getEnvelopeLevel());
        }

        check(levels == expectedEnvelope(shape, steps, length));
    }
}

auto tEnvelopeShapes =
    test("AY8910/everyEnvelopeShape16Steps") = [] { checkEnvelopeShapes(false); };

auto tEnvelopeShapesFine =
    test("AY8910/everyEnvelopeShape32Steps") = [] { checkEnvelopeShapes(true); };

auto tEnvelopeTiming = test("AY8910/envelopeRampTakes256TimesPeriodClocks") = []
{
    for (auto fine: {false, true})
    {
        auto rig = AyRig {fine ? AY8910::ym2149() : AY8910::ay8910()};
        rig.chip.writeRegister(11, 10);
        rig.chip.writeRegister(13, 0x0C);

        // A sawtooth repeating every 256 * 10 input clocks = 320 steps.
        auto top = fine ? 31 : 15;
        auto wraps = eacp::Vector<int> {};

        for (auto i = 1; i <= 320 * 4; ++i)
        {
            auto before = rig.chip.getEnvelopeLevel();
            rig.chip.step();

            if (before == top && rig.chip.getEnvelopeLevel() == 0)
                wraps.add(i);
        }

        check(wraps.size() == 4);
        check(wraps[1] - wraps[0] == 320);
        check(wraps[3] - wraps[2] == 320);
    }
};

auto tEnvelopeRestart = test("AY8910/writingTheShapeRestartsTheEnvelope") = []
{
    auto rig = AyRig {};
    rig.chip.writeRegister(11, 1);
    rig.chip.writeRegister(13, 0x0C);

    for (auto i = 0; i < 11; ++i)
        rig.chip.step();

    check(rig.chip.getEnvelopeLevel() != 0);

    rig.chip.writeRegister(13, 0x0C);
    check(rig.chip.getEnvelopeLevel() == 0);

    rig.chip.writeRegister(13, 0x00);
    check(rig.chip.getEnvelopeLevel() == 15);
};

double stepDb(int a, int b)
{
    return 20.0 * std::log10(static_cast<double>(b) / a);
}

auto tVolumeTables = test("AY8910/volumeTablesAreLogarithmic") = []
{
    check(AY8910::volumes[0] == 0);
    check(AY8910::fineVolumes[0] == 0);
    check(AY8910::volumes[15] * 3 <= 32767);

    for (auto i = 2; i < 16; ++i)
        check(std::abs(stepDb(AY8910::volumes[i - 1], AY8910::volumes[i]) - 3.0)
              < 0.1);

    for (auto i = 2; i < 32; ++i)
        check(std::abs(stepDb(AY8910::fineVolumes[i - 1], AY8910::fineVolumes[i])
                       - 1.5)
              < 0.1);

    // The two tables agree where they overlap.
    for (auto i = 1; i < 16; ++i)
        check(AY8910::fineVolumes[i * 2 + 1] == AY8910::volumes[i]);
};

auto tFixedLevels = test("AY8910/fixedAmplitudeIsAConstantWithMixerOff") = []
{
    for (auto fine: {false, true})
    {
        for (auto level = 0; level < 16; ++level)
        {
            auto rig = AyRig {fine ? AY8910::ym2149() : AY8910::ay8910()};
            rig.chip.writeRegister(7, 0x3F);
            rig.chip.writeRegister(9, static_cast<std::uint8_t>(level));

            auto samples =
                renderFor(rig.scheduler, rig.chip, Time::fromMilliseconds(5));
            auto expected =
                fine ? (level == 0 ? 0 : AY8910::fineVolumes[level * 2 + 1])
                     : AY8910::volumes[level];

            check(isConstant(samples));
            check(samples[0] == expected);
        }
    }
};

auto tEnvelopeVolume = test("AY8910/envelopeModeUsesTheEnvelopeLevel") = []
{
    auto rig = AyRig {};
    rig.chip.writeRegister(7, 0x3F);
    rig.chip.writeRegister(10, 0x10);
    rig.chip.writeRegister(13, 0x0D);

    // Shape 13 ramps up and holds at the top.
    renderFor(rig.scheduler, rig.chip, Time::fromMilliseconds(200));
    auto samples = renderFor(rig.scheduler, rig.chip, Time::fromMilliseconds(5));

    check(isConstant(samples));
    check(samples[0] == AY8910::volumes[15]);
};

double mixedMean(std::uint8_t mixer)
{
    auto rig = AyRig {};
    rig.chip.writeRegister(0, 100);
    rig.chip.writeRegister(6, 7);
    rig.chip.writeRegister(7, mixer);
    rig.chip.writeRegister(8, 15);

    return mean(renderFor(rig.scheduler, rig.chip, Time::fromSeconds(1)));
}

auto tMixer = test("AY8910/mixerBitsGateToneAndNoise") = []
{
    // Channels B and C have their tone and noise off at volume 0 throughout.
    auto full = static_cast<double>(AY8910::volumes[15]);

    auto both = mixedMean(0b0011'0110);
    auto toneOnly = mixedMean(0b0011'1110);
    auto noiseOnly = mixedMean(0b0011'0111);
    auto neither = mixedMean(0b0011'1111);

    check(std::abs(neither - full) < 1.0);
    check(std::abs(toneOnly - full / 2) < full * 0.01);
    check(std::abs(noiseOnly - full / 2) < full * 0.03);
    check(std::abs(both - full / 4) < full * 0.03);
};

auto tMixerChannels = test("AY8910/eachChannelHasItsOwnMixerBits") = []
{
    for (auto channel = 0; channel < 3; ++channel)
    {
        auto rig = AyRig {};
        rig.chip.writeRegister(7, static_cast<std::uint8_t>(0x3F & ~(1 << channel)));
        rig.chip.writeRegister(channel * 2, 125);
        rig.chip.writeRegister(8 + channel, 15);

        auto samples = renderFor(rig.scheduler, rig.chip, Time::fromSeconds(1));
        check(std::abs(measureFrequency(samples) - 1000.0) < 1.0);
    }
};

auto tRegisterMasks = test("AY8910/registersReadBackMasked") = []
{
    auto rig = AyRig {AY8910::ay8913()};

    for (auto index = 0; index < 16; ++index)
        rig.chip.writeRegister(index, 0xFF);

    for (auto index = 0; index < 16; ++index)
        check(rig.chip.readRegister(index) == AY8910::registerMasks[index]);

    check(AY8910::registerMasks[1] == 0x0F);
    check(AY8910::registerMasks[6] == 0x1F);
    check(AY8910::registerMasks[8] == 0x1F);
    check(AY8910::registerMasks[13] == 0x0F);
};

auto tPortsInput = test("AY8910/inputPortsReadThroughTheCallbacks") = []
{
    auto rig = AyRig {};
    rig.chip.readPortA = [] { return std::uint8_t {0x5A}; };
    rig.chip.readPortB = [] { return std::uint8_t {0xC3}; };

    check(rig.chip.readRegister(14) == 0x5A);
    check(rig.chip.readRegister(15) == 0xC3);

    // In output mode the latch reads back instead.
    rig.chip.writeRegister(14, 0x11);
    rig.chip.writeRegister(7, 0x40);
    check(rig.chip.readRegister(14) == 0x11);
    check(rig.chip.readRegister(15) == 0xC3);
};

auto tPortsOutput = test("AY8910/outputPortsWriteThroughTheCallbacks") = []
{
    auto rig = AyRig {};
    auto writtenA = eacp::Vector<int> {};
    auto writtenB = eacp::Vector<int> {};
    rig.chip.writePortA = [&](std::uint8_t value) { writtenA.add(value); };
    rig.chip.writePortB = [&](std::uint8_t value) { writtenB.add(value); };

    // Writes to an input port only latch; switching to output drives the
    // latch, and later writes go straight out.
    rig.chip.writeRegister(14, 0x12);
    rig.chip.writeRegister(15, 0x34);
    check(writtenA.empty() && writtenB.empty());

    rig.chip.writeRegister(7, 0x80);
    check(writtenA.empty());
    check(writtenB == eacp::Vector<int> {0x34});

    rig.chip.writeRegister(7, 0xC0);
    check(writtenA == eacp::Vector<int> {0x12});

    rig.chip.writeRegister(14, 0x56);
    rig.chip.writeRegister(7, 0xC0);
    check(writtenA == eacp::Vector<int> {0x12, 0x56});
    check(writtenB == eacp::Vector<int> {0x34});
};

auto tPortsPerPackage = test("AY8910/packagesBondOutTheirPorts") = []
{
    auto calls = 0;
    auto connect = [&](AY8910& chip)
    {
        chip.readPortA = [&]
        {
            ++calls;
            return std::uint8_t {0x01};
        };
        chip.readPortB = [&]
        {
            ++calls;
            return std::uint8_t {0x02};
        };
        chip.writePortA = [&](std::uint8_t) { ++calls; };
        chip.writePortB = [&](std::uint8_t) { ++calls; };
    };

    auto ay8912 = AyRig {AY8910::ay8912()};
    connect(ay8912.chip);
    check(ay8912.chip.readRegister(14) == 0x01);
    check(ay8912.chip.readRegister(15) == 0x00);
    ay8912.chip.writeRegister(7, 0xC0);
    check(calls == 2);

    calls = 0;
    auto ay8913 = AyRig {AY8910::ay8913()};
    connect(ay8913.chip);
    ay8913.chip.writeRegister(14, 0x77);
    check(ay8913.chip.readRegister(14) == 0x77);
    ay8913.chip.writeRegister(7, 0xC0);
    check(calls == 0);
};

auto tBus = test("AY8910/busControlLatchesWritesAndReads") = []
{
    auto rig = AyRig {};

    // BDIR BC1 = 11 latches the address, 10 writes, 01 reads, 00 floats.
    check(rig.chip.busAccess(true, true, 0x02) == 0xFF);
    check(rig.chip.busAccess(true, false, 0xAB) == 0xFF);
    check(rig.chip.busAccess(false, true) == 0xAB);
    check(rig.chip.busAccess(false, false) == 0xFF);
    check(rig.chip.readRegister(2) == 0xAB);

    rig.chip.busAccess(true, true, 0x03);
    rig.chip.busAccess(true, false, 0xFF);
    check(rig.chip.busAccess(false, true) == 0x0F);

    rig.chip.writeAddress(0x08);
    rig.chip.writeData(0x1F);
    check(rig.chip.readData() == 0x1F);
};

auto tChipAddress = test("AY8910/upperAddressNibbleSelectsTheChip") = []
{
    auto rig = AyRig {};
    rig.chip.writeRegister(0, 0x11);

    rig.chip.writeAddress(0x10);
    rig.chip.writeData(0x99);
    check(rig.chip.readData() == 0xFF);
    check(rig.chip.readRegister(0) == 0x11);

    auto options = AY8910::ay8910();
    options.chipAddress = 1;
    auto other = AyRig {options};
    other.chip.writeAddress(0x10);
    other.chip.writeData(0x99);
    check(other.chip.readData() == 0x99);
};

} // namespace
} // namespace AY8910Tests
