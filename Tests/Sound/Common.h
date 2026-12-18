#pragma once

// Shared by the sound chip suites: rendering a chip over a span of machine
// time, measuring a tone's frequency from its threshold crossings, and the
// statistics the volume and mixer tests compare.

#include <Emulate/Emulate.h>
#include <Emulate/Sound/AY8910.h>
#include <Emulate/Sound/SN76489.h>
#include <Emulate/Sound/Wavetable.h>

#include <eacp/Core/Utils/Hash.h>

#include <algorithm>
#include <cstdint>

namespace SoundTestSupport
{
using Emulate::Clock;
using Emulate::Scheduler;
using Emulate::SoundDevice;
using Emulate::Time;
using Samples = eacp::Vector<std::int16_t>;

constexpr int sampleRate = 48'000;

// Advances the scheduler (no processors, so only time moves) and takes what
// the chip rendered up to there.
inline Samples renderUntil(Scheduler& scheduler, SoundDevice& chip, Time end)
{
    scheduler.runUntil(end);
    chip.update();

    auto pending = chip.getPending();
    auto samples = Samples {};

    for (auto sample: pending)
        samples.add(sample);

    chip.discardPending(pending.size());
    return samples;
}

inline Samples renderFor(Scheduler& scheduler, SoundDevice& chip, Time duration)
{
    return renderUntil(scheduler, chip, scheduler.getCurrentTime() + duration);
}

inline int minimum(const Samples& samples)
{
    return samples.empty() ? 0 : *std::min_element(samples.begin(), samples.end());
}

inline int maximum(const Samples& samples)
{
    return samples.empty() ? 0 : *std::max_element(samples.begin(), samples.end());
}

inline double mean(const Samples& samples)
{
    auto sum = 0.0;

    for (auto sample: samples)
        sum += sample;

    return samples.empty() ? 0.0 : sum / samples.size();
}

// The frequency of a periodic signal, from its upward crossings of the
// halfway level: whole cycles between the first and last crossing, over the
// time between them, with each crossing placed by linear interpolation.
inline double measureFrequency(const Samples& samples, int rate = sampleRate)
{
    auto threshold = (minimum(samples) + maximum(samples)) / 2.0;
    auto first = -1.0;
    auto last = -1.0;
    auto cycles = -1;

    for (auto i = 1; i < samples.size(); ++i)
    {
        double a = samples[i - 1];
        double b = samples[i];

        if (a < threshold && b >= threshold)
        {
            auto at = (i - 1) + (threshold - a) / (b - a);

            if (first < 0.0)
                first = at;

            last = at;
            ++cycles;
        }
    }

    if (cycles <= 0)
        return 0.0;

    return cycles * rate / (last - first);
}

inline std::uint64_t hashOf(const Samples& samples)
{
    return eacp::Hashing::fnv1a64({reinterpret_cast<const char*>(samples.data()),
                                   samples.getSize() * sizeof(std::int16_t)});
}

inline bool isConstant(const Samples& samples)
{
    return minimum(samples) == maximum(samples);
}

} // namespace SoundTestSupport
