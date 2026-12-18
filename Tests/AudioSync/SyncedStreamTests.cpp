// Tests for AudioSync::SyncedStream, end to end on simulated clocks: a producer
// pushing one emulated frame's worth of samples at a time and a device pulling
// fixed blocks, the two drifting apart. The stream must prime, settle at half
// full on the drift it learns, never underrun or overflow once running, and play
// the tone back without a click; and it must come back cleanly from a stall.

#include "SignalAnalysis.h"

#include <AudioSync/SyncedStream.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>

namespace SyncedStreamTests
{
using namespace nano;
using namespace AudioSyncTestSignals;
using MakeASound::Buffer;
using MakeASound::AudioSync::SyncedStream;

// Tests live in an anonymous namespace: NanoTest registers a case by
// constructing a namespace-scope variable, so two files naming one the same way
// would otherwise collide at link time.
namespace
{
constexpr auto toneHz = 440.0;
constexpr auto toneLevel = 0.5;

struct Clocks
{
    double inputRate = 48000.0;
    double outputRate = 48000.0;

    // Real rate over nominal, for each end.
    double producerSpeed = 1.0;
    double consumerSpeed = 1.0;

    int framesPerPush = 800; // one 60 Hz frame at 48 kHz
    int framesPerPull = 512;
};

// Runs both ends on their own simulated clocks, in time order, and records what
// the device was given and what the stream looked like at each pull.
struct Simulation
{
    explicit Simulation(const Clocks& clocksToUse, double dcBlockerHz = 0.0)
        : clocks(clocksToUse)
    {
        auto spec = SyncedStream::Spec {};
        spec.inputRate = clocks.inputRate;
        spec.outputRate = clocks.outputRate;
        spec.numChannels = 2;
        spec.maxOutputFrames = 1024;
        spec.dcBlockerHz = dcBlockerHz;
        stream.prepare(spec);

        pushBlock.setSize(2, clocks.framesPerPush);
        pullBlock.setSize(2, clocks.framesPerPull);
    }

    void run(double seconds, bool producerRunning = true)
    {
        auto end = now + seconds;
        auto pushInterval =
            clocks.framesPerPush / (clocks.inputRate * clocks.producerSpeed);
        auto pullInterval =
            clocks.framesPerPull / (clocks.outputRate * clocks.consumerSpeed);

        while (now < end)
        {
            if (nextPush <= nextPull)
            {
                now = nextPush;
                nextPush += pushInterval;

                if (producerRunning)
                    push();
            }
            else
            {
                now = nextPull;
                nextPull += pullInterval;
                pull();
            }
        }
    }

    void push()
    {
        for (auto i = 0; i < clocks.framesPerPush; ++i, ++produced)
        {
            auto value = static_cast<float>(
                toneLevel * sineAt(toneHz, clocks.inputRate, produced) + offset);
            pushBlock[0][i] = value;
            pushBlock[1][i] = -value;
        }

        if (!stream.push(pushBlock, nowUs()))
            ++refusedPushes;
    }

    void pull()
    {
        auto wasPriming = stream.isPriming();
        fills.push_back(static_cast<float>(stream.getFillLevel()));

        stream.pull(pullBlock, nowUs());
        adjusts.push_back(static_cast<float>(stream.getRatioAdjust()));

        if (!wasPriming || !stream.isPriming())
            ++runningPulls;

        for (auto i = 0; i < clocks.framesPerPull; ++i)
        {
            output.push_back(pullBlock[0][i]);
            mirrored = mirrored && pullBlock[1][i] == -pullBlock[0][i];
        }
    }

    std::int64_t nowUs() const { return static_cast<std::int64_t>(now * 1e6); }

    // Mean of the fills seen at the last `count` pulls.
    double recentFill(int count) const
    {
        auto from = std::max(0, fills.size() - count);
        auto sum = 0.0;

        for (auto i = from; i < fills.size(); ++i)
            sum += fills[i];

        return sum / std::max(1, fills.size() - from);
    }

    Span<const float> lastOutput(int frames) const
    {
        auto count = std::min(frames, output.size());
        return {output.data() + output.size() - count, count};
    }

    Clocks clocks;
    SyncedStream stream;
    Buffer pushBlock;
    Buffer pullBlock;

    double now = 0.0;
    double nextPush = 0.0;
    double nextPull = 0.0;
    std::int64_t produced = 0;
    double offset = 0.0;

    Vector<float> output;
    Vector<float> fills;
    Vector<float> adjusts;
    int refusedPushes = 0;
    int runningPulls = 0;
    bool mirrored = true;
};

// The steepest the tone gets at the highest pitch the clamp allows, plus room
// for rounding: anything past it is a discontinuity.
double clickBound(const Clocks& clocks)
{
    // Input frame n is sin(2 pi f n / inputRate), and output frame k reads input
    // position k * (inputRate / outputRate) * adjust: f * adjust on the device.
    auto omega = MakeASound::Math::twoPi<double> * toneHz * 1.02 / clocks.outputRate;
    return toneLevel * omega * omega * 1.05 + 1e-5;
}

void checkConverges(const Clocks& clocks)
{
    auto simulation = Simulation {clocks};
    simulation.run(60.0);

    auto& stream = simulation.stream;
    auto expectedAdjust = clocks.producerSpeed / clocks.consumerSpeed;

    check(stream.getUnderruns() == 0);
    check(stream.getDroppedFrames() == 0);
    check(simulation.refusedPushes == 0);
    check(!stream.isPriming());
    check(simulation.mirrored);

    // Half full on average (each reading sits somewhere on the push sawtooth),
    // on the clocks' real ratio.
    check(std::abs(simulation.recentFill(2000) - 0.5) < 0.03);
    check(std::abs(stream.getRatioAdjust() - expectedAdjust) < 5e-4);

    // Every block once running was a continuation of the tone.
    auto start = static_cast<int>(simulation.output.size())
                 - simulation.runningPulls * clocks.framesPerPull;
    auto running = Span<const float> {simulation.output.data() + start + 64,
                                      simulation.output.size() - start - 64};
    check(maxSecondDifference(running) < clickBound(clocks));

    // And over the last second, a clean tone at the producer's pitch on the
    // device's clock: a ratio wobbling around its mean would add up to phase
    // over that long and show here.
    auto omega = MakeASound::Math::twoPi<double>
                 * toneHz * stream.getRatioAdjust() / clocks.outputRate;
    auto fit = fitSine(simulation.lastOutput(48000), omega);
    check(std::abs(fit.amplitude - toneLevel) < 0.01);
    check(fit.residualDb() < -60.0);
}

auto tSame = test("SyncedStream/sameNominalRatesProducerFastByHalfAPercent") = []
{
    auto clocks = Clocks {};
    clocks.producerSpeed = 1.005;
    checkConverges(clocks);
};

auto tSlow = test("SyncedStream/sameNominalRatesProducerSlowByHalfAPercent") = []
{
    auto clocks = Clocks {};
    clocks.producerSpeed = 0.995;
    checkConverges(clocks);
};

auto tDevice = test("SyncedStream/deviceClockFastAcrossARateChange") = []
{
    // A 44.1 kHz machine at 60 Hz (735 frames a frame) into a 48 kHz device
    // whose clock runs 0.3 % fast, pulling 480-frame blocks.
    auto clocks = Clocks {};
    clocks.inputRate = 44100.0;
    clocks.framesPerPush = 735;
    clocks.framesPerPull = 480;
    clocks.consumerSpeed = 1.003;
    checkConverges(clocks);
};

auto tOddRates = test("SyncedStream/oddMachineRateAndRefreshIntoSmallBlocks") = []
{
    // A chip at 55.93 kHz, a 59.19 Hz refresh (945 frames a frame) running 0.7 %
    // slow, into 128-frame device blocks.
    auto clocks = Clocks {};
    clocks.inputRate = 55930.0;
    clocks.framesPerPush = 945;
    clocks.framesPerPull = 128;
    clocks.producerSpeed = 0.993;
    checkConverges(clocks);
};

// A device block the size of an emulated frame, on nearly the same clock: each
// pull lands at almost the same point of the push cycle as the last, so the raw
// fill at the pulls drifts slowly through a whole push's worth. The estimate
// takes the push cycle out, and the ratio holds still.
auto tBeat =
    test("SyncedStream/pullsBeatingSlowlyAgainstPushesDoNotWobbleThePitch") = []
{
    auto clocks = Clocks {};
    clocks.framesPerPull = 800;
    clocks.producerSpeed = 1.002;

    auto simulation = Simulation {clocks};
    simulation.run(40.0);

    auto& adjusts = simulation.adjusts;
    auto recent = Span<const float> {adjusts.data() + adjusts.size() - 600, 600};
    auto [lowest, highest] = std::minmax_element(recent.begin(), recent.end());

    // The pushes run 0.12 Hz ahead of the pulls, so the last 600 pulls (10 s)
    // cover a whole beat, in which the raw fill crosses the whole push sawtooth.
    check(*highest - *lowest < 2e-5);
    check(std::abs(simulation.stream.getRatioAdjust() - 1.002) < 5e-5);
    check(simulation.stream.getUnderruns() == 0);
};

auto tPriming = test("SyncedStream/playsSilenceUntilPrimedToTheTarget") = []
{
    auto clocks = Clocks {};
    auto simulation = Simulation {clocks};
    auto& stream = simulation.stream;

    check(stream.isPriming());
    check(stream.getTargetFrames() == stream.getCapacity() / 2);

    // Two pushes (1600 frames) are short of the 2400-frame target.
    simulation.push();
    simulation.push();

    auto block = Buffer {2, 512};
    block.fill(1.0f);
    stream.pull(block, 0);

    check(stream.isPriming());
    check(stream.getNumReady() == 1600);

    for (auto sample: block[0])
        check(sample == 0.0f);

    simulation.push();
    stream.pull(block, 0);
    check(!stream.isPriming());
    check(stream.getNumReady() < 2400);
};

auto tStall = test("SyncedStream/aStalledProducerUnderrunsOnceAndPrimesAgain") = []
{
    auto clocks = Clocks {};
    clocks.producerSpeed = 1.002;

    auto simulation = Simulation {clocks};
    simulation.run(10.0);
    check(simulation.stream.getUnderruns() == 0);

    // The emulator pauses for half a second: the stream drains, underruns once,
    // and waits silently for the target rather than stuttering.
    simulation.run(0.5, false);
    check(simulation.stream.getUnderruns() == 1);
    check(simulation.stream.isPriming());

    for (auto sample: simulation.lastOutput(4096))
        check(sample == 0.0f);

    simulation.run(10.0);
    check(simulation.stream.getUnderruns() == 1);
    check(!simulation.stream.isPriming());
    check(std::abs(simulation.recentFill(500) - 0.5) < 0.05);

    // The drift learned before the stall was kept.
    check(std::abs(simulation.stream.getRatioAdjust() - 1.002) < 5e-4);
};

// Rate control off, with the producer pacing itself by the fill (an emulator
// paced by audio): polled every millisecond, it pushes while the FIFO is below
// its target. The ratio stays at exactly 1, the device clock 0.4% fast sets
// how fast the producer runs, and nothing underruns. Turned back on, the
// controller takes over from no learned drift and follows the clocks.
auto tPacedByFill =
    test("SyncedStream/withoutRateControlAProducerPacedByTheFillHoldsIt") = []
{
    auto clocks = Clocks {};
    clocks.consumerSpeed = 1.004;

    auto simulation = Simulation {clocks};
    auto& stream = simulation.stream;
    check(stream.isRateControlEnabled());

    stream.setRateControlEnabled(false);
    stream.reset();
    check(!stream.isRateControlEnabled());

    constexpr auto seconds = 60;
    auto pullInterval =
        clocks.framesPerPull / (clocks.outputRate * clocks.consumerSpeed);
    auto pushes = 0;

    for (auto ms = 0; ms < seconds * 1000; ++ms)
    {
        auto time = ms * 1e-3;

        while (simulation.nextPull <= time)
        {
            simulation.now = simulation.nextPull;
            simulation.nextPull += pullInterval;
            simulation.pull();
        }

        simulation.now = time;

        for (; stream.getNumReady() < stream.getTargetFrames(); ++pushes)
            simulation.push();
    }

    check(stream.getUnderruns() == 0);
    check(simulation.refusedPushes == 0);

    for (auto adjust: simulation.adjusts)
        check(adjust == 1.0f);

    auto produced = pushes * clocks.framesPerPush / (seconds * clocks.inputRate);
    check(std::abs(produced - clocks.consumerSpeed) < 2e-3);

    auto start = static_cast<int>(simulation.output.size())
                 - simulation.runningPulls * clocks.framesPerPull;
    auto running = Span<const float> {simulation.output.data() + start + 64,
                                      simulation.output.size() - start - 64};
    check(maxSecondDifference(running) < clickBound(clocks));

    stream.setRateControlEnabled(true);
    simulation.nextPush = simulation.now;
    simulation.run(40.0);
    check(std::abs(stream.getRatioAdjust() - 1.0 / clocks.consumerSpeed) < 5e-4);
};

auto tOverflow =
    test("SyncedStream/aBurstThatDoesNotFitIsDroppedWholeAndCounted") = []
{
    auto clocks = Clocks {};
    auto simulation = Simulation {clocks};

    // 4800 frames of room: six 800-frame pushes fit, the seventh does not.
    for (auto i = 0; i < 7; ++i)
        simulation.push();

    check(simulation.refusedPushes == 1);
    check(simulation.stream.getDroppedFrames() == 800);
    check(simulation.stream.getNumReady() == 4800);
};

auto tDCBlocker = test("SyncedStream/theOptionalDCBlockerTakesOutAnOffset") = []
{
    auto clocks = Clocks {};
    auto simulation = Simulation {clocks, 10.0};
    simulation.offset = 0.3;
    simulation.run(5.0);

    auto omega = MakeASound::Math::twoPi<double>
                 * toneHz * simulation.stream.getRatioAdjust() / clocks.outputRate;
    auto fit = fitSine(simulation.lastOutput(4800), omega);
    check(std::abs(fit.offset) < 1e-3);
    check(std::abs(fit.amplitude - toneLevel) < 0.01);
};

auto tLargePull = test("SyncedStream/aPullLargerThanTheMaximumIsServedInPieces") = []
{
    auto clocks = Clocks {};
    clocks.framesPerPull = 3000; // above the spec's 1024
    auto simulation = Simulation {clocks};

    // Prime it with more than one big pull's worth before the device starts.
    for (auto i = 0; i < 6; ++i)
        simulation.push();

    simulation.pull();
    check(!simulation.stream.isPriming());
    check(simulation.stream.getUnderruns() == 0);

    // A full FIFO starts the ratio at its clamp, so the pitch is moving: check
    // that every piece joined up and that it is the tone at full level.
    auto played = simulation.lastOutput(2800);
    check(maxSecondDifference(played) < clickBound(clocks));
    check(std::abs(rms(played) - toneLevel / std::sqrt(2.0)) < 0.02);
};

} // namespace
} // namespace SyncedStreamTests
