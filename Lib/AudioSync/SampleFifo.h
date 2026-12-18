#pragma once

#include <MakeASound/Audio/Buffer.h>

#include <atomic>
#include <cstdint>

namespace MakeASound::AudioSync
{

// The lock-free handover of a continuous stream of planar float samples between
// one producer thread and one consumer thread, which also tells either side how
// full it is: the number a rate controller steers on.
//
// SPSCQueue moves one item at a time; this moves runs of frames, so a block of
// any length crosses in two copies at most. Every frame is kept: a write that
// does not fit is refused WHOLE (half a block in the stream is a click) and its
// frames are counted as dropped. A read takes what is there, up to what was asked.
//
// The indices are 64-bit frame counts that only grow, so full and empty never
// need a held-back slot and the capacity is exactly what prepare() was given.
class SampleFifo
{
public:
    // Allocates. Call before either thread runs; empties the FIFO.
    void prepare(int numChannelsToUse, int capacityFrames);

    // Empties the FIFO and the drop count. Neither end may be running.
    void reset() noexcept;

    // Producer. Writes every frame of `source` or none, and returns which. A mono
    // source feeds every channel; a wider one has its extra channels dropped, and
    // a narrower one (but not mono) leaves the missing channels silent.
    bool write(const Buffer& source) noexcept;

    // Producer. Frames a write can add right now, at least: the consumer may free
    // more meanwhile, never fewer.
    int getFreeSpace() const noexcept;

    // Consumer. Reads up to destination's length and returns how many frames it
    // read; samples past that are left as they were. Channels past the FIFO's are
    // left alone too.
    int read(Buffer& destination) noexcept;

    // Consumer. Throws away up to numFrames frames, returning how many.
    int discard(int numFrames) noexcept;

    // Either thread. Frames ready to read, and that as a fraction of the capacity.
    // Exact for the consumer; the producer may see fewer than there are.
    int getNumReady() const noexcept;
    double getFillLevel() const noexcept;

    int getCapacity() const noexcept { return capacity; }
    int getNumChannels() const noexcept { return storage.getNumChannels(); }

    // Frames refused by write() since prepare() or reset().
    std::int64_t getDroppedFrames() const noexcept;

private:
    Buffer storage;
    int capacity = 0;

    std::atomic<std::int64_t> writeIndex {0};
    std::atomic<std::int64_t> readIndex {0};
    std::atomic<std::int64_t> dropped {0};
};

} // namespace MakeASound::AudioSync
