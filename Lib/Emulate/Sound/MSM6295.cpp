#include "MSM6295.h"

#include <algorithm>

namespace Emulate
{
int OkiAdpcm::decode(int code) noexcept
{
    auto step = stepSizes[stepIndex];
    auto difference = step >> 3;

    if ((code & 0x04) != 0)
        difference += step;

    if ((code & 0x02) != 0)
        difference += step >> 1;

    if ((code & 0x01) != 0)
        difference += step >> 2;

    if ((code & 0x08) != 0)
        difference = -difference;

    signal = std::clamp(signal + difference, minSignal, maxSignal);
    stepIndex = std::clamp(stepIndex + indexShifts[code & 0x07], 0, numSteps - 1);

    return signal;
}

void OkiAdpcm::reset() noexcept
{
    signal = 0;
    stepIndex = 0;
}

MSM6295::MSM6295(std::string_view name,
                 Scheduler& scheduler,
                 Clock clock,
                 int sampleRate,
                 bool ssPinHigh)
    : SoundDevice(name, scheduler, sampleRate)
    , inputClock(clock)
    , averagerHigh(Clock::fromHz(clock.hz, clock.divider * dividerSsHigh),
                   sampleRate)
    , averagerLow(Clock::fromHz(clock.hz, clock.divider * dividerSsLow), sampleRate)
    , ssHigh(ssPinHigh)
{
    reset();
}

void MSM6295::reset()
{
    for (auto& voice: voices)
        voice = {};

    latchedPhrase = -1;
    averagerHigh.reset();
    averagerLow.reset();
}

void MSM6295::setRom(eacp::Span<const std::uint8_t> rom)
{
    update();

    sampleRom.clear();

    for (auto byte: rom)
        sampleRom.add(byte);
}

Clock MSM6295::getStepRate() const noexcept
{
    return Clock::fromHz(
        inputClock.hz, inputClock.divider * (ssHigh ? dividerSsHigh : dividerSsLow));
}

void MSM6295::setBank(int bankToUse)
{
    if (bankToUse == bank)
        return;

    update();
    bank = bankToUse;
}

void MSM6295::setSsPin(bool high)
{
    if (high == ssHigh)
        return;

    update();
    ssHigh = high;
    averager().reset();
}

std::uint8_t MSM6295::readRom(std::uint32_t address) const noexcept
{
    if (sampleRom.empty())
        return 0;

    auto full =
        static_cast<std::uint64_t>(bank) * addressSpace + (address & addressMask);
    return sampleRom[static_cast<int>(
        full % static_cast<std::uint64_t>(sampleRom.size()))];
}

std::uint32_t MSM6295::readAddress(std::uint32_t at) const noexcept
{
    auto value = (static_cast<std::uint32_t>(readRom(at)) << 16)
                 | (static_cast<std::uint32_t>(readRom(at + 1)) << 8)
                 | static_cast<std::uint32_t>(readRom(at + 2));

    return value & addressMask;
}

void MSM6295::start(int voice, int phrase, int attenuation)
{
    auto& target = voices[voice];

    if (target.playing)
        return;

    auto entry = static_cast<std::uint32_t>(phrase * phraseEntryBytes);

    target.playing = true;
    target.address = readAddress(entry);
    target.end = readAddress(entry + 3);
    target.lowNibble = false;
    target.attenuation = attenuation;
    target.adpcm.reset();
}

void MSM6295::write(std::uint8_t value)
{
    update();

    if (latchedPhrase >= 0)
    {
        auto phrase = latchedPhrase;
        latchedPhrase = -1;

        for (auto voice = 0; voice < numVoices; ++voice)
            if ((value & (0x10 << voice)) != 0)
                start(voice, phrase, value & 0x0F);

        return;
    }

    if ((value & 0x80) != 0)
    {
        latchedPhrase = value & 0x7F;
        return;
    }

    for (auto voice = 0; voice < numVoices; ++voice)
        if ((value & (0x08 << voice)) != 0)
            voices[voice].playing = false;
}

std::uint8_t MSM6295::readStatus()
{
    update();

    auto status = std::uint8_t {0xF0};

    for (auto voice = 0; voice < numVoices; ++voice)
        if (voices[voice].playing)
            status |= static_cast<std::uint8_t>(1 << voice);

    return status;
}

int MSM6295::step()
{
    auto total = 0;

    for (auto& voice: voices)
    {
        if (!voice.playing)
            continue;

        auto byte = readRom(voice.address);
        auto code = voice.lowNibble ? byte & 0x0F : byte >> 4;
        auto signal = voice.adpcm.decode(code);

        total += signal * gains[voice.attenuation];

        if (voice.lowNibble)
        {
            if (voice.address == voice.end)
                voice.playing = false;
            else
                voice.address = (voice.address + 1) & addressMask;
        }

        voice.lowNibble = !voice.lowNibble;
    }

    // Four voices of 12 bits at gain 256/256 span 16 bits after / 64.
    return total / 64;
}

void MSM6295::render(eacp::Span<std::int16_t> output)
{
    averager().render(output, [this] { return step(); });
}

void MSM6295::reflect(Miro::Reflector& ref)
{
    SoundDevice::reflect(ref);
    MIRO_FIELDS(ref, voices, latchedPhrase, bank, ssHigh)
    ref["averagerHigh"](averagerHigh);
    ref["averagerLow"](averagerLow);
}

} // namespace Emulate
