#include "Pacing.h"

#include <AudioSync/RateController.h>

#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <cmath>

namespace Emulate
{
namespace
{
// An interval this many periods long or more is a stall, not missed refreshes.
constexpr double stallPeriods = 4.5;

double getMismatch(double machineHz, double displayHz, int refreshesPerFrame)
{
    return std::abs(displayHz / refreshesPerFrame - machineHz) / machineHz;
}

int getNearestRefreshesPerFrame(double machineHz, double displayHz)
{
    auto ratio = std::lround(displayHz / machineHz);
    return static_cast<int>(std::clamp(ratio, 1L, long {maxRefreshesPerFrame}));
}
} // namespace

std::string_view getName(PacingMode mode) noexcept
{
    switch (mode)
    {
        case PacingMode::automatic:
            break;
        case PacingMode::display:
            return "display";
        case PacingMode::audio:
            return "audio";
    }

    return "auto";
}

std::optional<PacingMode> parsePacingMode(std::string_view name)
{
    using eacp::Strings::equalsCaseInsensitive;

    if (equalsCaseInsensitive(name, "auto"))
        return PacingMode::automatic;

    if (equalsCaseInsensitive(name, "display"))
        return PacingMode::display;

    if (equalsCaseInsensitive(name, "audio"))
        return PacingMode::audio;

    return std::nullopt;
}

double getMaxDisplayMismatch() noexcept
{
    return MakeASound::AudioSync::RateController::Settings {}.maxDeviation / 2.0;
}

Pacing choosePacing(PacingMode mode,
                    double machineHz,
                    std::optional<double> displayHz,
                    bool hasAudio,
                    double maxMismatch) noexcept
{
    auto hasRates = machineHz > 0.0 && displayHz.has_value() && *displayHz > 0.0;

    if (mode == PacingMode::audio && hasAudio)
        return {.isByAudio = true};

    if (!hasRates)
        return {};

    if (mode == PacingMode::display)
        return {.refreshesPerFrame =
                    getNearestRefreshesPerFrame(machineHz, *displayHz)};

    auto best = Pacing {.isByAudio = true};
    auto bestMismatch = maxMismatch;

    for (auto refreshes = 1; refreshes <= maxRefreshesPerFrame; ++refreshes)
    {
        auto mismatch = getMismatch(machineHz, *displayHz, refreshes);

        if (mismatch <= bestMismatch)
        {
            best = {.refreshesPerFrame = refreshes};
            bestMismatch = mismatch;
        }
    }

    if (best.isByAudio && !hasAudio)
        return {};

    return best;
}

void RefreshRateMeter::addRefresh(double timeSeconds) noexcept
{
    if (hasTime && timeSeconds > lastTime)
    {
        intervals[next] = timeSeconds - lastTime;
        next = (next + 1) % numIntervals;
        numStored = std::min(numStored + 1, numIntervals);
    }

    lastTime = timeSeconds;
    hasTime = true;
}

void RefreshRateMeter::reset() noexcept
{
    numStored = 0;
    next = 0;
    lastTime = 0.0;
    hasTime = false;
}

std::optional<double> RefreshRateMeter::getRate() const noexcept
{
    if (numStored < minIntervals)
        return std::nullopt;

    auto sorted = intervals;
    auto begin = sorted.begin();
    auto middle = begin + numStored / 2;
    std::nth_element(begin, middle, begin + numStored);

    auto period = *middle;

    if (period <= 0.0)
        return std::nullopt;

    auto periods = 0L;
    auto seconds = 0.0;

    for (auto i = 0; i < numStored; ++i)
    {
        auto interval = intervals[i];

        if (interval > stallPeriods * period)
            continue;

        periods += std::max(1L, std::lround(interval / period));
        seconds += interval;
    }

    if (seconds <= 0.0)
        return std::nullopt;

    return static_cast<double>(periods) / seconds;
}

int getFramesToRun(int wantedSamples, double samplesPerFrame, int maxFrames) noexcept
{
    if (wantedSamples <= 0 || maxFrames <= 0)
        return 0;

    if (samplesPerFrame <= 0.0)
        return 1;

    auto frames = std::ceil(wantedSamples / samplesPerFrame);
    return static_cast<int>(std::min(frames, static_cast<double>(maxFrames)));
}

eacp::Time::MS getAudioWait(int wantedSamples, double sampleRate) noexcept
{
    auto minWait = std::int64_t {1};

    if (wantedSamples >= 0 || sampleRate <= 0.0)
        return eacp::Time::MS {minWait};

    auto surplusMs = std::floor(-wantedSamples * 1000.0 / sampleRate);
    auto wait = std::clamp(
        static_cast<std::int64_t>(surplusMs), minWait, maxAudioWait.count);
    return eacp::Time::MS {wait};
}
} // namespace Emulate
