#include "Resampler.h"

#include <MakeASound/Common/Math.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace MakeASound::AudioSync
{
namespace
{
// Kaiser's beta for about 81 dB of stopband attenuation.
constexpr auto kaiserBeta = 8.0;
constexpr auto kaiserAttenuation = kaiserBeta / 0.1102 + 8.7;

// The zeroth-order modified Bessel function of the first kind, by its series;
// the terms fall off fast for the arguments a Kaiser window uses.
double besselI0(double x) noexcept
{
    auto sum = 1.0;
    auto term = 1.0;
    auto halfX = x / 2.0;

    for (auto k = 1; k < 64; ++k)
    {
        term *= (halfX / k) * (halfX / k);
        sum += term;

        if (term < sum * 1e-17)
            break;
    }

    return sum;
}

double kaiser(double x, double halfWidth) noexcept
{
    auto ratio = x / halfWidth;

    if (std::abs(ratio) >= 1.0)
        return 0.0;

    return besselI0(kaiserBeta * std::sqrt(1.0 - ratio * ratio))
           / besselI0(kaiserBeta);
}

// sin(pi x) / (pi x).
double sinc(double x) noexcept
{
    if (std::abs(x) < 1e-12)
        return 1.0;

    auto angle = std::numbers::pi * x;
    return std::sin(angle) / angle;
}

// The kernel's transition band, as a fraction of the Nyquist frequency it ends
// at, for a kernel zeroCrossings long each side (Kaiser's length estimate).
double transitionWidth(int zeroCrossings) noexcept
{
    auto cycles = (kaiserAttenuation - 7.95) / (14.36 * 2.0 * zeroCrossings);
    return std::min(0.9, cycles * 2.0);
}
} // namespace

void Resampler::prepare(const Spec& specToUse)
{
    spec = specToUse;
    spec.numChannels = std::max(1, spec.numChannels);
    spec.maxOutputFrames = std::max(1, spec.maxOutputFrames);
    spec.maxRatioDeviation = std::clamp(spec.maxRatioDeviation, 0.0, 0.5);
    spec.zeroCrossings = std::clamp(spec.zeroCrossings, 2, 256);

    nominalStep = spec.inputRate > 0.0 && spec.outputRate > 0.0
                      ? spec.inputRate / spec.outputRate
                      : 1.0;

    auto maxStep = nominalStep * (1.0 + spec.maxRatioDeviation);

    // Below 1 when downsampling: the output's Nyquist, in input Nyquists, at the
    // fastest step the adjustment allows.
    auto scale = std::min(1.0, 1.0 / maxStep);

    halfLength = static_cast<int>(std::ceil(spec.zeroCrossings / scale));
    taps = 2 * halfLength;

    auto transition = transitionWidth(spec.zeroCrossings);
    buildTable(scale * (1.0 - transition / 2.0));

    auto maxInput = static_cast<int>(std::ceil(spec.maxOutputFrames * maxStep)) + 2;
    history.setSize(spec.numChannels, taps + maxInput + 4);

    reset();
}

void Resampler::buildTable(double cutoff)
{
    table.resize((numPhases + 1) * taps);

    for (auto phase = 0; phase <= numPhases; ++phase)
    {
        auto fraction = static_cast<double>(phase) / numPhases;
        auto* coefficients = table.data() + phase * taps;
        auto sum = 0.0;

        // Tap j weights input sample n - halfLength + 1 + j for the output at
        // n + fraction, whose distance from it is x.
        for (auto tap = 0; tap < taps; ++tap)
        {
            auto x = static_cast<double>(tap - halfLength + 1) - fraction;
            auto value = cutoff * sinc(cutoff * x) * kaiser(x, halfLength);
            coefficients[tap] = static_cast<float>(value);
            sum += value;
        }

        // Unity gain at DC for every phase, so a constant stays exactly constant
        // whatever the position.
        if (sum != 0.0)
            for (auto tap = 0; tap < taps; ++tap)
                coefficients[tap] = static_cast<float>(coefficients[tap] / sum);
    }
}

void Resampler::reset() noexcept
{
    history.clear();

    // Silence before the stream, so the first output frame, at input frame 0,
    // has the full kernel behind it.
    buffered = halfLength - 1;
    position = halfLength - 1;
    currentStep = nominalStep;
    targetAdjust = 1.0;
}

void Resampler::setRatioAdjust(double adjust) noexcept
{
    auto deviation = spec.maxRatioDeviation;
    targetAdjust =
        std::clamp(Math::finiteOr(adjust, 1.0), 1.0 - deviation, 1.0 + deviation);
}

Resampler::Walk Resampler::makeWalk(int numOutputFrames) const noexcept
{
    auto walk = Walk {};
    walk.startStep = currentStep;
    walk.stepDelta = nominalStep * targetAdjust - currentStep;
    walk.numFrames = std::max(1, numOutputFrames);
    return walk;
}

double Resampler::lastPosition(const Walk& walk) const noexcept
{
    auto at = position;

    for (auto frame = 0; frame < walk.numFrames - 1; ++frame)
        at += walk.stepAt(frame);

    return at;
}

int Resampler::getInputFramesNeeded(int numOutputFrames) const noexcept
{
    auto count = std::min(numOutputFrames, spec.maxOutputFrames);

    if (count <= 0)
        return 0;

    auto last = static_cast<int>(std::floor(lastPosition(makeWalk(count))));
    return std::max(0, last + halfLength + 1 - buffered);
}

void Resampler::append(const Buffer& input, int countToUse) noexcept
{
    auto count = std::min(countToUse, history.getNumSamples() - buffered);
    auto available = std::min(count, input.getNumSamples());

    for (auto channel = 0; channel < spec.numChannels; ++channel)
    {
        auto* target = history.getChannelPointer(channel) + buffered;

        if (channel < input.getNumChannels())
            std::copy_n(input.getChannelPointer(channel), available, target);
        else
            std::fill_n(target, available, 0.0f);

        std::fill_n(target + available, count - available, 0.0f);
    }

    buffered += count;
}

float Resampler::interpolate(const float* samples, double at) const noexcept
{
    auto whole = std::floor(at);
    auto scaled = (at - whole) * numPhases;
    auto phase = std::min(static_cast<int>(scaled), numPhases - 1);
    auto blend = static_cast<float>(scaled - phase);

    const auto* source = samples + static_cast<int>(whole) - halfLength + 1;
    const auto* lower = table.data() + phase * taps;
    const auto* upper = lower + taps;

    auto lowerSum = 0.0f;
    auto upperSum = 0.0f;

    for (auto tap = 0; tap < taps; ++tap)
    {
        lowerSum += source[tap] * lower[tap];
        upperSum += source[tap] * upper[tap];
    }

    return lowerSum + blend * (upperSum - lowerSum);
}

void Resampler::process(const Buffer& input, Buffer& output) noexcept
{
    auto count = std::min(output.getNumSamples(), spec.maxOutputFrames);

    for (auto channel = 0; channel < output.getNumChannels(); ++channel)
    {
        auto* target = output.getChannelPointer(channel);

        if (channel >= spec.numChannels)
            std::fill_n(target, output.getNumSamples(), 0.0f);
        else
            std::fill_n(target + count, output.getNumSamples() - count, 0.0f);
    }

    if (count <= 0)
        return;

    auto walk = makeWalk(count);
    auto last = static_cast<int>(std::floor(lastPosition(walk)));
    append(input, std::max(0, last + halfLength + 1 - buffered));

    auto channels = std::min(spec.numChannels, output.getNumChannels());
    auto at = position;

    for (auto frame = 0; frame < count; ++frame)
    {
        for (auto channel = 0; channel < channels; ++channel)
            output.getChannelPointer(channel)[frame] =
                interpolate(history.getChannelPointer(channel), at);

        at += walk.stepAt(frame);
    }

    position = at;
    currentStep = walk.startStep + walk.stepDelta;
    compact();
}

void Resampler::compact() noexcept
{
    auto drop = static_cast<int>(std::floor(position)) - halfLength + 1;
    drop = std::min(drop, buffered);

    if (drop <= 0)
        return;

    for (auto channel = 0; channel < spec.numChannels; ++channel)
    {
        // Moving left, so a forward copy over the overlap is safe.
        auto* samples = history.getChannelPointer(channel);
        std::copy(samples + drop, samples + buffered, samples);
    }

    buffered -= drop;
    position -= drop;
}

} // namespace MakeASound::AudioSync
