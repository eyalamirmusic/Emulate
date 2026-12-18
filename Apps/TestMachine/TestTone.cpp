#include "TestTone.h"

namespace Emulate
{
namespace
{
std::uint32_t phaseIncrement(int frequency, int sampleRate) noexcept
{
    auto cycle = std::uint64_t {1} << 32;
    return static_cast<std::uint32_t>(cycle * static_cast<std::uint64_t>(frequency)
                                      / static_cast<std::uint64_t>(sampleRate));
}
} // namespace

TestTone::TestTone(Scheduler& scheduler, int frequencyToUse, int sampleRateToUse)
    : SoundDevice("tone", scheduler, sampleRateToUse)
    , increment(phaseIncrement(frequencyToUse, sampleRateToUse))
{
}

void TestTone::reset()
{
    phase = 0;
}

void TestTone::render(eacp::Span<std::int16_t> output)
{
    for (auto& sample: output)
    {
        auto position = static_cast<int>(phase >> 16);
        auto triangle = (position < 32768 ? position : 65535 - position) - 16384;
        phase += increment;

        sample = static_cast<std::int16_t>(triangle * peak / 16384);
    }
}

void TestTone::reflect(Miro::Reflector& ref)
{
    SoundDevice::reflect(ref);
    MIRO_FIELDS(ref, phase)
}
} // namespace Emulate
