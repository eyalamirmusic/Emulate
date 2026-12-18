#include "SampleFifo.h"

#include <algorithm>

namespace MakeASound::AudioSync
{
namespace
{
// Copies `count` frames of one channel into the ring at `start`, in the two runs
// either side of the wrap.
void copyIn(float* ring, int capacity, int start, const float* source, int count)
{
    auto first = std::min(count, capacity - start);
    std::copy_n(source, first, ring + start);
    std::copy_n(source + first, count - first, ring);
}

void copyOut(const float* ring, int capacity, int start, float* target, int count)
{
    auto first = std::min(count, capacity - start);
    std::copy_n(ring + start, first, target);
    std::copy_n(ring, count - first, target + first);
}
} // namespace

void SampleFifo::prepare(int numChannelsToUse, int capacityFrames)
{
    capacity = std::max(1, capacityFrames);
    storage.setSize(std::max(1, numChannelsToUse), capacity);
    reset();
}

void SampleFifo::reset() noexcept
{
    writeIndex.store(0, std::memory_order_relaxed);
    readIndex.store(0, std::memory_order_relaxed);
    dropped.store(0, std::memory_order_relaxed);
}

bool SampleFifo::write(const Buffer& source) noexcept
{
    auto count = source.getNumSamples();

    if (count <= 0)
        return true;

    if (count > getFreeSpace() || source.getNumChannels() <= 0)
    {
        dropped.fetch_add(count, std::memory_order_relaxed);
        return false;
    }

    auto write = writeIndex.load(std::memory_order_relaxed);
    auto start = static_cast<int>(write % capacity);
    auto sourceChannels = source.getNumChannels();

    for (auto channel = 0; channel < storage.getNumChannels(); ++channel)
    {
        auto* ring = storage.getChannelPointer(channel);

        if (sourceChannels == 1 || channel < sourceChannels)
        {
            auto from = sourceChannels == 1 ? 0 : channel;
            copyIn(ring, capacity, start, source.getChannelPointer(from), count);
            continue;
        }

        auto first = std::min(count, capacity - start);
        std::fill_n(ring + start, first, 0.0f);
        std::fill_n(ring, count - first, 0.0f);
    }

    // Release pairs with the consumer's acquire: whoever sees the new index also
    // sees the samples behind it.
    writeIndex.store(write + count, std::memory_order_release);
    return true;
}

int SampleFifo::getFreeSpace() const noexcept
{
    auto write = writeIndex.load(std::memory_order_relaxed);
    auto read = readIndex.load(std::memory_order_acquire);
    return capacity - static_cast<int>(write - read);
}

int SampleFifo::read(Buffer& destination) noexcept
{
    auto read = readIndex.load(std::memory_order_relaxed);
    auto ready = static_cast<int>(writeIndex.load(std::memory_order_acquire) - read);
    auto count = std::min(ready, destination.getNumSamples());

    if (count <= 0)
        return 0;

    auto start = static_cast<int>(read % capacity);
    auto channels = std::min(storage.getNumChannels(), destination.getNumChannels());

    for (auto channel = 0; channel < channels; ++channel)
        copyOut(storage.getChannelPointer(channel),
                capacity,
                start,
                destination.getChannelPointer(channel),
                count);

    // Release pairs with the producer's acquire: the frames are not seen as free
    // until they have been copied out.
    readIndex.store(read + count, std::memory_order_release);
    return count;
}

int SampleFifo::discard(int numFrames) noexcept
{
    auto read = readIndex.load(std::memory_order_relaxed);
    auto ready = static_cast<int>(writeIndex.load(std::memory_order_acquire) - read);
    auto count = std::clamp(numFrames, 0, ready);

    readIndex.store(read + count, std::memory_order_release);
    return count;
}

int SampleFifo::getNumReady() const noexcept
{
    // Read index first: loading the write index second can only make the
    // difference larger than it was, never negative.
    auto read = readIndex.load(std::memory_order_acquire);
    auto write = writeIndex.load(std::memory_order_acquire);
    return std::clamp(static_cast<int>(write - read), 0, capacity);
}

double SampleFifo::getFillLevel() const noexcept
{
    return capacity > 0 ? static_cast<double>(getNumReady()) / capacity : 0.0;
}

std::int64_t SampleFifo::getDroppedFrames() const noexcept
{
    return dropped.load(std::memory_order_relaxed);
}

} // namespace MakeASound::AudioSync
