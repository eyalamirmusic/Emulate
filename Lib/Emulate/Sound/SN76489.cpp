#include "SN76489.h"

#include <bit>
#include <cassert>

namespace Emulate
{
SN76489::SN76489(std::string_view name,
                 Scheduler& scheduler,
                 Clock clock,
                 int sampleRate,
                 Options optionsToUse)
    : SoundDevice(name, scheduler, sampleRate)
    , options(optionsToUse)
    , inputClock(clock)
    , averager(Clock::fromHz(clock.hz,
                             clock.divider
                                 * static_cast<std::uint64_t>(options.clockDivider)),
               sampleRate)
{
    assert(options.noiseWidth >= 2 && options.noiseWidth <= 32);
    reset();
}

void SN76489::reset()
{
    periods.fill(0);
    attenuations.fill(15);
    latched = 0;
    counters.fill(0);
    outputs.fill(false);
    setNoiseControl(0);
    averager.reset();
}

Time SN76489::getReadyDelay() const noexcept
{
    return inputClock.timeOf(readyClocks);
}

void SN76489::setNoiseControl(int value) noexcept
{
    noiseControl = value & 0x07;
    noiseShift = 1u << (options.noiseWidth - 1);
}

void SN76489::write(std::uint8_t value)
{
    update();

    if ((value & 0x80) != 0)
        latched = (value >> 4) & 0x07;

    auto channel = latched >> 1;
    auto isVolume = (latched & 1) != 0;

    if (isVolume)
    {
        attenuations[channel] = value & 0x0F;
    }
    else if (channel == 3)
    {
        setNoiseControl(value & 0x07);
    }
    else if ((value & 0x80) != 0)
    {
        periods[channel] = (periods[channel] & 0x3F0) | (value & 0x0F);
    }
    else
    {
        periods[channel] = ((value & 0x3F) << 4) | (periods[channel] & 0x0F);
    }
}

bool SN76489::isHeldHigh(int channel) const noexcept
{
    return !options.zeroPeriodIsMaximum && periods[channel] <= 1;
}

void SN76489::shiftNoise() noexcept
{
    auto white = (noiseControl & 0x04) != 0;
    auto feedback = white ? std::popcount(noiseShift & options.whiteNoiseTaps) & 1u
                          : noiseShift & 1u;

    noiseShift =
        (noiseShift >> 1)
        | (static_cast<std::uint32_t>(feedback) << (options.noiseWidth - 1));
}

int SN76489::step()
{
    auto toneThreeRose = false;

    for (auto channel = 0; channel < numTones; ++channel)
    {
        if (--counters[channel] > 0)
            continue;

        auto period = periods[channel];

        if (period == 0)
            period = options.zeroPeriodIsMaximum ? 0x400 : 1;

        counters[channel] = period;
        outputs[channel] = !outputs[channel];

        if (channel == 2 && outputs[channel])
            toneThreeRose = true;
    }

    auto noiseRate = noiseControl & 0x03;

    if (noiseRate == 3)
    {
        if (toneThreeRose)
            shiftNoise();
    }
    else if (--counters[3] <= 0)
    {
        counters[3] = 0x10 << noiseRate;
        outputs[3] = !outputs[3];

        if (outputs[3])
            shiftNoise();
    }

    auto total = 0;

    for (auto channel = 0; channel < numTones; ++channel)
        if (outputs[channel] || isHeldHigh(channel))
            total += volumes[attenuations[channel]];

    if ((noiseShift & 1u) != 0)
        total += volumes[attenuations[3]];

    return total;
}

void SN76489::render(eacp::Span<std::int16_t> output)
{
    averager.render(output, [this] { return step(); });
}

void SN76489::reflect(Miro::Reflector& ref)
{
    SoundDevice::reflect(ref);
    MIRO_FIELDS(ref,
                periods,
                attenuations,
                noiseControl,
                latched,
                counters,
                outputs,
                noiseShift)
    ref["averager"](averager);
}

} // namespace Emulate
