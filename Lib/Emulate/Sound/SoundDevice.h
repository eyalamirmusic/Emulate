#pragma once

#include "../Core/Device.h"
#include "../Core/Time.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>

namespace Emulate
{
class Scheduler;

// A sound generator: a chip, a DAC, a sample player. It renders mono 16-bit
// samples at its own rate, on demand, up to a machine time. Call update()
// before anything changes what it plays (a register write, a sample trigger),
// so the samples before the change are rendered with the old state; the
// machine brings every sound device up to the frame end and mixes them.
class SoundDevice : public Device
{
public:
    SoundDevice(std::string_view name,
                Scheduler& schedulerToUse,
                int sampleRateToUse);

    // Renders up to the scheduler's current time.
    void update();
    void updateTo(Time time);

    int getSampleRate() const noexcept { return static_cast<int>(rate.hz); }

    // The samples rendered and not yet mixed. A device updated from inside a
    // slice can render a little past the frame end; the machine mixes only
    // the frame's share and keeps the rest for the next frame.
    eacp::Span<const std::int16_t> getPending() const noexcept { return pending; }
    void discardPending(int count);

    void reflect(Miro::Reflector& ref) override;

protected:
    // Fills `output` with the next samples, with the current state.
    virtual void render(eacp::Span<std::int16_t> output) = 0;

private:
    Scheduler& scheduler;
    Clock rate;
    std::int64_t rendered = 0;
    eacp::Vector<std::int16_t> pending;
};

} // namespace Emulate
