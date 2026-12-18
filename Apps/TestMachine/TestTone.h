#pragma once

#include <Emulate/Sound/SoundDevice.h>

#include <cstdint>

namespace Emulate
{
// A quiet triangle wave, as a sound device: integer arithmetic only, so the same
// frequency and sample rate give the same samples on every platform and
// compiler, the way a real sound chip's output does. Its phase is part of the
// machine's save state.
class TestTone final : public SoundDevice
{
public:
    TestTone(Scheduler& scheduler, int frequencyToUse, int sampleRateToUse);

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

    // About -30 dBFS: audible, never loud.
    static constexpr int peak = 1024;

protected:
    void render(eacp::Span<std::int16_t> output) override;

private:
    std::uint32_t phase = 0;
    std::uint32_t increment = 0;
};
} // namespace Emulate
