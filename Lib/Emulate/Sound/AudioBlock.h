#pragma once

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>

namespace Emulate
{
// One frame's audio as a machine hands it over: 16-bit signed samples,
// interleaved, at the machine's own output rate. The number of sample frames
// varies from frame to frame (800 or 801 at 48 kHz and 59.94 Hz), and the sum
// over frames follows the machine clock exactly. Integers so the headless
// runner's hashes match across compilers and platforms.
struct AudioBlock
{
    int getNumFrames() const noexcept
    {
        return numChannels > 0 ? samples.size() / numChannels : 0;
    }

    std::uint64_t hash() const noexcept;

    int sampleRate = 48000;
    int numChannels = 1;
    eacp::Vector<std::int16_t> samples;
};

} // namespace Emulate
