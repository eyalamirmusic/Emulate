#include "Wavetable.h"

namespace Emulate
{
namespace
{
constexpr std::uint32_t frequencyMask = (1u << Wavetable::frequencyBits) - 1;
constexpr int indexShift = Wavetable::frequencyBits - 5;
} // namespace

Wavetable::Wavetable(std::string_view name,
                     Scheduler& scheduler,
                     Clock stepRate,
                     int sampleRate)
    : SoundDevice(name, scheduler, sampleRate)
    , averager(stepRate, sampleRate)
{
}

void Wavetable::reset()
{
    voices.fill(Voice {});
    enabled = true;
    averager.reset();
}

void Wavetable::setWaveforms(eacp::Span<const std::uint8_t> prom)
{
    update();

    auto count = prom.size() / samplesPerWaveform * samplesPerWaveform;
    waveforms.clear();

    for (auto i = 0; i < count; ++i)
        waveforms.add(static_cast<std::uint8_t>(prom[i] & 0x0F));
}

void Wavetable::setNibble(std::uint32_t& value,
                          int nibble,
                          std::uint8_t data) noexcept
{
    auto shift = nibble * 4;
    value = (value & ~(0xFu << shift))
            | (static_cast<std::uint32_t>(data & 0x0F) << shift);
}

void Wavetable::write(int address, std::uint8_t value)
{
    update();

    address &= numRegisters - 1;
    value &= 0x0F;

    // Each half (accumulators below 0x10, frequencies above) holds one block
    // per voice: voice 1 at offsets 0-5 with nibbles 0-4, voices 2 and 3 at
    // 6-10 and 11-15 with nibbles 1-4. The last offset of each block, nibble
    // "5", is the waveform in the low half and the volume in the high one.
    struct Block
    {
        int voice;
        int nibble;
    };

    auto locate = [](int offset) -> Block
    {
        if (offset < 6)
            return {0, offset};

        if (offset < 11)
            return {1, offset - 5};

        return {2, offset - 10};
    };

    auto high = address >= 0x10;
    auto block = locate(address & 0x0F);
    auto isLast = block.nibble == 5;
    auto& voice = voices[block.voice];

    if (isLast)
    {
        if (high)
            voice.volume = value;
        else
            voice.waveform = value & 0x07;

        return;
    }

    setNibble(high ? voice.frequency : voice.accumulator, block.nibble, value);
}

void Wavetable::setFrequency(int voice, std::uint32_t value)
{
    update();
    voices[voice].frequency = value & frequencyMask;
}

void Wavetable::setVolume(int voice, int value)
{
    update();
    voices[voice].volume = value & 0x0F;
}

void Wavetable::setWaveform(int voice, int value)
{
    update();
    voices[voice].waveform = value & 0x07;
}

void Wavetable::setEnabled(bool shouldBeEnabled)
{
    update();
    enabled = shouldBeEnabled;
}

int Wavetable::step()
{
    auto total = 0;
    auto count = waveforms.size() / samplesPerWaveform;

    for (auto& voice: voices)
    {
        voice.accumulator = (voice.accumulator + voice.frequency) & frequencyMask;

        if (count == 0 || voice.volume == 0)
            continue;

        auto index = static_cast<int>(voice.accumulator >> indexShift);
        auto sample =
            waveforms[(voice.waveform % count) * samplesPerWaveform + index];
        total += sample * voice.volume;
    }

    return enabled ? total * outputScale : 0;
}

void Wavetable::render(eacp::Span<std::int16_t> output)
{
    averager.render(output, [this] { return step(); });
}

void Wavetable::reflect(Miro::Reflector& ref)
{
    SoundDevice::reflect(ref);
    MIRO_FIELDS(ref, voices, enabled)
    ref["averager"](averager);
}

} // namespace Emulate
