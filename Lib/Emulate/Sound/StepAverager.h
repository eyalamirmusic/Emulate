#pragma once

#include "../Core/Time.h"

#include <eacp/Core/Utils/Containers.h>

#include <Miro/Reflect.h>

#include <algorithm>
#include <cstdint>

namespace Emulate
{
// Brings a sound chip that runs on its own clock down to the machine's output
// rate. The chip is stepped at its internal rate (an AY at its clock / 8, an
// SN76489 at its clock / 16), and holds one output level from each step to
// the next. Each output sample is the exact average of that held level over
// the sample's span of time: a box filter, with every step weighted by how
// much of it falls inside the sample, so a step split across two samples
// counts in both by its share.
//
// All the arithmetic is in integers. One second is split into hz * sampleRate
// units (reduced by their common factor), so both a chip step and an output
// sample are a whole number of units and the averaging never rounds until the
// final division. The same input gives the same samples on every compiler.
class StepAverager
{
public:
    // `stepRate` is the chip's internal step rate (its input clock with the
    // internal divider folded in), `outputRate` the machine's sample rate.
    StepAverager(Clock stepRate, int outputRate);

    // Fills `output`, calling `step()` once per chip step for the next level
    // (any int, typically 0..32767); a level outside int16 is clamped.
    template <typename StepFunction>
    void render(eacp::Span<std::int16_t> output, StepFunction&& step)
    {
        for (auto& sample: output)
        {
            auto need = unitsPerSample;
            auto sum = std::int64_t {0};

            while (need > 0)
            {
                if (stepUnitsLeft == 0)
                {
                    level = step();
                    stepUnitsLeft = unitsPerStep;
                }

                auto take = std::min(need, stepUnitsLeft);
                sum += static_cast<std::int64_t>(level) * take;
                need -= take;
                stepUnitsLeft -= take;
            }

            sample = toSample(sum);
        }
    }

    // The chip steps per output sample, as a fraction: for tests and display.
    double getStepsPerSample() const noexcept;

    void reset() noexcept;

    void reflect(Miro::Reflector& ref);

private:
    std::int16_t toSample(std::int64_t sum) const noexcept;

    std::int64_t unitsPerStep = 1;
    std::int64_t unitsPerSample = 1;
    std::int64_t stepUnitsLeft = 0;
    int level = 0;
};

} // namespace Emulate
