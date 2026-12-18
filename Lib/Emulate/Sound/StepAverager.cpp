#include "StepAverager.h"

#include <cassert>
#include <numeric>

namespace Emulate
{
StepAverager::StepAverager(Clock stepRate, int outputRate)
{
    assert(stepRate.hz > 0 && stepRate.divider > 0 && outputRate > 0);

    // A step lasts divider / hz seconds and a sample 1 / outputRate: in units
    // of 1 / (hz * outputRate) seconds, divider * outputRate and hz.
    auto step = stepRate.divider * static_cast<std::uint64_t>(outputRate);
    auto sample = stepRate.hz;
    auto common = std::gcd(step, sample);

    unitsPerStep = static_cast<std::int64_t>(step / common);
    unitsPerSample = static_cast<std::int64_t>(sample / common);
}

double StepAverager::getStepsPerSample() const noexcept
{
    return static_cast<double>(unitsPerSample) / static_cast<double>(unitsPerStep);
}

void StepAverager::reset() noexcept
{
    stepUnitsLeft = 0;
    level = 0;
}

std::int16_t StepAverager::toSample(std::int64_t sum) const noexcept
{
    // Rounded to nearest, halves away from zero, the same for either sign.
    auto half = unitsPerSample / 2;
    auto value =
        sum >= 0 ? (sum + half) / unitsPerSample : -((-sum + half) / unitsPerSample);

    return static_cast<std::int16_t>(std::clamp<std::int64_t>(value, -32768, 32767));
}

void StepAverager::reflect(Miro::Reflector& ref)
{
    MIRO_FIELDS(ref, stepUnitsLeft, level)
}

} // namespace Emulate
