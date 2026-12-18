#pragma once

#include "Samples.h"

#include <Emulate/Sound/SoundDevice.h>

#include <cstdint>

namespace Emulate
{
// Plays recorded samples in place of a board's discrete sound circuits: one
// voice per trigger bit. A rising trigger starts its sample from the top; a
// looping voice plays for as long as its trigger is held and stops when it
// falls, a one-shot voice plays to its end. A voice with no sample is silent,
// so a machine with no samples supplied plays nothing.
//
// The samples are the caller's, not the machine's state: a save state keeps
// only where each voice is.
class SamplePlayer : public SoundDevice
{
public:
    SamplePlayer(std::string_view name,
                 Scheduler& scheduler,
                 int sampleRate,
                 int numVoices);

    int getNumVoices() const noexcept { return voices.size(); }

    // Resampled to the player's rate here, once.
    void setSample(int voice, const Sample& sample);
    void setLooping(int voice, bool shouldLoop);

    // Bit n is voice n's trigger. Renders up to now with the old triggers
    // first, so a sound starts at the machine time of the write.
    void setTriggers(std::uint32_t newTriggers);
    std::uint32_t getTriggers() const noexcept { return triggers; }

    // An amplifier enable: while off, voices run on but nothing is heard.
    void setEnabled(bool shouldBeEnabled);

    bool isPlaying(int voice) const noexcept { return voices[voice].playing; }

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

protected:
    void render(eacp::Span<std::int16_t> output) override;

private:
    struct Voice
    {
        MIRO_REFLECT(position, playing)

        int position = 0;
        bool playing = false;
    };

    struct Sound
    {
        Sample sample;
        bool looping = false;
    };

    std::int32_t nextValue(int index);

    eacp::Vector<Voice> voices;
    eacp::Vector<Sound> sounds;
    std::uint32_t triggers = 0;
    bool enabled = true;
};

} // namespace Emulate
