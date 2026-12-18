#pragma once

namespace MakeASound::AudioSync
{

// Keeps a FIFO between two clocks at a target fill by nudging the consumer's
// resampling ratio: a PI controller on the fill error, behind a one-pole
// smoother that takes out the sawtooth of block-sized pushes and pulls.
//
// The output is a ratio adjustment for Resampler::setRatioAdjust(): above 1
// consumes input faster (the FIFO is fuller than the target), below 1 slower,
// never further from 1 than maxDeviation. The integral term learns the clocks'
// steady drift, so the fill settles on the target itself rather than off it,
// and stops integrating while the output is clamped (no windup).
//
// The gains are not set directly. The loop is a second-order system whose
// plant gain is the consumption rate over the capacity, so prepare() derives
// them from a response time and a damping ratio, and the same settings behave
// alike for any buffer size or sample rate.
//
// Plain arithmetic: one instance belongs to one thread (the consumer's).
class RateController
{
public:
    struct Settings
    {
        // The fill to hold, as a fraction of the capacity.
        double targetFill = 0.5;

        // The furthest the adjustment strays from 1, as a fraction.
        double maxDeviation = 0.01;

        // 1 / the loop's natural frequency, in seconds: roughly how long a
        // disturbance takes to be corrected. Shorter reacts faster and lets more
        // of the measurement's jitter through as pitch wobble.
        double responseSeconds = 1.0;

        // 1 is critically damped: no overshoot.
        double damping = 1.0;

        // Time constant of the smoother in front of the controller.
        double smoothingSeconds = 0.1;
    };

    // inputFramesPerSecond is the rate the consumer takes input frames at with
    // no adjustment; capacityFrames is the FIFO's size.
    void prepare(const Settings& settingsToUse,
                 double inputFramesPerSecond,
                 int capacityFrames) noexcept;

    // Forgets the measured fill and the learned drift.
    void reset() noexcept;

    // Feeds a fill reading (0..1) taken `elapsedSeconds` after the last one and
    // returns the adjustment to use from now on.
    double update(double fillLevel, double elapsedSeconds) noexcept;

    double getRatioAdjust() const noexcept { return adjust; }
    double getSmoothedFill() const noexcept { return smoothedFill; }
    double getProportionalGain() const noexcept { return proportionalGain; }
    double getIntegralGain() const noexcept { return integralGain; }
    const Settings& getSettings() const noexcept { return settings; }

private:
    Settings settings;

    double proportionalGain = 0.0;
    double integralGain = 0.0;

    double smoothedFill = 0.5;
    double integral = 0.0;
    double adjust = 1.0;
    bool hasReading = false;
};

} // namespace MakeASound::AudioSync
