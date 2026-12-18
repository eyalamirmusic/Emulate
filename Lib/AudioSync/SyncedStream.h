#pragma once

#include "Filters.h"
#include "RateController.h"
#include "Resampler.h"
#include "SampleFifo.h"

#include <atomic>
#include <cstdint>

namespace MakeASound::AudioSync
{

// A stream from a producer on one clock to a consumer on another: the producer
// pushes blocks whenever it has them (an emulator, once per emulated frame, at
// its own sample rate), and the consumer pulls exactly what its device asks for
// (the audio callback, at the device's rate).
//
// The pieces in order: a SampleFifo between the threads, a RateController that
// holds the FIFO at its target fill by steering a Resampler's ratio, and an
// optional DCBlocker on the way out.
//
// Starting, and after any underrun, the consumer plays silence until the FIFO
// has reached its target fill again ("priming"), so it starts with the whole
// margin either side rather than with an empty FIFO. A push that does not fit is
// dropped whole and counted. The learned drift survives both.
//
// The fill the controller sees is corrected for where the consumer is in the
// producer's cycle. Read raw at each pull, the fill carries a sawtooth of one
// push, sampled at the pull rate: where the two rates beat slowly (a device block
// close to an emulated frame), that aliases down to a slow swing no smoother can
// take out, and the controller would chase it as pitch wobble. Instead each push
// is timestamped, and the consumer counts the last push as only partly arrived,
// by how far it is into the producer's (averaged) interval between pushes; the
// estimate then moves smoothly, at the time-averaged fill. Timestamps are
// steadyNowUs() unless given, which is how the tests run the two clocks.
//
// prepare() and reset() are for when neither end is running. push() belongs to
// the producer thread, pull() to the consumer thread; the getters are safe from
// any thread.
class SyncedStream
{
public:
    struct Spec
    {
        double inputRate = 48000.0;
        double outputRate = 48000.0;
        int numChannels = 2;

        // The largest block the consumer pulls in one call; bigger pulls are
        // processed in pieces of this size.
        int maxOutputFrames = 1024;

        // The FIFO's size. At the target fill, the latency is
        // bufferSeconds * controller.targetFill.
        double bufferSeconds = 0.1;

        RateController::Settings controller;

        // Resampler::Spec::zeroCrossings.
        int zeroCrossings = 24;

        // The DC blocker on the output, at this cutoff; 0 leaves it out.
        double dcBlockerHz = 0.0;
    };

    void prepare(const Spec& specToUse);
    void reset() noexcept;

    // Producer. Queues every frame of `input` or none (when the FIFO is too full),
    // and returns which. Mono input feeds every channel.
    bool push(const Buffer& input) noexcept;

    // The same, at a given time on a steady clock in microseconds: the one
    // pull() is given, or steadyNowUs()'s.
    bool push(const Buffer& input, std::int64_t timeUs) noexcept;

    // Consumer. Fills the whole of `output`.
    void pull(Buffer& output) noexcept;
    void pull(Buffer& output, std::int64_t timeUs) noexcept;

    // The raw fill, as the FIFO has it now.
    double getFillLevel() const noexcept { return fifo.getFillLevel(); }

    // Consumer. The fill the controller steers on, at the given time.
    double getEstimatedFill(std::int64_t timeUs) const noexcept;
    int getNumReady() const noexcept { return fifo.getNumReady(); }
    int getCapacity() const noexcept { return fifo.getCapacity(); }
    // The fill the controller holds, in frames; priming waits for it.
    int getTargetFrames() const noexcept { return targetFrames; }

    // The adjustment the consumer last used.
    double getRatioAdjust() const noexcept;

    // Whether the controller steers the ratio (the default). Off holds it at
    // the nominal ratio, for a producer that paces itself by the fill (pushing
    // whenever getNumReady() is below getTargetFrames()): that holds the fill
    // already, and a controller on top would only drift the pitch. Safe from
    // any thread, and kept by reset(); turned back on, the controller starts
    // again with no learned drift.
    void setRateControlEnabled(bool shouldControl) noexcept;
    bool isRateControlEnabled() const noexcept;

    bool isPriming() const noexcept;
    std::int64_t getUnderruns() const noexcept;
    std::int64_t getDroppedFrames() const noexcept
    {
        return fifo.getDroppedFrames();
    }

    const Spec& getSpec() const noexcept { return spec; }

private:
    void pullBlock(Buffer& output, std::int64_t timeUs) noexcept;

    Spec spec;
    SampleFifo fifo;
    Resampler resampler;
    RateController controller;
    DCBlocker dcBlocker;

    Buffer scratch;
    int targetFrames = 0;

    std::atomic<double> ratioAdjust {1.0};
    std::atomic<bool> rateControlEnabled {true};
    std::atomic<bool> priming {true};
    std::atomic<std::int64_t> underruns {0};

    // The producer's cycle, published for the consumer's fill estimate. The time
    // is stored last, with release, so a consumer that sees it also sees the rest.
    std::atomic<std::int64_t> lastPushUs {0};
    std::atomic<int> lastPushFrames {0};
    std::atomic<double> pushIntervalUs {0.0};

    // Producer only.
    std::int64_t previousPushUs = 0;
    bool hasPushed = false;
};

} // namespace MakeASound::AudioSync
