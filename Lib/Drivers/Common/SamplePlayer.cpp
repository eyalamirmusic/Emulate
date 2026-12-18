#include "SamplePlayer.h"

#include <algorithm>
#include <cassert>
#include <limits>

namespace Emulate
{
SamplePlayer::SamplePlayer(std::string_view name,
                           Scheduler& scheduler,
                           int sampleRate,
                           int numVoices)
    : SoundDevice(name, scheduler, sampleRate)
{
    assert(numVoices > 0 && numVoices <= 32);

    voices.resize(numVoices);
    sounds.resize(numVoices);
}

void SamplePlayer::setSample(int voice, const Sample& sample)
{
    sounds[voice].sample = resample(sample, getSampleRate());
}

void SamplePlayer::setLooping(int voice, bool shouldLoop)
{
    sounds[voice].looping = shouldLoop;
}

void SamplePlayer::setTriggers(std::uint32_t newTriggers)
{
    if (newTriggers == triggers)
        return;

    update();

    for (auto index = 0; index < voices.size(); ++index)
    {
        auto bit = std::uint32_t {1} << index;
        auto wasOn = (triggers & bit) != 0;
        auto isOn = (newTriggers & bit) != 0;
        auto& voice = voices[index];

        if (isOn && !wasOn)
        {
            voice.position = 0;
            voice.playing = !sounds[index].sample.isEmpty();
        }
        else if (!isOn && wasOn && sounds[index].looping)
        {
            voice.playing = false;
        }
    }

    triggers = newTriggers;
}

void SamplePlayer::setEnabled(bool shouldBeEnabled)
{
    if (shouldBeEnabled == enabled)
        return;

    update();
    enabled = shouldBeEnabled;
}

void SamplePlayer::reset()
{
    for (auto& voice: voices)
        voice = {};

    triggers = 0;
    enabled = true;
}

std::int32_t SamplePlayer::nextValue(int index)
{
    auto& voice = voices[index];
    auto& sound = sounds[index];
    auto& data = sound.sample.data;

    if (!voice.playing || voice.position >= data.size())
    {
        voice.playing = false;
        return 0;
    }

    auto value = std::int32_t {data[voice.position]};

    if (++voice.position >= data.size())
    {
        voice.position = 0;
        voice.playing = sound.looping;
    }

    return value;
}

void SamplePlayer::render(eacp::Span<std::int16_t> output)
{
    constexpr auto low = std::int32_t {std::numeric_limits<std::int16_t>::min()};
    constexpr auto high = std::int32_t {std::numeric_limits<std::int16_t>::max()};

    for (auto& sample: output)
    {
        auto sum = std::int32_t {0};

        for (auto index = 0; index < voices.size(); ++index)
            sum += nextValue(index);

        sample = enabled ? static_cast<std::int16_t>(std::clamp(sum, low, high))
                         : std::int16_t {0};
    }
}

void SamplePlayer::reflect(Miro::Reflector& ref)
{
    SoundDevice::reflect(ref);
    MIRO_FIELDS(ref, voices, triggers, enabled)
}

} // namespace Emulate
