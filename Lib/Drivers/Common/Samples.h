#pragma once

#include "RomSource.h"

#include <cstdint>
#include <optional>
#include <string>

namespace Emulate
{
// A recorded sound, mono 16-bit at its own rate. An empty sample is a slot
// with nothing to play.
struct Sample
{
    bool isEmpty() const noexcept { return data.empty(); }

    eacp::Vector<std::int16_t> data;
    int sampleRate = 0;
};

// A board's samples, one per sound slot, in the board's slot order.
using SampleSet = eacp::Vector<Sample>;

// A WAV file's frames mixed down to mono. Nullopt when the bytes are not a
// WAV the reader understands.
std::optional<Sample> decodeWav(eacp::Span<const std::uint8_t> bytes);

// The sample at another rate, by linear interpolation in fixed point, so the
// result is the same on every platform.
Sample resample(const Sample& sample, int newRate);

// A sample per name, from WAV files in the source. A missing or unreadable file
// leaves its slot empty: a machine plays silence there.
SampleSet loadSamples(const RomSource& source,
                      const eacp::Vector<std::string>& names);

} // namespace Emulate
