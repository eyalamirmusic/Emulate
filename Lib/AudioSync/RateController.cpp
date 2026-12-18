#include "RateController.h"

#include <MakeASound/Common/Math.h>

#include <algorithm>
#include <cmath>

namespace MakeASound::AudioSync
{

void RateController::prepare(const Settings& settingsToUse,
                             double inputFramesPerSecond,
                             int capacityFrames) noexcept
{
    settings = settingsToUse;
    settings.targetFill = std::clamp(settings.targetFill, 0.05, 0.95);
    settings.maxDeviation = std::clamp(settings.maxDeviation, 0.0, 0.5);
    settings.responseSeconds = std::max(1e-3, settings.responseSeconds);
    settings.damping = std::max(0.0, settings.damping);
    settings.smoothingSeconds = std::max(0.0, settings.smoothingSeconds);

    // With u = adjust - 1 and e = fill - target, the FIFO obeys
    // de/dt = -plant * (u - drift), plant = rate / capacity. PI control,
    // u = Kp e + Ki integral(e), closes that into s^2 + plant Kp s + plant Ki,
    // which matches s^2 + 2 zeta w s + w^2 for these gains.
    auto plant = std::max(1e-9, inputFramesPerSecond)
                 / static_cast<double>(std::max(1, capacityFrames));
    auto naturalFrequency = 1.0 / settings.responseSeconds;

    proportionalGain = 2.0 * settings.damping * naturalFrequency / plant;
    integralGain = naturalFrequency * naturalFrequency / plant;

    reset();
}

void RateController::reset() noexcept
{
    smoothedFill = settings.targetFill;
    integral = 0.0;
    adjust = 1.0;
    hasReading = false;
}

double RateController::update(double fillLevel, double elapsedSeconds) noexcept
{
    auto fill = std::clamp(Math::finiteOr(fillLevel, smoothedFill), 0.0, 1.0);
    auto elapsed = std::max(0.0, Math::finiteOr(elapsedSeconds, 0.0));

    if (!hasReading || settings.smoothingSeconds <= 0.0)
        smoothedFill = fill;
    else
        smoothedFill += (1.0 - std::exp(-elapsed / settings.smoothingSeconds))
                        * (fill - smoothedFill);

    hasReading = true;

    auto error = smoothedFill - settings.targetFill;
    auto limit = settings.maxDeviation;
    auto candidate = integral + error * elapsed;
    auto unclamped = proportionalGain * error + integralGain * candidate;

    // Conditional integration: the integral only grows while that does not push
    // the output further into the clamp.
    auto saturatedHigh = unclamped > limit && error > 0.0;
    auto saturatedLow = unclamped < -limit && error < 0.0;

    if (!saturatedHigh && !saturatedLow)
        integral = candidate;

    auto deviation = proportionalGain * error + integralGain * integral;
    adjust = 1.0 + std::clamp(deviation, -limit, limit);
    return adjust;
}

} // namespace MakeASound::AudioSync
