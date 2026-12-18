// Tests for AudioSync::SampleFifo, the lock-free handover of sample runs between
// one producer and one consumer. The single-threaded cases pin order, wrap-around,
// the all-or-nothing write, channel mapping and the fill it reports; the
// concurrent one runs a real producer against a real consumer with ragged block
// sizes and proves every frame crosses intact, once and in order.

#include <AudioSync/SampleFifo.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Threads/Thread.h>

#include <atomic>

namespace SampleFifoTests
{
using namespace nano;
using MakeASound::Buffer;
using MakeASound::AudioSync::SampleFifo;

// Tests live in an anonymous namespace: NanoTest registers a case by
// constructing a namespace-scope variable, so two files naming one the same way
// would otherwise collide at link time.
namespace
{
// Channel c of frame n carries n + c * 0.25, exactly representable for the
// counts these tests reach, so any lost, repeated, torn or misrouted frame shows.
float valueFor(int frame, int channel)
{
    return static_cast<float>(frame) + static_cast<float>(channel) * 0.25f;
}

Buffer makeRamp(int numChannels, int first, int count)
{
    auto buffer = Buffer {numChannels, count};

    for (auto channel = 0; channel < numChannels; ++channel)
        for (auto i = 0; i < count; ++i)
            buffer[channel][i] = valueFor(first + i, channel);

    return buffer;
}

bool holdsRamp(const Buffer& buffer, int first, int count)
{
    for (auto channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (auto i = 0; i < count; ++i)
            if (buffer[channel][i] != valueFor(first + i, channel))
                return false;

    return true;
}

auto tOrder = test("SampleFifo/readsBackWhatWasWrittenInOrder") = []
{
    auto fifo = SampleFifo {};
    fifo.prepare(2, 64);

    check(fifo.write(makeRamp(2, 0, 10)));
    check(fifo.write(makeRamp(2, 10, 5)));

    auto out = Buffer {2, 15};
    check(fifo.read(out) == 15);
    check(holdsRamp(out, 0, 15));
    check(fifo.getNumReady() == 0);
};

auto tWrap = test("SampleFifo/wrapsAroundTheEndOfItsStorage") = []
{
    auto fifo = SampleFifo {};
    fifo.prepare(2, 16);

    auto next = 0;
    auto expected = 0;
    auto ok = true;

    // 7 in, 7 out, many times over a capacity of 16: every run of offsets
    // against the end of the storage comes up.
    for (auto round = 0; round < 50; ++round)
    {
        ok = ok && fifo.write(makeRamp(2, next, 7));
        next += 7;

        auto out = Buffer {2, 7};
        ok = ok && fifo.read(out) == 7 && holdsRamp(out, expected, 7);
        expected += 7;
    }

    check(ok);
};

auto tFull = test("SampleFifo/refusesAWholeWriteThatDoesNotFitAndCountsIt") = []
{
    auto fifo = SampleFifo {};
    fifo.prepare(1, 10);

    check(fifo.write(makeRamp(1, 0, 8)));
    check(fifo.getFreeSpace() == 2);
    check(!fifo.write(makeRamp(1, 8, 3)));
    check(fifo.getDroppedFrames() == 3);
    check(fifo.getNumReady() == 8); // nothing of the refused block went in

    check(fifo.write(makeRamp(1, 8, 2)));
    check(fifo.getNumReady() == 10);
    check(fifo.getFillLevel() == 1.0);

    auto out = Buffer {1, 10};
    check(fifo.read(out) == 10);
    check(holdsRamp(out, 0, 10));
};

auto tShortRead = test("SampleFifo/readTakesWhatIsThereAndLeavesTheRest") = []
{
    auto fifo = SampleFifo {};
    fifo.prepare(1, 32);
    check(fifo.write(makeRamp(1, 0, 4)));

    auto out = Buffer {1, 8};
    out.fill(-1.0f);

    check(fifo.read(out) == 4);
    check(holdsRamp(out, 0, 4));
    check(out[0][4] == -1.0f && out[0][7] == -1.0f);

    auto empty = Buffer {1, 8};
    check(fifo.read(empty) == 0);
};

auto tFill = test("SampleFifo/reportsItsFillAsFramesAndAsAFraction") = []
{
    auto fifo = SampleFifo {};
    fifo.prepare(2, 100);

    check(fifo.getCapacity() == 100);
    check(fifo.getFillLevel() == 0.0);

    check(fifo.write(makeRamp(2, 0, 25)));
    check(fifo.getNumReady() == 25);
    check(fifo.getFillLevel() == 0.25);
    check(fifo.getFreeSpace() == 75);

    check(fifo.write(makeRamp(2, 25, 50)));
    check(fifo.getFillLevel() == 0.75);

    check(fifo.discard(30) == 30);
    check(fifo.getNumReady() == 45);
    check(fifo.discard(100) == 45);
    check(fifo.getNumReady() == 0);
};

auto tMono = test("SampleFifo/monoInputFeedsEveryChannel") = []
{
    auto fifo = SampleFifo {};
    fifo.prepare(2, 16);
    check(fifo.write(makeRamp(1, 0, 4)));

    auto out = Buffer {2, 4};
    check(fifo.read(out) == 4);

    for (auto i = 0; i < 4; ++i)
        check(out[0][i] == valueFor(i, 0) && out[1][i] == valueFor(i, 0));
};

auto tNarrow = test("SampleFifo/missingChannelsAreSilentAndExtraOnesDropped") = []
{
    auto fifo = SampleFifo {};
    fifo.prepare(3, 16);
    check(fifo.write(makeRamp(2, 0, 4)));
    check(fifo.write(makeRamp(4, 4, 4)));

    auto out = Buffer {3, 8};
    out.fill(-1.0f);
    check(fifo.read(out) == 8);

    for (auto i = 0; i < 4; ++i)
        check(out[0][i] == valueFor(i, 0) && out[1][i] == valueFor(i, 1)
              && out[2][i] == 0.0f);

    for (auto i = 4; i < 8; ++i)
        check(out[2][i] == valueFor(i, 2));
};

auto tReset = test("SampleFifo/resetEmptiesItAndClearsTheDropCount") = []
{
    auto fifo = SampleFifo {};
    fifo.prepare(1, 4);
    check(fifo.write(makeRamp(1, 0, 4)));
    check(!fifo.write(makeRamp(1, 4, 1)));

    fifo.reset();
    check(fifo.getNumReady() == 0);
    check(fifo.getDroppedFrames() == 0);
    check(fifo.getFreeSpace() == 4);
};

// One producer thread, one consumer, a small FIFO and block sizes that never
// line up with it or with each other, so the full and empty edges and every
// wrap offset are hit constantly. The consumer records a violation rather than
// calling check() off the main thread; the assertions run after the join.
auto tConcurrent =
    test("SampleFifo/concurrentProducerConsumerDeliversEveryFrameInOrder") = []
{
    constexpr auto total = 2'000'000;
    constexpr auto channels = 2;

    auto fifo = SampleFifo {};
    fifo.prepare(channels, 1000);

    std::atomic<bool> ok {true};
    std::atomic<int> received {0};

    auto consumer = eacp::Threads::Thread(
        [&]
        {
            auto out = Buffer {channels, 257};
            auto expected = 0;
            auto sizes = 0;

            while (expected < total)
            {
                auto request = 1 + (sizes++ * 37) % 257;
                auto block = out.getSubBuffer(0, request);
                auto got = fifo.read(block);

                if (!holdsRamp(block, expected, got))
                    ok.store(false, std::memory_order_relaxed);

                expected += got;
            }

            received.store(expected, std::memory_order_relaxed);
        });

    auto block = Buffer {channels, 300};
    auto next = 0;
    auto sizes = 0;

    while (next < total)
    {
        auto count = std::min(total - next, 1 + (sizes++ * 53) % 300);

        for (auto channel = 0; channel < channels; ++channel)
            for (auto i = 0; i < count; ++i)
                block[channel][i] = valueFor(next + i, channel);

        auto part = block.getSubBuffer(0, count);

        // A refused write is retried until the consumer makes room: the
        // backpressure that keeps the two rate-matched.
        while (!fifo.write(part))
            ;

        next += count;
    }

    consumer.join();

    check(ok.load(std::memory_order_relaxed));
    check(received.load(std::memory_order_relaxed) == total);
    check(fifo.getNumReady() == 0);
};

} // namespace
} // namespace SampleFifoTests
