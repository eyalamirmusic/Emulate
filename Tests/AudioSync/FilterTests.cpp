// Tests for AudioSync's one-pole filters: the DC blocker takes out an offset and
// leaves the audio alone, both filters sit at -3 dB at their cutoff, and each
// channel keeps a state of its own.

#include "SignalAnalysis.h"

#include <AudioSync/Filters.h>

#include <NanoTest/NanoTest.h>

#include <cmath>

namespace FilterTests
{
using namespace nano;
using namespace AudioSyncTestSignals;
using MakeASound::Buffer;
using MakeASound::AudioSync::DCBlocker;
using MakeASound::AudioSync::OnePoleLowPass;

// Tests live in an anonymous namespace: NanoTest registers a case by
// constructing a namespace-scope variable, so two files naming one the same way
// would otherwise collide at link time.
namespace
{
constexpr auto sampleRate = 48000.0;

// The steady-state gain of `filter` for a sine at `frequency`, from the last
// half of `seconds` of it.
template <typename Filter>
double gainAt(Filter& filter, double frequency, double seconds = 2.0)
{
    auto length = static_cast<int>(seconds * sampleRate);
    auto buffer = Buffer {1, length};

    for (auto n = 0; n < length; ++n)
        buffer[0][n] = static_cast<float>(sineAt(frequency, sampleRate, n));

    filter.process(buffer);

    auto half =
        Span<const float> {buffer.getChannelPointer(0) + length / 2, length / 2};
    auto omega = MakeASound::Math::twoPi<double> * frequency / sampleRate;
    return fitSine(half, omega).amplitude;
}

auto tOffset = test("DCBlocker/removesAnOffsetAndKeepsTheAudio") = []
{
    auto blocker = DCBlocker {};
    blocker.prepare(sampleRate, 1, 10.0);

    auto length = static_cast<int>(sampleRate);
    auto buffer = Buffer {1, length};

    for (auto n = 0; n < length; ++n)
        buffer[0][n] = static_cast<float>(0.4 + 0.5 * sineAt(1000.0, sampleRate, n));

    blocker.process(buffer);

    auto half =
        Span<const float> {buffer.getChannelPointer(0) + length / 2, length / 2};
    auto fit = fitSine(half, MakeASound::Math::twoPi<double> * 1000.0 / sampleRate);

    check(std::abs(fit.offset) < 1e-3);
    check(std::abs(fit.amplitude - 0.5) < 0.005);
    check(fit.residualDb() < -60.0);
};

auto tStep = test("DCBlocker/aStepDecaysToSilence") = []
{
    auto blocker = DCBlocker {};
    blocker.prepare(sampleRate, 1, 10.0);

    auto first = blocker.processSample(0, 1.0f);
    check(first == 1.0f); // passes the edge

    auto last = first;

    for (auto n = 0; n < 48000; ++n)
        last = blocker.processSample(0, 1.0f);

    check(std::abs(last) < 1e-4);
};

auto tCutoff = test("DCBlocker/isAboutThreeDecibelsDownAtItsCutoff") = []
{
    auto blocker = DCBlocker {};
    blocker.prepare(sampleRate, 1, 20.0);

    check(std::abs(gainAt(blocker, 20.0, 4.0) - std::sqrt(0.5)) < 0.02);
    check(gainAt(blocker, 1000.0) > 0.999);
};

auto tBypass = test("DCBlocker/aCutoffOfZeroPassesEverything") = []
{
    auto blocker = DCBlocker {};
    blocker.prepare(sampleRate, 1, 0.0);

    for (auto n = 0; n < 100; ++n)
        check(blocker.processSample(0, 0.75f) == 0.75f);
};

auto tLowPass = test("OnePoleLowPass/passesDCAndRollsOffAboveTheCutoff") = []
{
    auto filter = OnePoleLowPass {};
    filter.prepare(sampleRate, 1, 1000.0);

    auto dc = 0.0f;

    for (auto n = 0; n < 4800; ++n)
        dc = filter.processSample(0, 1.0f);

    check(std::abs(dc - 1.0f) < 1e-5);

    filter.reset();
    check(std::abs(gainAt(filter, 1000.0) - std::sqrt(0.5)) < 0.03);

    filter.reset();
    // One pole: about a tenth at ten times the cutoff.
    check(std::abs(gainAt(filter, 10000.0) - 0.1) < 0.03);
};

auto tLowPassBypass = test("OnePoleLowPass/noCutoffPassesEverything") = []
{
    auto filter = OnePoleLowPass {};
    filter.prepare(sampleRate, 1, 0.0);
    check(filter.processSample(0, 0.5f) == 0.5f);

    filter.prepare(sampleRate, 1, sampleRate);
    check(filter.processSample(0, -0.25f) == -0.25f);
};

auto tChannels = test("Filters/eachChannelKeepsItsOwnState") = []
{
    auto blocker = DCBlocker {};
    blocker.prepare(sampleRate, 2, 10.0);

    auto buffer = Buffer {2, 4800};
    buffer.getSingleChannel(0).fill(1.0f);

    blocker.process(buffer);

    check(std::abs(buffer[0][4799]) < 0.01f);
    check(buffer[0][0] == 1.0f);

    for (auto sample: buffer[1])
        check(sample == 0.0f);
};

} // namespace
} // namespace FilterTests
