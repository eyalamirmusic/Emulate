#include "Filters.h"

#include <MakeASound/Common/Math.h>

#include <algorithm>
#include <cmath>

namespace MakeASound::AudioSync
{
namespace
{
// e^(-2 pi fc / fs): the analogue pole at fc, mapped to the sample rate. A
// cutoff of 0 is a pole on the unit circle: the DC blocker then passes
// everything, and the low-pass is handled by its caller.
double poleFor(double sampleRate, double cutoffHz) noexcept
{
    if (sampleRate <= 0.0 || cutoffHz <= 0.0)
        return 1.0;

    return std::exp(-Math::twoPi<double> * cutoffHz / sampleRate);
}

template <typename Filter>
void processChannels(Filter& filter, Buffer& buffer, int numChannels) noexcept
{
    auto channels = std::min(numChannels, buffer.getNumChannels());

    for (auto channel = 0; channel < channels; ++channel)
        for (auto& sample: buffer[channel])
            sample = filter.processSample(channel, sample);
}
} // namespace

void DCBlocker::prepare(double sampleRate, int numChannels, double cutoffHz)
{
    states.resize(std::max(0, numChannels));
    pole = static_cast<float>(poleFor(sampleRate, cutoffHz));
    reset();
}

void DCBlocker::reset() noexcept
{
    std::fill(states.begin(), states.end(), State {});
}

void DCBlocker::process(Buffer& buffer) noexcept
{
    processChannels(*this, buffer, states.size());
}

void OnePoleLowPass::prepare(double sampleRate, int numChannels, double cutoffHz)
{
    states.resize(std::max(0, numChannels));
    // No cutoff (or none that fits under Nyquist) passes everything through.
    auto passes = cutoffHz <= 0.0 || cutoffHz >= sampleRate / 2.0;
    coefficient =
        passes ? 1.0f : static_cast<float>(1.0 - poleFor(sampleRate, cutoffHz));
    reset();
}

void OnePoleLowPass::reset() noexcept
{
    std::fill(states.begin(), states.end(), 0.0f);
}

void OnePoleLowPass::process(Buffer& buffer) noexcept
{
    processChannels(*this, buffer, states.size());
}

} // namespace MakeASound::AudioSync
