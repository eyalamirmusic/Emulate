#pragma once

#include <eacp/Core/Utils/Containers.h>
#include <eacp/Core/Utils/Time.h>

#include <optional>
#include <string_view>

namespace Emulate
{
// What sets the pace of emulated frames. By the display: one frame per refresh
// (or per few refreshes, on a display at a whole multiple of the machine's
// rate), with the audio resampled by up to ±1% to follow. By audio: frames run
// whenever the audio stream wants more samples, so the machine runs at its own
// rate on the audio clock, and each refresh shows the newest finished frame.
// Automatic picks one from the two rates (choosePacing).
enum class PacingMode
{
    automatic,
    display,
    audio
};

std::string_view getName(PacingMode mode) noexcept;

// The mode a short name (auto, display, audio) stands for, case ignored.
std::optional<PacingMode> parsePacingMode(std::string_view name);

// The furthest the machine's frame rate may be from the display's (over a
// whole number of refreshes per frame), as a fraction, for display pacing:
// half the deviation AudioSync's rate controller may apply, which leaves the
// other half for the clocks' drift and the measurement's error.
double getMaxDisplayMismatch() noexcept;

// The most refreshes one frame may span under display pacing: a 60 Hz machine
// on a 240 Hz display still paces by the display.
constexpr int maxRefreshesPerFrame = 4;

// The pacing in effect: audio, or display at one frame every
// `refreshesPerFrame` refreshes.
struct Pacing
{
    bool operator==(const Pacing&) const noexcept = default;

    bool isByAudio = false;
    int refreshesPerFrame = 1;
};

// Automatic: by the display when the machine's rate is within `maxMismatch` of
// the display's divided by some 1..maxRefreshesPerFrame (the closest wins), by
// audio otherwise. Forced display uses the nearest whole number of refreshes
// per frame. Audio pacing needs audio running (`hasAudio`); without it, or
// while the display's rate is not known yet, automatic stays on the display.
Pacing choosePacing(PacingMode mode,
                    double machineHz,
                    std::optional<double> displayHz,
                    bool hasAudio,
                    double maxMismatch = getMaxDisplayMismatch()) noexcept;

// Measures the display's refresh rate from when its refreshes arrive (seconds
// on a steady clock). The times are taken when the main thread gets to each
// refresh, so each one jitters: the rate is a whole number of refresh periods
// over the time they took, across the last numIntervals refreshes, which leaves
// only the jitter of the two ends. The period is the intervals' median, so a
// refresh that came late, or was missed, counts as the periods it spanned, and
// a stall (more than a few periods) is left out.
class RefreshRateMeter
{
public:
    static constexpr int numIntervals = 360;
    static constexpr int minIntervals = 60;

    void addRefresh(double timeSeconds) noexcept;
    void reset() noexcept;

    // Refreshes per second; nullopt until minIntervals have been seen.
    std::optional<double> getRate() const noexcept;

private:
    eacp::Array<double, numIntervals> intervals {};
    int numStored = 0;
    int next = 0;
    double lastTime = 0.0;
    bool hasTime = false;
};

// Audio pacing, on the emulation thread. `wantedSamples` is how many sample
// frames (at the machine's rate) the audio stream needs to reach its target
// fill: zero or less when it has enough.

// The frames to run now: enough to cover the wanted samples, at most maxFrames.
int getFramesToRun(int wantedSamples,
                   double samplesPerFrame,
                   int maxFrames) noexcept;

// How long to wait before looking again: about as long as the stream's surplus
// takes to play, between 1 ms and maxAudioWait.
constexpr auto maxAudioWait = eacp::Time::MS {20};
eacp::Time::MS getAudioWait(int wantedSamples, double sampleRate) noexcept;
} // namespace Emulate
