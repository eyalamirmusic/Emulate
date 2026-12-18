// Tests for AudioSync::Resampler: at ratio 1 it passes band-limited audio
// through, a sine comes out at the right frequency and clean at common rate
// pairs, what lies above the output's Nyquist is filtered rather than folded,
// the input it asks for matches the ratio, and a ratio moving every block
// neither clicks nor loses the phase.

#include "SignalAnalysis.h"

#include <AudioSync/Resampler.h>

#include <NanoTest/NanoTest.h>

#include <cmath>

namespace ResamplerTests
{
using namespace nano;
using namespace AudioSyncTestSignals;
using MakeASound::Buffer;
using MakeASound::AudioSync::Resampler;

// Tests live in an anonymous namespace: NanoTest registers a case by
// constructing a namespace-scope variable, so two files naming one the same way
// would otherwise collide at link time.
namespace
{
// Drives a resampler the way a consumer does: per block, asks how much input the
// block takes and feeds exactly that from a generator of input frames.
template <typename Generator, typename BeforeBlock>
Vector<float> run(Resampler& resampler,
                  int numOutputFrames,
                  int blockSize,
                  Generator generate,
                  BeforeBlock beforeBlock,
                  std::int64_t* consumed = nullptr)
{
    auto channels = resampler.getSpec().numChannels;
    auto input = Buffer {channels, 16384};
    auto output = Buffer {channels, blockSize};
    auto result = Vector<float> {};
    auto inputFrame = std::int64_t {0};
    auto block = 0;

    while (result.size() < numOutputFrames)
    {
        beforeBlock(block++);

        auto needed = resampler.getInputFramesNeeded(blockSize);
        auto part = input.getSubBuffer(0, needed);

        for (auto i = 0; i < needed; ++i)
        {
            auto value = static_cast<float>(generate(inputFrame++));

            for (auto channel = 0; channel < channels; ++channel)
                part[channel][i] = value;
        }

        resampler.process(part, output);

        for (auto i = 0; i < blockSize; ++i)
            result.push_back(output[0][i]);
    }

    if (consumed != nullptr)
        *consumed = inputFrame;

    return result;
}

template <typename Generator>
Vector<float>
    run(Resampler& resampler, int numOutputFrames, int blockSize, Generator generate)
{
    return run(resampler, numOutputFrames, blockSize, generate, [](int) {});
}

Resampler makeResampler(double inputRate, double outputRate, int channels = 1)
{
    auto spec = Resampler::Spec {};
    spec.inputRate = inputRate;
    spec.outputRate = outputRate;
    spec.numChannels = channels;
    spec.maxOutputFrames = 512;

    auto resampler = Resampler {};
    resampler.prepare(spec);
    return resampler;
}

Span<const float> tail(const Vector<float>& samples, int skip)
{
    return {samples.data() + skip, samples.size() - skip};
}

// A sine at `frequency` from inputRate to outputRate, measured against a sine at
// the same frequency on the output's clock.
double sineResidualDb(double inputRate, double outputRate, double frequency)
{
    auto resampler = makeResampler(inputRate, outputRate);
    auto output =
        run(resampler,
            48000,
            480,
            [&](std::int64_t n) { return 0.5 * sineAt(frequency, inputRate, n); });

    auto fit = fitSine(tail(output, 1000),
                       MakeASound::Math::twoPi<double> * frequency / outputRate);
    check(std::abs(fit.amplitude - 0.5) < 0.005);
    return fit.residualDb();
}

auto tIdentity = test("Resampler/ratioOneIsNearIdentityForBandLimitedAudio") = []
{
    auto resampler = makeResampler(48000, 48000);
    check(resampler.getNominalRatio() == 1.0);

    // Three tones well inside the passband, so the kernel's roll-off near
    // Nyquist does not enter into it.
    auto signal = [](std::int64_t n)
    {
        return 0.3 * sineAt(440.0, 48000, n) + 0.2 * sineAt(3000.0, 48000, n)
               + 0.1 * sineAt(9000.0, 48000, n);
    };

    auto output = run(resampler, 9600, 256, signal);
    auto largestError = 0.0;

    // Output frame n is input frame n: no delay, after the first kernel's worth.
    for (auto n = 100; n < output.size(); ++n)
        largestError = std::max(largestError, std::abs(output[n] - signal(n)));

    check(largestError < 1e-3);
};

auto tConstant = test("Resampler/aConstantStaysExactlyConstant") = []
{
    auto resampler = makeResampler(44100, 48000);
    auto output = run(resampler, 4800, 300, [](std::int64_t) { return 0.25; });

    auto largestError = 0.0;

    for (auto n = 100; n < output.size(); ++n)
        largestError = std::max(largestError, std::abs(output[n] - 0.25));

    check(largestError < 1e-5);
};

auto tUp = test("Resampler/upsampledSineHasTheRightFrequencyAndIsClean") = []
{
    check(sineResidualDb(44100, 48000, 1000.0) < -80.0);
    check(sineResidualDb(44100, 48000, 15000.0) < -70.0);
    check(sineResidualDb(22050, 48000, 5000.0) < -70.0);
};

auto tDown = test("Resampler/downsampledSineHasTheRightFrequencyAndIsClean") = []
{
    check(sineResidualDb(48000, 44100, 1000.0) < -80.0);
    check(sineResidualDb(96000, 48000, 12000.0) < -70.0);

    // An emulated chip's native rate, nowhere near a round ratio.
    check(sineResidualDb(55930, 48000, 2000.0) < -75.0);
};

auto tAliasing =
    test("Resampler/contentAboveTheOutputNyquistIsFilteredNotFolded") = []
{
    // 30 kHz at 96 kHz would fold to 18 kHz at 48 kHz.
    auto resampler = makeResampler(96000, 48000);
    auto output =
        run(resampler,
            24000,
            480,
            [](std::int64_t n) { return 0.5 * sineAt(30000.0, 96000, n); });

    auto level = rms(tail(output, 1000)) / (0.5 / std::sqrt(2.0));
    check(20.0 * std::log10(level) < -70.0);
};

auto tImages = test("Resampler/upsamplingLeavesNoImageAboveTheInputNyquist") = []
{
    // A 7 kHz tone at 22.05 kHz has its first image at 15.05 kHz, well under the
    // output's Nyquist, so nothing but the kernel removes it. Fitting the tone
    // leaves any image in the residual.
    check(sineResidualDb(22050, 48000, 7000.0) < -70.0);
};

auto tConsumption = test("Resampler/consumesInputAtTheRatio") = []
{
    auto resampler = makeResampler(44100, 48000);
    auto consumed = std::int64_t {0};
    auto output = run(
        resampler,
        480000,
        512,
        [](std::int64_t) { return 0.0; },
        [](int) {},
        &consumed);

    auto expected = output.size() * 44100.0 / 48000.0;
    check(std::abs(static_cast<double>(consumed) - expected)
          <= resampler.getHalfLength() + 2);
};

auto tAdjustRange = test("Resampler/ratioAdjustIsClampedToItsDeviation") = []
{
    auto resampler = makeResampler(48000, 48000);

    resampler.setRatioAdjust(1.5);
    check(resampler.getRatioAdjust() == 1.0 + resampler.getSpec().maxRatioDeviation);

    resampler.setRatioAdjust(0.5);
    check(resampler.getRatioAdjust() == 1.0 - resampler.getSpec().maxRatioDeviation);

    resampler.setRatioAdjust(std::nan(""));
    check(resampler.getRatioAdjust() == 1.0);
};

auto tRampReached = test("Resampler/aNewRatioIsReachedAcrossOneBlock") = []
{
    auto resampler = makeResampler(48000, 48000);
    auto output = Buffer {1, 256};
    auto input = Buffer {1, 1024};

    resampler.setRatioAdjust(1.01);
    check(resampler.getCurrentRatio() == 1.0);

    auto needed = resampler.getInputFramesNeeded(256);
    auto part = input.getSubBuffer(0, needed);
    resampler.process(part, output);

    check(std::abs(resampler.getCurrentRatio() - 1.01) < 1e-12);
};

// The consumer's case: the ratio jumps to a new value every block, as far as the
// clamp lets it. The pitch moves by at most 2 %; the waveform never jumps.
auto tSmooth = test("Resampler/aRatioMovingEveryBlockDoesNotClick") = []
{
    auto resampler = makeResampler(44100, 48000);
    constexpr auto frequency = 1000.0;
    constexpr auto amplitude = 0.5;

    auto output = run(
        resampler,
        48000,
        256,
        [&](std::int64_t n) { return amplitude * sineAt(frequency, 44100, n); },
        [&](int block)
        {
            // A sawtooth-and-flip pattern over the whole +-1 % range.
            auto adjust =
                1.0 + ((block * 7) % 11 - 5) * 0.002 * ((block % 2) ? 1 : -1);
            resampler.setRatioAdjust(adjust);
        });

    // The steepest a sine of this level gets, at the highest pitch the ratio
    // reaches (2 % above), with a little room for float rounding.
    auto omega = MakeASound::Math::twoPi<double> * frequency * 1.02 / 48000.0;
    auto bound = amplitude * omega * omega * 1.05 + 1e-5;

    check(maxSecondDifference(tail(output, 200)) < bound);
};

// A ratio held off nominal plays the sine back at a pitch scaled by exactly that
// ratio, and does so cleanly.
auto tAdjustedPitch = test("Resampler/anAdjustedRatioScalesThePitchExactly") = []
{
    auto resampler = makeResampler(48000, 48000);
    resampler.setRatioAdjust(1.005);

    auto output = run(resampler,
                      48000,
                      512,
                      [](std::int64_t n) { return 0.5 * sineAt(1000.0, 48000, n); });

    auto omega = MakeASound::Math::twoPi<double> * 1000.0 * 1.005 / 48000.0;
    auto fit = fitSine(tail(output, 1000), omega);
    check(fit.residualDb() < -75.0);
};

auto tStereo = test("Resampler/channelsAreResampledIndependently") = []
{
    auto resampler = makeResampler(44100, 48000, 2);
    auto input = Buffer {2, 4096};
    auto output = Buffer {2, 480};
    auto inputFrame = 0;
    auto left = Vector<float> {};
    auto right = Vector<float> {};

    for (auto block = 0; block < 50; ++block)
    {
        auto needed = resampler.getInputFramesNeeded(480);

        for (auto i = 0; i < needed; ++i, ++inputFrame)
        {
            input[0][i] = static_cast<float>(0.5 * sineAt(500.0, 44100, inputFrame));
            input[1][i] =
                static_cast<float>(0.5 * sineAt(3000.0, 44100, inputFrame));
        }

        auto part = input.getSubBuffer(0, needed);
        resampler.process(part, output);

        for (auto i = 0; i < 480; ++i)
        {
            left.push_back(output[0][i]);
            right.push_back(output[1][i]);
        }
    }

    auto twoPi = MakeASound::Math::twoPi<double>;
    check(fitSine(tail(left, 500), twoPi * 500.0 / 48000).residualDb() < -80.0);
    check(fitSine(tail(right, 500), twoPi * 3000.0 / 48000).residualDb() < -80.0);
};

auto tReset = test("Resampler/resetStartsTheStreamAgain") = []
{
    auto resampler = makeResampler(44100, 48000);
    auto first = resampler.getInputFramesNeeded(256);

    auto input = Buffer {1, 1024};
    input.fill(1.0f);
    auto output = Buffer {1, 256};
    resampler.setRatioAdjust(1.01);
    resampler.process(input.getSubBuffer(0, first), output);

    resampler.reset();
    check(resampler.getInputFramesNeeded(256) == first);
    check(resampler.getRatioAdjust() == 1.0);

    // Silence in, silence out: nothing of the old stream is left inside.
    auto silence = Buffer {1, 1024};
    resampler.process(silence.getSubBuffer(0, first), output);

    for (auto sample: output[0])
        check(sample == 0.0f);
};

} // namespace
} // namespace ResamplerTests
