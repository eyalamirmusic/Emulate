#pragma once

#include <array>
#include <atomic>

namespace Emulate
{
// The latest value from one producer thread, for one consumer thread, without
// either ever waiting: three slots, one being written, one being read and one
// in the middle holding the newest finished value. publish() swaps the written
// slot into the middle, takeLatest() swaps the middle out, so a slow consumer
// skips values rather than holding the producer up, and a fast one sees each
// value once. The slots are reused, so a T that keeps its storage (a Picture
// of the same size) is filled with no allocation after the first few values.
template <typename T>
class TripleBuffer
{
public:
    // Producer. The slot to fill next; it is not seen by the consumer until
    // publish().
    T& getWriteSlot() noexcept { return slots[writeIndex]; }

    // Producer. Hands the filled slot over, replacing any value not yet taken.
    void publish() noexcept
    {
        auto previous =
            middle.exchange(writeIndex | freshBit, std::memory_order_acq_rel);
        writeIndex = previous & indexMask;
    }

    // Consumer. The newest value published since the last call, or null when
    // there is none; it stays valid until the next call.
    const T* takeLatest() noexcept
    {
        if ((middle.load(std::memory_order_relaxed) & freshBit) == 0)
            return nullptr;

        auto previous = middle.exchange(readIndex, std::memory_order_acq_rel);
        readIndex = previous & indexMask;
        return &slots[readIndex];
    }

private:
    static constexpr int indexMask = 3;
    static constexpr int freshBit = 4;

    std::array<T, 3> slots;
    std::atomic<int> middle {1};
    int writeIndex = 0;
    int readIndex = 2;
};
} // namespace Emulate
