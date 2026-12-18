// YM2151: the log-sine and exponent tables, the DAC's floating-point format,
// note frequencies from KC/KF with DT1/DT2/MUL, envelope rates, timers A and
// B with the status flags and IRQ line, the busy flag, CSM, the CT pins and
// noise; then the output against reference streams from Nuked-OPM (bit-exact
// hashes where we match, error metrics where we do not), a golden hash, and a
// save state that replays the same audio.

#include "Common.h"
#include "YM2151Reference.h"

#include <Emulate/Sound/YM2151.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <utility>

namespace YM2151Tests
{
using namespace nano;
using namespace SoundTestSupport;
using Emulate::Machine;
using Emulate::MachineInfo;
using Emulate::YM2151;

namespace
{
constexpr auto ymClock = Clock::fromHz(3'579'545);
constexpr auto nativeRate = 3'579'545.0 / 64.0;

struct YmRig
{
    Scheduler scheduler;
    YM2151 chip {"ym", scheduler, ymClock, sampleRate};
};

// The time sample `index` of the chip's clock / 64 starts.
Time sampleTime(std::int64_t index)
{
    return Clock::fromHz(3'579'545, 64).timeOf(index);
}

double hzOf(std::uint32_t increment)
{
    return increment * nativeRate / (1 << 20);
}

// One operator (C2 of channel 0) alone at full volume: algorithm 7, the
// others silent, instant attack, no decay.
void playSine(YM2151& chip, int keyCode, int keyFraction = 0, int multiple = 1)
{
    chip.writeRegister(0x20, 0xC7);
    chip.writeRegister(0x28, static_cast<std::uint8_t>(keyCode));
    chip.writeRegister(0x30, static_cast<std::uint8_t>(keyFraction << 2));

    for (auto slot: {0, 8, 16})
        chip.writeRegister(0x60 + slot, 0x7F);

    chip.writeRegister(0x58, static_cast<std::uint8_t>(multiple));
    chip.writeRegister(0x78, 0x00);
    chip.writeRegister(0x98, 0x1F);
    chip.writeRegister(0xF8, 0x0F);
    chip.writeRegister(0x08, 0x40);
}

// Tables ----------------------------------------------------------------------

auto tLogSin = test("YM2151/logSinTableFollowsTheFormula") = []
{
    auto& table = YM2151::getLogSinTable();

    // -log2(sin((i + 1/2) / 256 * pi / 2)) * 256, 12 bits.
    check(table[0] == 2137);
    check(table[127] == 129);
    check(table[255] == 0);

    for (auto i = 1; i < 256; ++i)
        check(table[i] <= table[i - 1]);

    for (auto i = 0; i < 256; i += 17)
    {
        auto angle = (i + 0.5) / 256.0 * 3.14159265358979323846 / 2.0;
        check(table[i] == std::lround(-std::log2(std::sin(angle)) * 256.0));
    }
};

auto tExp = test("YM2151/expTableFollowsTheFormula") = []
{
    auto& table = YM2151::getExpTable();

    // (2^(i / 256) - 1) * 1024, 10 bits.
    check(table[0] == 0);
    check(table[128] == 424);
    check(table[255] == 1018);

    for (auto i = 1; i < 256; ++i)
        check(table[i] >= table[i - 1]);
};

auto tOperatorOutput = test("YM2151/operatorOutputIs14BitSigned") = []
{
    // Phase 0 sits half a step into the quarter wave; 256 is the peak.
    check(YM2151::operatorOutput(0, 0) == 25);
    check(YM2151::operatorOutput(256, 0) == 8168);
    check(YM2151::operatorOutput(512, 0) == -25);
    check(YM2151::operatorOutput(768, 0) == -8168);

    // 128 attenuation steps (12 dB, 0.09375 dB each) is a quarter.
    check(YM2151::operatorOutput(256, 128) == 2042);
    check(YM2151::operatorOutput(256, 1023) == 0);
};

auto tDac = test("YM2151/dacKeepsTenMantissaBits") = []
{
    // A 10-bit mantissa and an exponent: louder values lose low bits.
    check(YM2151::dacOutput(511) == 511);
    check(YM2151::dacOutput(-512) == -512);
    check(YM2151::dacOutput(513) == 512);
    check(YM2151::dacOutput(1023) == 1022);
    check(YM2151::dacOutput(8168) == 8160);
    check(YM2151::dacOutput(-8168) == -8176);
    check(YM2151::dacOutput(40'000) == 32704);
    check(YM2151::dacOutput(-40'000) == -32768);
};

// Pitch -----------------------------------------------------------------------

auto tNoteA = test("YM2151/keyCode4AIsA440") = []
{
    auto increment = YM2151::phaseIncrement(0x4A, 0, 0, 1);

    check(increment == 8248);
    check(std::abs(hzOf(increment) - 440.0) < 0.1);
};

auto tOctaves = test("YM2151/octavesDoubleTheFrequency") = []
{
    for (auto note: {0x0, 0x5, 0xA, 0xE})
        for (auto octave = 2; octave < 7; ++octave)
            check(YM2151::phaseIncrement(((octave + 1) << 4) | note, 0, 0, 1)
                  == 2 * YM2151::phaseIncrement((octave << 4) | note, 0, 0, 1));
};

auto tSemitones = test("YM2151/notesAndFractionsAreEqualTempered") = []
{
    // Codes 0-2, 4-6, 8-10, 12-14 are C# to C; 3, 7, 11, 15 repeat the next.
    constexpr int codes[] = {0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14};
    auto base = static_cast<double>(YM2151::phaseIncrement(0x40, 0, 0, 1));

    for (auto i = 0; i < 12; ++i)
    {
        auto increment = YM2151::phaseIncrement(0x40 | codes[i], 0, 0, 1);
        check(std::abs(increment / base / std::exp2(i / 12.0) - 1.0) < 0.001);
    }

    check(YM2151::phaseIncrement(0x43, 0, 0, 1) == YM2151::phaseIncrement(0x44, 0, 0, 1));

    // KF: 64 steps a semitone.
    auto a = static_cast<double>(YM2151::phaseIncrement(0x4A, 0, 0, 1));
    auto quarter = YM2151::phaseIncrement(0x4A, 32, 0, 1);
    check(std::abs(quarter / a / std::exp2(1.0 / 24.0) - 1.0) < 0.001);
};

auto tDetune2 = test("YM2151/dt2RaisesByItsCents") = []
{
    auto a = static_cast<double>(YM2151::basePhaseIncrement(0x3A, 0));
    constexpr int steps[] = {384, 500, 608};
    constexpr double cents[] = {600, 781, 950};

    for (auto i = 0; i < 3; ++i)
    {
        auto raised = YM2151::basePhaseIncrement(0x3A, steps[i]);
        check(std::abs(1200.0 * std::log2(raised / a) - cents[i]) < 3.0);
    }

    // Past the top of the range the pitch holds at the highest note.
    check(YM2151::basePhaseIncrement(0x7E, 63 + 608)
          == YM2151::basePhaseIncrement(0x7E, 63));
};

auto tMultipleDetune1 = test("YM2151/mulMultipliesAndDt1Offsets") = []
{
    auto base = YM2151::phaseIncrement(0x4A, 0, 0, 1);

    check(YM2151::phaseIncrement(0x4A, 0, 0, 0) == base / 2);
    check(YM2151::phaseIncrement(0x4A, 0, 0, 7) == base * 7);

    // Key code 0x6A (octave 6, A) is DT1 row 26: +19 for DT1 3, -19 for 7.
    auto high = YM2151::phaseIncrement(0x6A, 0, 0, 1);
    check(YM2151::phaseIncrement(0x6A, 0, 3, 1) == high + 19);
    check(YM2151::phaseIncrement(0x6A, 0, 7, 1) == high - 19);
    check(YM2151::phaseIncrement(0x6A, 0, 4, 1) == high);
};

auto tRenderedPitch = test("YM2151/renderedSineHasTheKeyCodesFrequency") = []
{
    for (auto keyCode: {0x2A, 0x4A, 0x55})
    {
        auto rig = YmRig {};
        playSine(rig.chip, keyCode);

        auto samples = renderFor(rig.scheduler, rig.chip, Time::fromSeconds(1));
        auto expected = hzOf(YM2151::phaseIncrement(keyCode, 0, 0, 1));

        check(samples.size() == sampleRate);
        check(std::abs(measureFrequency(samples) - expected) < expected * 0.0005);
        check(maximum(samples) > 8000);
    }
};

// Envelope --------------------------------------------------------------------

auto tIncrements = test("YM2151/envelopeIncrementsPerRate") = []
{
    // The increments over 8 updates, and how often below 48 updates come.
    auto sum = [](int rate, std::uint32_t stride)
    {
        auto total = 0;

        for (auto i = 0u; i < 8; ++i)
            total += YM2151::envelopeIncrement(rate, i * stride);

        return total;
    };

    check(sum(0, 1 << 11) == 0);
    check(sum(1, 1 << 11) == 0);

    for (auto rate = 2; rate < 48; ++rate)
    {
        auto shift = 11 - rate / 4;
        check(sum(rate, 1u << shift) == 4 + rate % 4);

        // Between updates nothing changes.
        if (shift > 0)
            check(YM2151::envelopeIncrement(rate, 1) == 0);
    }

    constexpr int fastSums[] = {8, 10, 12, 14};

    for (auto rate = 48; rate < 60; ++rate)
        check(sum(rate, 1) == fastSums[rate % 4] << (rate / 4 - 12));

    for (auto rate = 60; rate < 64; ++rate)
        check(sum(rate, 1) == 64);
};

// Samples from key on until an operator's envelope reaches `level`, with the
// rate set through D1R = D2R (no first-decay stop) or AR.
int samplesToLevel(int ar, int decay, int keyScale, int keyCode, int level, bool rising)
{
    auto rig = YmRig {};
    auto& chip = rig.chip;
    chip.writeRegister(0x20, 0xC7);
    chip.writeRegister(0x28, static_cast<std::uint8_t>(keyCode));
    chip.writeRegister(0x98, static_cast<std::uint8_t>((keyScale << 6) | ar));
    chip.writeRegister(0xB8, static_cast<std::uint8_t>(decay));
    chip.writeRegister(0xD8, static_cast<std::uint8_t>(decay));
    chip.writeRegister(0xF8, 0xFF);
    chip.writeRegister(0x08, 0x40);

    for (auto n = 1; n < 20'000'000; ++n)
    {
        chip.step();
        auto value = chip.getEnvelopeLevel(24);

        if (rising ? value >= level : value <= level)
            return n;
    }

    return -1;
}

auto tDecayRates = test("YM2151/decayTakesTheRatesTime") = []
{
    // Key code 0x0A with KS 0 adds nothing: rate = 2 * D1R. The envelope
    // ticks every 3 samples; below rate 48 it moves on 1 tick in
    // 2^(11 - rate / 4), by (4 + rate % 4) / 8 on average.
    for (auto decay: {6, 10, 15, 21, 23})
    {
        auto rate = decay * 2;
        auto perTick = (4.0 + rate % 4) / 8.0 / (1 << (11 - rate / 4));
        auto expected = 960.0 / perTick * 3.0;
        auto measured = samplesToLevel(31, decay, 0, 0x0A, 960, true);

        check(std::abs(measured - expected) < expected * 0.02);
    }

    // From 48 up, every tick: 1-2, 2-4, 4-8, then 8.
    for (auto decay: {24, 26, 28, 30})
    {
        constexpr double fastAverage[] = {8, 10, 12, 14};
        auto rate = decay * 2;
        auto perTick = fastAverage[rate % 4] / 8.0 * (1 << std::min(rate / 4 - 12, 3));
        auto expected = 960.0 / perTick * 3.0;
        auto measured = samplesToLevel(31, decay, 0, 0x0A, 960, true);

        check(std::abs(measured - expected) < expected * 0.02 + 3);
    }
};

auto tKeyScaling = test("YM2151/keyScalingSpeedsUpHighNotes") = []
{
    // KS 3 adds the whole key code (31 at the top) to the rate, KS 0 an
    // eighth of it: the high note decays far faster.
    auto low = samplesToLevel(31, 8, 3, 0x0A, 480, true);
    auto high = samplesToLevel(31, 8, 3, 0x7E, 480, true);
    auto unscaled = samplesToLevel(31, 8, 0, 0x7E, 480, true);

    check(high * 10 < low);
    check(high < unscaled);
};

auto tAttack = test("YM2151/attackIsExponentialAndInstantAtTheTop") = []
{
    // Rates 62-63 jump straight to full volume.
    check(samplesToLevel(31, 0, 0, 0x7E, 0, false) == 1);

    // Slower attack rates curve toward 0, faster ones get there sooner.
    auto previous = 1 << 30;

    for (auto ar: {10, 14, 18, 22, 26})
    {
        auto samples = samplesToLevel(ar, 0, 0, 0x0A, 0, false);
        check(samples > 0 && samples < previous);
        previous = samples;
    }
};

auto tSustainLevel = test("YM2151/firstDecayStopsAtD1L") = []
{
    // D1R fast, D2R 0: the level holds at D1L * 32 (D1L 15 is 93 dB).
    for (auto d1l: {1, 4, 15})
    {
        auto rig = YmRig {};
        auto& chip = rig.chip;
        chip.writeRegister(0x98, 0x1F);
        chip.writeRegister(0xB8, 0x1C);
        chip.writeRegister(0xD8, 0x00);
        chip.writeRegister(0xF8, static_cast<std::uint8_t>(d1l << 4));
        chip.writeRegister(0x08, 0x40);

        for (auto n = 0; n < 20'000; ++n)
            chip.step();

        auto target = d1l == 15 ? 992 : d1l * 32;
        check(chip.getEnvelopeLevel(24) >= target);
        check(chip.getEnvelopeLevel(24) < target + 16);
    }
};

// Timers and bus ---------------------------------------------------------------

void loadTimerA(YM2151& chip, int na, std::uint8_t control)
{
    chip.writeRegister(0x10, static_cast<std::uint8_t>(na >> 2));
    chip.writeRegister(0x11, static_cast<std::uint8_t>(na & 3));
    chip.writeRegister(0x14, control);
}

auto tTimerA = test("YM2151/timerAOverflowsEvery64TimesTheCount") = []
{
    // TA = 64 * (1024 - NA) / clock: NA 1000 is 24 samples.
    for (auto na: {1000, 1023, 0, 512})
    {
        auto rig = YmRig {};
        auto irqs = 0;
        rig.chip.irqChanged = [&](bool asserted) { irqs += asserted ? 1 : 0; };

        loadTimerA(rig.chip, na, 0x05);
        auto period = 1024 - na;

        rig.scheduler.runUntil(sampleTime(period) - Time::fromPicoseconds(1));
        check((rig.chip.readStatus() & 0x01) == 0);
        check(!rig.chip.isIrqAsserted());

        rig.scheduler.runUntil(sampleTime(period));
        check((rig.chip.readStatus() & 0x03) == 0x01);
        check(rig.chip.isIrqAsserted());
        check(irqs == 1);

        // The flag holds until reset; the timer keeps reloading.
        rig.chip.writeRegister(0x14, 0x15);
        check(rig.chip.readStatus() == 0);
        check(!rig.chip.isIrqAsserted());

        rig.scheduler.runUntil(sampleTime(2 * period) - Time::fromPicoseconds(1));
        check(rig.chip.readStatus() == 0);
        rig.scheduler.runUntil(sampleTime(2 * period));
        check(rig.chip.readStatus() == 0x01);
        check(irqs == 2);

        auto expected = 64.0 * (1024 - na) / 3'579'545.0 * 1e12;
        check(std::abs(sampleTime(period).getPicoseconds() - expected) < 1.0);
    }
};

auto tTimerB = test("YM2151/timerBOverflowsEvery1024TimesTheCount") = []
{
    // TB = 1024 * (256 - NB) / clock, counted on a free-running clock / 1024:
    // the first overflow comes within one count of that, the rest exactly.
    for (auto nb: {0xFE, 0xC0, 0x00})
    {
        auto rig = YmRig {};
        auto overflows = eacp::Vector<std::int64_t> {};

        rig.chip.writeRegister(0x12, static_cast<std::uint8_t>(nb));
        rig.chip.writeRegister(0x14, 0x0A);

        auto period = 16 * (256 - nb);

        for (auto sample = 1; overflows.size() < 3; ++sample)
        {
            rig.scheduler.runUntil(sampleTime(sample));

            if ((rig.chip.readStatus() & 0x02) != 0)
            {
                overflows.add(sample);
                rig.chip.writeRegister(0x14, 0x2A);
            }
        }

        check(overflows[0] <= period && overflows[0] > period - 16);
        check(overflows[1] - overflows[0] == period);
        check(overflows[2] - overflows[1] == period);
    }
};

auto tTimerFlags = test("YM2151/flagsNeedIrqEnableAndResetClearsThem") = []
{
    auto rig = YmRig {};
    auto& chip = rig.chip;
    auto line = false;
    chip.irqChanged = [&](bool asserted) { line = asserted; };

    // Running without IRQ enable sets no flag.
    loadTimerA(chip, 1023, 0x01);
    rig.scheduler.runUntil(sampleTime(10));
    check(chip.readStatus() == 0);
    check(!line);

    // Enabling it raises the flag on the next overflow, and IRQ with it.
    chip.writeRegister(0x14, 0x05);
    rig.scheduler.runUntil(sampleTime(12));
    check(chip.readStatus() == 0x01);
    check(line);

    // Disabling the enable keeps the flag; a flag reset clears it and IRQ.
    chip.writeRegister(0x14, 0x01);
    rig.scheduler.runUntil(sampleTime(14));
    check(chip.readStatus() == 0x01);
    check(line);

    chip.writeRegister(0x14, 0x31);
    check(chip.readStatus() == 0);
    check(!line);

    // Clearing the load bit stops the timer.
    chip.writeRegister(0x14, 0x04);
    rig.scheduler.runUntil(sampleTime(40));
    check(chip.readStatus() == 0);
};

auto tBusy = test("YM2151/busyFollowsADataWriteFor64Clocks") = []
{
    auto rig = YmRig {};
    auto& chip = rig.chip;
    auto clock = Clock::fromHz(3'579'545);

    rig.scheduler.runUntil(clock.timeOf(1000));
    chip.write(0, 0x20);
    check(chip.read(1) == 0);

    chip.write(1, 0xC7);
    check(chip.read(1) == 0x80);
    check(chip.getRegister(0x20) == 0xC7);

    rig.scheduler.runUntil(clock.timeOf(1000 + 63));
    check(chip.readStatus() == 0x80);
    rig.scheduler.runUntil(clock.timeOf(1000 + 64));
    check(chip.readStatus() == 0);
};

auto tCsm = test("YM2151/csmKeysEveryOperatorOnTimerA") = []
{
    auto rig = YmRig {};
    auto& chip = rig.chip;

    for (auto slot = 0; slot < YM2151::numOperators; ++slot)
    {
        chip.writeRegister(0x80 + slot, 0x1F);
        chip.writeRegister(0xE0 + slot, 0x0F);
    }

    loadTimerA(chip, 1000, 0x81);
    renderUntil(rig.scheduler, chip, sampleTime(23));
    check(chip.getEnvelopeLevel(0) == 1023);

    // The overflow at sample 24 keys everything on for one sample, then
    // off again: the envelopes jump to 0 and release.
    renderUntil(rig.scheduler, chip, sampleTime(26));

    for (auto slot = 0; slot < YM2151::numOperators; ++slot)
        check(chip.getEnvelopeLevel(slot) < 64);
};

auto tControlPins = test("YM2151/ctPinsFollowRegister1B") = []
{
    auto rig = YmRig {};
    auto changes = eacp::Vector<int> {};
    rig.chip.controlPinsChanged = [&](bool ct1, bool ct2)
    { changes.add((ct1 ? 1 : 0) | (ct2 ? 2 : 0)); };

    rig.chip.writeRegister(0x1B, 0x02);
    check(changes.empty());

    rig.chip.writeRegister(0x1B, 0x42);
    check(rig.chip.getCT1() && !rig.chip.getCT2());
    rig.chip.writeRegister(0x1B, 0xC2);
    rig.chip.writeRegister(0x1B, 0x80);

    check(changes == eacp::Vector<int> {1, 3, 2});
    check(!rig.chip.getCT1() && rig.chip.getCT2());

    rig.chip.reset();
    check(changes == eacp::Vector<int> {1, 3, 2, 0});
};

// Noise -----------------------------------------------------------------------

// The noise channel (channel 8's C2) at full volume, by NFRQ.
Samples noiseRun(int frequency)
{
    auto rig = YmRig {};
    auto& chip = rig.chip;
    chip.writeRegister(0x27, 0xC7);

    for (auto slot: {7, 15, 23})
        chip.writeRegister(0x60 + slot, 0x7F);

    chip.writeRegister(0x9F, 0x1F);
    chip.writeRegister(0xFF, 0x0F);
    chip.writeRegister(0x0F, static_cast<std::uint8_t>(0x80 | frequency));
    chip.writeRegister(0x08, 0x47);

    auto samples = Samples {};

    for (auto n = 0; n < 20'000; ++n)
    {
        chip.step();
        samples.add(static_cast<std::int16_t>(chip.getLeft()));
    }

    return samples;
}

auto tNoise = test("YM2151/noiseIsASquareOfTheLfsrAtNfrqRate") = []
{
    // As measured on the reference: +2040 / -2044 at full volume, runs in
    // multiples of (32 - NFRQ) / 2 samples.
    for (auto [frequency, run]: {std::pair {0, 16}, std::pair {10, 11}})
    {
        auto samples = noiseRun(frequency);
        auto length = 1;
        auto runs = 0;
        auto runsOk = true;
        auto levelsOk = true;

        for (auto i = 101; i < samples.size(); ++i)
        {
            levelsOk = levelsOk && (samples[i] == 2040 || samples[i] == -2044);

            if (samples[i] == samples[i - 1])
            {
                ++length;
                continue;
            }

            // The first run started before the window: only whole ones count.
            if (runs++ > 0)
                runsOk = runsOk && length % run == 0;

            length = 1;
        }

        check(runs > 100);

        check(levelsOk);
        check(runsOk);
    }

    // The bit stream obeys x^17 + x^14 + 1: s[n] = s[n - 14] ^ s[n - 17].
    auto samples = noiseRun(0);
    auto bits = eacp::Vector<int> {};

    for (auto i = 1000; i < samples.size(); i += 16)
        bits.add(samples[i] > 0 ? 1 : 0);

    auto follows = true;

    for (auto n = 17; n < bits.size(); ++n)
        follows = follows && bits[n] == (bits[n - 14] ^ bits[n - 17]);

    check(follows);
};

// Reference comparison --------------------------------------------------------

struct Stereo
{
    Samples left;
    Samples right;
};

// Runs a reference script the way the reference driver does: 64 samples
// after reset, then each write followed by 4 samples, each "+N" N samples.
Stereo runScript(std::string_view script)
{
    auto rig = YmRig {};
    auto& chip = rig.chip;
    auto out = Stereo {};

    auto emit = [&]
    {
        chip.step();
        out.left.add(static_cast<std::int16_t>(chip.getLeft()));
        out.right.add(static_cast<std::int16_t>(chip.getRight()));
    };

    for (auto i = 0; i < YM2151Reference::preambleSamples; ++i)
        chip.step();

    while (!script.empty())
    {
        auto end = script.find(' ');
        auto token = script.substr(0, end);
        script = end == std::string_view::npos ? std::string_view {}
                                                : script.substr(end + 1);

        auto number = [&](std::string_view text, int base)
        {
            auto value = 0;

            for (auto c: text)
                value = value * base + (c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);

            return value;
        };

        if (token[0] == '+')
        {
            for (auto i = number(token.substr(1), 10); i > 0; --i)
                emit();

            continue;
        }

        chip.writeRegister(number(token.substr(0, 2), 16),
                           static_cast<std::uint8_t>(number(token.substr(2, 2), 16)));

        for (auto i = 0; i < YM2151Reference::samplesPerWrite; ++i)
            emit();
    }

    return out;
}

Samples firstSamples(const Samples& samples, int count)
{
    auto result = Samples {};

    for (auto i = 0; i < count && i < samples.size(); ++i)
        result.add(samples[i]);

    return result;
}

auto tReferenceExact = test("YM2151/matchesTheReferenceBitForBit") = []
{
    // Pitch across the key fractions and the top octave, every algorithm,
    // feedback, panning, all four envelope stages with key scaling and
    // retrigger, the LFO's AM on three waveforms and at a fast rate, PM on
    // the triangle at two sensitivities, and the accumulators clipping.
    for (auto& reference: YM2151Reference::exactCases)
    {
        auto out = runScript(reference.script);
        auto left = hashOf(firstSamples(out.left, reference.length));
        auto right = hashOf(firstSamples(out.right, reference.length));

        if (left != reference.leftHash || right != reference.rightHash)
            std::printf("YM2151 reference %s differs\n", reference.name);

        check(left == reference.leftHash);
        check(right == reference.rightHash);
    }
};

struct ErrorMetrics
{
    double exact = 0.0;
    int maxError = 0;
    double snr = 0.0;
};

ErrorMetrics measure(const std::array<std::int16_t, YM2151Reference::tailSamples>& expected,
                     const Samples& ours,
                     int end)
{
    auto metrics = ErrorMetrics {};
    auto signal = 0.0;
    auto noise = 0.0;
    auto matches = 0;
    auto start = end - YM2151Reference::tailSamples;

    for (auto i = 0; i < YM2151Reference::tailSamples; ++i)
    {
        auto reference = static_cast<int>(expected[i]);
        auto error = reference - ours[start + i];
        matches += error == 0 ? 1 : 0;
        metrics.maxError = std::max(metrics.maxError, std::abs(error));
        signal += double(reference) * reference;
        noise += double(error) * error;
    }

    metrics.exact = matches / double(YM2151Reference::tailSamples);
    metrics.snr = noise == 0.0 ? 99.0 : 10.0 * std::log10(signal / noise);
    return metrics;
}

auto tReferenceMeasured = test("YM2151/differencesFromTheReferenceAreBounded") = []
{
    // Known gaps, measured over each stream's last 256 left samples (the
    // drift is worst there) and held to their current level:
    //   mix_all  everything at once. It holds the LFO with the sawtooth
    //            selected and switches to the triangle after the release,
    //            whose phase then depends on where in the 8-sample block the
    //            hold ended (not modelled), and channel 7 plays the unused
    //            note code 15 with vibrato, which the die turns into a near
    //            zero pitch when the vibrato carries past the note (not
    //            modelled either).
    struct Bound
    {
        std::string_view name;
        double minSnr;
    };

    // At the last measurement: mix_all 33.1 dB.
    constexpr Bound bounds[] = {{"mix_all", 30.0}};

    for (auto& reference: YM2151Reference::measuredCases)
    {
        auto out = runScript(reference.script);
        auto metrics = measure(reference.leftTail, out.left, reference.length);

        std::printf("YM2151 vs reference %-10s exact %5.1f%%  max error %5d  SNR %5.1f dB\n",
                    reference.name,
                    metrics.exact * 100.0,
                    metrics.maxError,
                    metrics.snr);

        for (auto& bound: bounds)
            if (bound.name == reference.name)
                check(metrics.snr >= bound.minSnr);
    }
};

// Regression ------------------------------------------------------------------

// Fixed: the same on every platform and compiler. A deliberate change to the
// chip's output updates it. Last updated for the die's frequency numbers, the
// LFO's clocking, waveforms and PM timing, and the accumulators' latch points,
// which brought six more reference streams to bit exactness.
constexpr auto expectedHash = std::uint64_t {0x03fe1e806f0d922b};

auto tGoldenHash = test("YM2151/audioHashIsFixed") = []
{
    // Pseudo-random writes to every sound register (not the timers or test
    // register), rendered at 48 kHz through the scheduler.
    auto rig = YmRig {};
    auto samples = Samples {};
    auto value = 2151u;

    for (auto i = 0; i < 600; ++i)
    {
        value = value * 1'664'525u + 1'013'904'223u;
        auto reg = static_cast<int>(value >> 24);

        if (reg < 0x20 && reg != 0x08 && reg != 0x0F && reg != 0x18 && reg != 0x19
            && reg != 0x1B)
            reg = 0x08;

        rig.chip.writeRegister(reg, static_cast<std::uint8_t>(value >> 8));

        for (auto sample: renderFor(rig.scheduler, rig.chip, Time::fromMicroseconds(1'777)))
            samples.add(sample);
    }

    auto hash = hashOf(samples);
    std::printf("YM2151 golden hash %016llx\n", static_cast<unsigned long long>(hash));

    check(isConstant(samples) == false);
    check(hash == expectedHash);
};

// Save state ------------------------------------------------------------------

MachineInfo makeInfo()
{
    auto info = MachineInfo {};
    info.name = "ym2151";
    info.width = 4;
    info.height = 4;
    info.frameRate = Clock::fromHz(60);
    info.sampleRate = sampleRate;
    info.numChannels = 1;
    return info;
}

// The note a sound driver plays next, kept in the save state.
class NoteCounter : public Emulate::Device
{
public:
    NoteCounter()
        : Device("notes")
    {
    }

    void reset() override { note = 0; }
    void reflect(Miro::Reflector& ref) override { MIRO_FIELDS(ref, note) }

    std::uint32_t note = 0;
};

class YmMachine : public Machine
{
public:
    YmMachine()
        : Machine(makeInfo())
    {
        addDevice(notes);
        addSound(ym, 128);
        ym.irqChanged = [this](bool asserted)
        {
            if (asserted)
                onIrq();
        };

        ym.writeRegister(0x10, 0xC0);
        ym.writeRegister(0x14, 0x15);

        for (auto channel = 0; channel < YM2151::numChannels; ++channel)
        {
            ym.writeRegister(0x20 + channel, static_cast<std::uint8_t>(0xC0 | channel));

            for (auto op = 0; op < 4; ++op)
            {
                auto slot = op * 8 + channel;
                ym.writeRegister(0x40 + slot, static_cast<std::uint8_t>(op + 1));
                ym.writeRegister(0x60 + slot, static_cast<std::uint8_t>(20 + op * 8));
                ym.writeRegister(0x80 + slot, 0x14);
                ym.writeRegister(0xA0 + slot, 0x86);
                ym.writeRegister(0xE0 + slot, 0x47);
            }
        }

        ym.writeRegister(0x18, 0xD0);
        ym.writeRegister(0x19, 0xA0);
        ym.writeRegister(0x38, 0x52);
    }

    NoteCounter notes;
    YM2151 ym {"ym", getScheduler(), ymClock, sampleRate};

private:
    // Timer A's interrupt plays the next note, as a sound driver would.
    void onIrq()
    {
        auto note = notes.note++;
        auto channel = static_cast<int>(note % 8);
        auto keys = (note & 4) != 0 ? 0x78 : 0x00;

        ym.writeRegister(0x14, 0x15);
        ym.writeRegister(0x28 + channel, static_cast<std::uint8_t>(0x20 + (note * 7) % 0x58));
        ym.writeRegister(0x08, static_cast<std::uint8_t>(keys | channel));
    }
};

eacp::Vector<std::uint64_t> runAudio(Machine& machine, int frames)
{
    auto hashes = eacp::Vector<std::uint64_t> {};

    for (auto i = 0; i < frames; ++i)
        hashes.add(machine.runFrame().audio.hash());

    return hashes;
}

auto tSaveState = test("YM2151/loadedStateReplaysTheSameAudio") = []
{
    auto machine = YmMachine {};
    runAudio(machine, 7);

    auto state = machine.saveState();
    auto expected = runAudio(machine, 20);

    auto restored = YmMachine {};
    check(restored.loadState(state));
    check(runAudio(restored, 20) == expected);
};

} // namespace
} // namespace YM2151Tests
