#include "SyncedStream.h"

#include <MakeASound/Common/Clock.h>

#include <algorithm>
#include <cmath>

namespace MakeASound::AudioSync
{

void SyncedStream::prepare(const Spec& specToUse)
{
    spec = specToUse;
    spec.numChannels = std::max(1, spec.numChannels);
    spec.maxOutputFrames = std::max(1, spec.maxOutputFrames);

    auto resamplerSpec = Resampler::Spec {};
    resamplerSpec.inputRate = spec.inputRate;
    resamplerSpec.outputRate = spec.outputRate;
    resamplerSpec.numChannels = spec.numChannels;
    resamplerSpec.maxOutputFrames = spec.maxOutputFrames;
    resamplerSpec.maxRatioDeviation = spec.controller.maxDeviation;
    resamplerSpec.zeroCrossings = spec.zeroCrossings;
    resampler.prepare(resamplerSpec);

    auto capacity = static_cast<int>(std::ceil(spec.bufferSeconds * spec.inputRate));
    fifo.prepare(spec.numChannels, std::max(capacity, 2));

    controller.prepare(spec.controller, spec.inputRate, fifo.getCapacity());
    targetFrames = static_cast<int>(
        std::lround(controller.getSettings().targetFill * fifo.getCapacity()));

    // The most input one block can take, at the fastest ratio, plus the ramp.
    auto maxStep =
        resampler.getNominalRatio() * (1.0 + spec.controller.maxDeviation);
    auto maxInput = static_cast<int>(std::ceil(spec.maxOutputFrames * maxStep))
                    + resampler.getHalfLength() + 4;
    scratch.setSize(spec.numChannels, maxInput);

    dcBlocker.prepare(spec.outputRate, spec.numChannels, spec.dcBlockerHz);

    reset();
}

void SyncedStream::reset() noexcept
{
    fifo.reset();
    resampler.reset();
    controller.reset();
    dcBlocker.reset();

    ratioAdjust.store(1.0, std::memory_order_relaxed);
    priming.store(true, std::memory_order_relaxed);
    underruns.store(0, std::memory_order_relaxed);

    lastPushUs.store(0, std::memory_order_relaxed);
    lastPushFrames.store(0, std::memory_order_relaxed);
    pushIntervalUs.store(0.0, std::memory_order_relaxed);
    previousPushUs = 0;
    hasPushed = false;
}

bool SyncedStream::push(const Buffer& input) noexcept
{
    return push(input, steadyNowUs());
}

bool SyncedStream::push(const Buffer& input, std::int64_t timeUs) noexcept
{
    if (!fifo.write(input))
        return false;

    if (hasPushed)
    {
        // Averaged over several pushes, so one late frame moves it little. A gap
        // far past the average (a pause) is left out rather than learned.
        auto interval = static_cast<double>(timeUs - previousPushUs);
        auto average = pushIntervalUs.load(std::memory_order_relaxed);

        if (average <= 0.0)
            average = interval;
        else if (interval < 4.0 * average)
            average += 0.1 * (interval - average);

        pushIntervalUs.store(std::max(0.0, average), std::memory_order_relaxed);
    }

    previousPushUs = timeUs;
    hasPushed = true;

    lastPushFrames.store(input.getNumSamples(), std::memory_order_relaxed);
    lastPushUs.store(timeUs, std::memory_order_release);
    return true;
}

void SyncedStream::pull(Buffer& output) noexcept
{
    pull(output, steadyNowUs());
}

void SyncedStream::pull(Buffer& output, std::int64_t timeUs) noexcept
{
    auto total = output.getNumSamples();

    for (auto start = 0; start < total; start += spec.maxOutputFrames)
    {
        auto block = output.getSubBuffer(start, spec.maxOutputFrames);
        pullBlock(block, timeUs);
    }
}

double SyncedStream::getEstimatedFill(std::int64_t timeUs) const noexcept
{
    auto pushTime = lastPushUs.load(std::memory_order_acquire);
    auto ready = fifo.getNumReady();

    // A push landing between the two reads would pair its frames with the time
    // before it; read again once if so.
    if (lastPushUs.load(std::memory_order_acquire) != pushTime)
    {
        pushTime = lastPushUs.load(std::memory_order_acquire);
        ready = fifo.getNumReady();
    }

    auto frames = lastPushFrames.load(std::memory_order_relaxed);
    auto interval = pushIntervalUs.load(std::memory_order_relaxed);

    // How far into the producer's cycle this is, 0 right after a push and 1 when
    // the next is due. Counting the last push as arrived only that far, centred
    // so the estimate averages to the real time-averaged fill.
    auto phase = 0.5;

    if (interval > 0.0)
        phase =
            std::clamp(static_cast<double>(timeUs - pushTime) / interval, 0.0, 1.0);

    auto estimate = ready + frames * (phase - 0.5);
    return std::clamp(estimate / fifo.getCapacity(), 0.0, 1.0);
}

void SyncedStream::pullBlock(Buffer& output, std::int64_t timeUs) noexcept
{
    auto count = output.getNumSamples();

    auto fill = getEstimatedFill(timeUs);

    if (priming.load(std::memory_order_relaxed))
    {
        // On the estimate, like the controller, so it starts on its target
        // rather than up to half a push under it.
        if (fill < controller.getSettings().targetFill)
        {
            output.clear();
            return;
        }

        priming.store(false, std::memory_order_relaxed);
    }

    auto adjust = 1.0;

    if (rateControlEnabled.load(std::memory_order_relaxed))
        adjust = controller.update(fill, count / spec.outputRate);
    else
        controller.reset();

    resampler.setRatioAdjust(adjust);
    ratioAdjust.store(adjust, std::memory_order_relaxed);

    auto needed =
        std::min(resampler.getInputFramesNeeded(count), scratch.getNumSamples());
    auto input = scratch.getSubBuffer(0, needed);
    auto got = fifo.read(input);

    if (got < needed)
    {
        // Underrun: what is missing plays as silence, and the stream primes
        // again before it carries on.
        input.getSubBuffer(got).clear();
        underruns.fetch_add(1, std::memory_order_relaxed);
        priming.store(true, std::memory_order_relaxed);
    }

    resampler.process(input, output);

    if (spec.dcBlockerHz > 0.0)
        dcBlocker.process(output);
}

double SyncedStream::getRatioAdjust() const noexcept
{
    return ratioAdjust.load(std::memory_order_relaxed);
}

void SyncedStream::setRateControlEnabled(bool shouldControl) noexcept
{
    rateControlEnabled.store(shouldControl, std::memory_order_relaxed);
}

bool SyncedStream::isRateControlEnabled() const noexcept
{
    return rateControlEnabled.load(std::memory_order_relaxed);
}

bool SyncedStream::isPriming() const noexcept
{
    return priming.load(std::memory_order_relaxed);
}

std::int64_t SyncedStream::getUnderruns() const noexcept
{
    return underruns.load(std::memory_order_relaxed);
}

} // namespace MakeASound::AudioSync
