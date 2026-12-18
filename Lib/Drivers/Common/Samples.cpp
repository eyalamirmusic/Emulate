#include "Samples.h"

#include <MakeASound/Files/MemoryStreams.h>
#include <MakeASound/Files/WavReader.h>

#include <Emulate/Core/Time.h>

#include <algorithm>

namespace Emulate
{
namespace
{
constexpr int readChunkFrames = 4096;

std::int16_t mixToMono(const eacp::Vector<eacp::Vector<std::int32_t>>& channels,
                       int index)
{
    auto sum = std::int64_t {0};

    for (auto& channel: channels)
        sum += channel[index] >> 16;

    return static_cast<std::int16_t>(sum / channels.size());
}
} // namespace

std::optional<Sample> decodeWav(eacp::Span<const std::uint8_t> bytes)
{
    auto source = MakeASound::Files::MemorySource {bytes};
    auto reader = MakeASound::Files::WavReader {};

    if (!reader.open(source) || reader.numChannels() <= 0
        || reader.sampleRate() < 1.0)
        return std::nullopt;

    auto numChannels = reader.numChannels();
    auto numFrames = reader.numFrames();

    auto channels = eacp::Vector<eacp::Vector<std::int32_t>> {};
    auto pointers = eacp::Vector<std::int32_t*> {};
    channels.resize(numChannels);

    for (auto& channel: channels)
    {
        channel.resize(readChunkFrames, 0);
        pointers.add(channel.data());
    }

    auto sample = Sample {};
    sample.sampleRate = static_cast<int>(reader.sampleRate());
    sample.data.reserve(static_cast<int>(numFrames));

    for (auto start = std::int64_t {0}; start < numFrames; start += readChunkFrames)
    {
        auto count = static_cast<int>(
            std::min<std::int64_t>(readChunkFrames, numFrames - start));

        if (!reader.readInt32(start, count, pointers.data()))
            return std::nullopt;

        for (auto i = 0; i < count; ++i)
            sample.data.add(mixToMono(channels, i));
    }

    return sample;
}

Sample resample(const Sample& sample, int newRate)
{
    if (sample.isEmpty() || sample.sampleRate <= 0 || newRate <= 0
        || sample.sampleRate == newRate)
        return sample;

    auto oldRate = static_cast<std::uint64_t>(sample.sampleRate);
    auto rate = static_cast<std::uint64_t>(newRate);
    auto inputFrames = static_cast<std::uint64_t>(sample.data.size());
    auto outputFrames = static_cast<int>(mulDivFloor(inputFrames, rate, oldRate));

    auto result = Sample {};
    result.sampleRate = newRate;
    result.data.reserve(outputFrames);

    for (auto i = 0; i < outputFrames; ++i)
    {
        // The source position in 16.16 fixed point.
        auto position =
            mulDivFloor(static_cast<std::uint64_t>(i) << 16, oldRate, rate);
        auto index = static_cast<int>(position >> 16);
        auto fraction = static_cast<std::int64_t>(position & 0xFFFF);
        auto next = std::min(index + 1, sample.data.size() - 1);

        auto from = std::int64_t {sample.data[index]};
        auto to = std::int64_t {sample.data[next]};
        auto value = from + (((to - from) * fraction) >> 16);
        result.data.add(static_cast<std::int16_t>(value));
    }

    return result;
}

SampleSet loadSamples(const RomSource& source,
                      const eacp::Vector<std::string>& names)
{
    auto samples = SampleSet {};

    for (auto& name: names)
    {
        auto sample = Sample {};

        if (auto bytes = source.read(name))
            if (auto decoded = decodeWav(*bytes))
                sample = std::move(*decoded);

        samples.add(std::move(sample));
    }

    return samples;
}

} // namespace Emulate
