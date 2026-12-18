// The Emulator's pacing, without a window or an audio device: which pacing a
// machine's and a display's rates call for, measuring the display's rate from
// jittery refresh times, and how many frames audio demand asks for.

#include <Pacing.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <optional>

namespace EmulatorPacingTests
{
using namespace nano;
using Emulate::choosePacing;
using Emulate::Pacing;
using Emulate::PacingMode;
using Emulate::RefreshRateMeter;

namespace
{
// Namco's maze board: 6.144 MHz over 384 x 264 pixels.
constexpr double namcoHz = 6'144'000.0 / (384.0 * 264.0);

Pacing pickAutomatic(double machineHz, double displayHz)
{
    return choosePacing(PacingMode::automatic, machineHz, displayHz, true);
}

bool isDisplayEvery(const Pacing& pacing, int refreshesPerFrame)
{
    return !pacing.isByAudio && pacing.refreshesPerFrame == refreshesPerFrame;
}

bool isClose(std::optional<double> rate, double expected, double tolerance)
{
    return rate.has_value() && std::abs(*rate / expected - 1.0) < tolerance;
}

// A small deterministic generator for the timing jitter.
struct Jitter
{
    double next(double amount)
    {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        auto unit = static_cast<double>(state >> 11) / 9007199254740992.0;
        return (unit * 2.0 - 1.0) * amount;
    }

    unsigned long long state = 12345;
};
} // namespace

auto tMismatchFromController =
    test("EmulatorPacing/mismatchIsHalfTheResamplerLimit") = []
{ check(std::abs(Emulate::getMaxDisplayMismatch() - 0.005) < 1e-12); };

auto tMatched = test("EmulatorPacing/closeRatesPaceByTheDisplay") = []
{
    check(isDisplayEvery(pickAutomatic(60.0, 60.0), 1));
    check(isDisplayEvery(pickAutomatic(60.0, 59.94), 1));
    check(isDisplayEvery(pickAutomatic(59.94, 60.0), 1));
    check(isDisplayEvery(pickAutomatic(50.0, 50.1), 1));
};

auto tMultiples = test("EmulatorPacing/wholeMultiplesPaceByTheDisplay") = []
{
    check(isDisplayEvery(pickAutomatic(60.0, 120.0), 2));
    check(isDisplayEvery(pickAutomatic(60.0, 119.88), 2));
    check(isDisplayEvery(pickAutomatic(60.0, 180.0), 3));
    check(isDisplayEvery(pickAutomatic(60.0, 240.0), 4));
    check(isDisplayEvery(pickAutomatic(50.0, 100.0), 2));
};

auto tFar = test("EmulatorPacing/farRatesPaceByAudio") = []
{
    check(pickAutomatic(namcoHz, 60.0).isByAudio);
    check(pickAutomatic(57.0, 60.0).isByAudio);
    check(pickAutomatic(50.0, 60.0).isByAudio);
    check(pickAutomatic(60.0, 144.0).isByAudio);
    check(pickAutomatic(60.0, 75.0).isByAudio);
    check(pickAutomatic(60.0, 300.0).isByAudio);
    check(pickAutomatic(60.0, 30.0).isByAudio);
};

auto tThreshold = test("EmulatorPacing/thresholdIsInclusive") = []
{
    check(!pickAutomatic(100.0, 100.4).isByAudio);
    check(pickAutomatic(100.0, 100.6).isByAudio);
    check(pickAutomatic(100.0, 99.4).isByAudio);
};

auto tUnknownDisplay = test("EmulatorPacing/unknownDisplayStaysOnTheDisplay") = []
{
    auto pacing = choosePacing(PacingMode::automatic, 60.0, std::nullopt, true);
    check(isDisplayEvery(pacing, 1));
};

auto tNoAudio = test("EmulatorPacing/noAudioStaysOnTheDisplay") = []
{
    check(isDisplayEvery(choosePacing(PacingMode::automatic, 57.0, 60.0, false), 1));
    check(isDisplayEvery(choosePacing(PacingMode::audio, 60.0, 60.0, false), 1));
};

auto tForced = test("EmulatorPacing/forcedModesWin") = []
{
    check(choosePacing(PacingMode::audio, 60.0, 60.0, true).isByAudio);
    check(choosePacing(PacingMode::audio, 60.0, std::nullopt, true).isByAudio);
    check(isDisplayEvery(choosePacing(PacingMode::display, 57.0, 60.0, true), 1));
    check(isDisplayEvery(choosePacing(PacingMode::display, 60.0, 144.0, true), 2));
    check(isDisplayEvery(choosePacing(PacingMode::display, 60.0, 1000.0, true), 4));
    check(isDisplayEvery(choosePacing(PacingMode::display, 60.0, 20.0, true), 1));
};

auto tNames = test("EmulatorPacing/namesRoundTrip") = []
{
    for (auto mode: {PacingMode::automatic, PacingMode::display, PacingMode::audio})
        check(Emulate::parsePacingMode(Emulate::getName(mode)) == mode);

    check(Emulate::parsePacingMode("AUDIO") == PacingMode::audio);
    check(!Emulate::parsePacingMode("vsync").has_value());
};

auto tMeterNeedsTime = test("EmulatorPacing/meterWaitsForEnoughRefreshes") = []
{
    auto meter = RefreshRateMeter {};

    for (auto i = 0; i < RefreshRateMeter::minIntervals; ++i)
        meter.addRefresh(i / 60.0);

    check(!meter.getRate().has_value());

    meter.addRefresh(RefreshRateMeter::minIntervals / 60.0);
    check(isClose(meter.getRate(), 60.0, 1e-9));

    meter.reset();
    check(!meter.getRate().has_value());
};

// Each refresh arrives up to 2 ms (or a fifth of a period) off its vsync: the
// rate still comes out within 0.2%, well inside the 0.5% the choice turns on.
auto tMeterJitter = test("EmulatorPacing/meterAveragesOutJitter") = []
{
    for (auto hz: {50.0, 59.94, 60.0, 120.0, 144.0})
    {
        auto meter = RefreshRateMeter {};
        auto jitter = Jitter {};
        auto amount = std::min(0.002, 0.2 / hz);

        for (auto i = 0; i < 1000; ++i)
            meter.addRefresh(10.0 + i / hz + jitter.next(amount));

        check(isClose(meter.getRate(), hz, 2e-3));
    }
};

// Missed refreshes count as the periods they spanned, and a stall (the window
// hidden, the main thread blocked) is left out.
auto tMeterGaps = test("EmulatorPacing/meterSkipsMissedRefreshesAndStalls") = []
{
    auto meter = RefreshRateMeter {};
    auto time = 0.0;
    auto period = 1.0 / 60.0;

    for (auto i = 0; i < 300; ++i)
    {
        time += i % 10 == 0 ? 2.0 * period : period;

        if (i == 200)
            time += 0.5;

        meter.addRefresh(time);
    }

    check(isClose(meter.getRate(), 60.0, 1e-9));
};

auto tFramesToRun = test("EmulatorPacing/framesCoverWhatAudioWants") = []
{
    constexpr auto samplesPerFrame = 48000.0 / 60.0;

    check(Emulate::getFramesToRun(0, samplesPerFrame, 4) == 0);
    check(Emulate::getFramesToRun(-500, samplesPerFrame, 4) == 0);
    check(Emulate::getFramesToRun(1, samplesPerFrame, 4) == 1);
    check(Emulate::getFramesToRun(800, samplesPerFrame, 4) == 1);
    check(Emulate::getFramesToRun(801, samplesPerFrame, 4) == 2);
    check(Emulate::getFramesToRun(2400, samplesPerFrame, 4) == 3);
    check(Emulate::getFramesToRun(100000, samplesPerFrame, 4) == 4);
    check(Emulate::getFramesToRun(10, 0.0, 4) == 1);
};

auto tAudioWait = test("EmulatorPacing/waitLastsAboutTheSurplus") = []
{
    check(Emulate::getAudioWait(100, 48000.0).count == 1);
    check(Emulate::getAudioWait(0, 48000.0).count == 1);
    check(Emulate::getAudioWait(-24, 48000.0).count == 1);
    check(Emulate::getAudioWait(-480, 48000.0).count == 10);
    check(Emulate::getAudioWait(-48000, 48000.0) == Emulate::maxAudioWait);
};

// Audio pacing simulated on whole milliseconds: a 60.606 Hz machine feeding a
// 50 ms target, a device taking 512 frames at a time at 48 kHz. Running what
// getFramesToRun asks whenever getAudioWait says to look again keeps the
// stream fed, never empty, at the machine's own rate.
auto tPacedByAudio = test("EmulatorPacing/audioDemandKeepsTheStreamFed") = []
{
    constexpr auto sampleRate = 48000.0;
    constexpr auto target = 2400;
    constexpr auto pull = 512;
    auto samplesPerFrame = sampleRate / namcoHz;

    auto ready = 0.0;
    auto framesRun = 0;
    auto nextPullMs = 0.0;
    auto nextLookMs = 0;
    auto lowest = 1e9;
    auto pullIntervalMs = pull * 1000.0 / sampleRate;

    for (auto ms = 0; ms < 60'000; ++ms)
    {
        if (ms >= nextLookMs)
        {
            auto wanted = target - static_cast<int>(ready);
            auto frames = Emulate::getFramesToRun(wanted, samplesPerFrame, 4);
            ready += frames * samplesPerFrame;
            framesRun += frames;
            wanted = target - static_cast<int>(ready);
            nextLookMs =
                ms
                + static_cast<int>(Emulate::getAudioWait(wanted, sampleRate).count);
        }

        while (nextPullMs <= ms)
        {
            nextPullMs += pullIntervalMs;

            if (ms > 1000)
                lowest = std::min(lowest, ready - pull);

            ready = std::max(0.0, ready - pull);
        }
    }

    // The first few frames fill the stream to its target, on top of its rate.
    check(lowest > 0.0);
    check(std::abs(framesRun / 60.0 / namcoHz - 1.0) < 2e-3);
};
} // namespace EmulatorPacingTests
