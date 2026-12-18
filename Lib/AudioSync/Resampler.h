#pragma once

#include <MakeASound/Audio/Buffer.h>

namespace MakeASound::AudioSync
{

// A band-limited sample-rate converter whose ratio can be nudged while it runs,
// for a stream whose two ends run on different clocks.
//
// Windowed-sinc (Kaiser) interpolation from a polyphase table, linearly
// interpolated between neighbouring phases, so any fractional position is exact
// to the table's resolution and the ratio is a plain double. The cutoff sits
// just under the lower of the two Nyquist frequencies, with the transition band
// ending there, so nothing folds back when downsampling and no image survives
// when upsampling. Downsampling widens the kernel by the same factor, so the
// quality holds at any ratio, for a proportional cost.
//
// The ratio is the nominal inputRate / outputRate times an adjustment within
// 1 +- maxRatioDeviation. A new adjustment is reached by a linear ramp across
// the next process() call; the position is a running sum of the per-sample
// steps, so the phase never jumps, whatever the change.
//
// Pull model: ask getInputFramesNeeded(n) for how many input frames the next n
// output frames take, then hand exactly those to process(). Output sample k of
// the stream is input position k * ratio (with a constant ratio), with no delay,
// since the kernel's look-ahead comes from the input asked for: the first call
// asks for getHalfLength() frames more than the ratio alone would, and that many
// stay buffered inside from then on.
//
// prepare() allocates; everything else is allocation-free and noexcept.
class Resampler
{
public:
    struct Spec
    {
        double inputRate = 48000.0;
        double outputRate = 48000.0;
        int numChannels = 2;

        // The longest output a single process() call writes.
        int maxOutputFrames = 4096;

        // How far setRatioAdjust() may move the ratio from nominal, as a
        // fraction. The cutoff leaves room for the whole range.
        double maxRatioDeviation = 0.02;

        // Kernel half-length in zero crossings at the input rate (more when
        // downsampling). 24 puts the passband edge near 0.79 of the lower
        // Nyquist with about 80 dB of stopband.
        int zeroCrossings = 24;
    };

    void prepare(const Spec& specToUse);

    // Back to the state prepare() left: silence before the first input frame,
    // position 0, the ratio adjustment at 1.
    void reset() noexcept;

    // Clamped to 1 +- maxRatioDeviation. Reached across the next process().
    void setRatioAdjust(double adjust) noexcept;
    double getRatioAdjust() const noexcept { return targetAdjust; }

    // Input frames per output frame now, adjustment included.
    double getCurrentRatio() const noexcept { return currentStep; }
    double getNominalRatio() const noexcept { return nominalStep; }

    // How many input frames the next process() writing numOutputFrames frames
    // consumes, including the pending ramp.
    int getInputFramesNeeded(int numOutputFrames) const noexcept;

    // Consumes `input`, which should hold getInputFramesNeeded(n) frames (any
    // shortfall is taken as silence), and writes n = output's length frames, at
    // most maxOutputFrames; any output past that is cleared. Channels beyond
    // the spec's are cleared; missing input channels read as silence.
    void process(const Buffer& input, Buffer& output) noexcept;

    const Spec& getSpec() const noexcept { return spec; }

    // Taps per side of the kernel as built.
    int getHalfLength() const noexcept { return halfLength; }

private:
    struct Walk
    {
        double startStep = 1.0;
        double stepDelta = 0.0;
        int numFrames = 0;

        double stepAt(int frame) const noexcept
        {
            return startStep + stepDelta * (frame + 1) / numFrames;
        }
    };

    Walk makeWalk(int numOutputFrames) const noexcept;
    double lastPosition(const Walk& walk) const noexcept;
    void append(const Buffer& input, int count) noexcept;
    void compact() noexcept;
    float interpolate(const float* history, double position) const noexcept;

    void buildTable(double cutoff);

    static constexpr int numPhases = 256;

    Spec spec;
    int halfLength = 0;
    int taps = 0;

    // Phase p's taps at p * taps, numPhases + 1 of them so phase p + 1 always
    // exists for the interpolation.
    Vector<float> table;

    // Input not yet fully used, per channel, from position 0. The stream
    // position of output frame k is `position` + the steps before it.
    Buffer history;
    int buffered = 0;
    double position = 0.0;

    double nominalStep = 1.0;
    double currentStep = 1.0;
    double targetAdjust = 1.0;
};

} // namespace MakeASound::AudioSync
