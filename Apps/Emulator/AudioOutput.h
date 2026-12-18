#pragma once

#include <Emulate/Machine/MachineInfo.h>
#include <Emulate/Sound/AudioBlock.h>

#include <AudioSync/AudioSync.h>
#include <MakeASound/MakeASound.h>

#include <atomic>
#include <cstdint>

namespace Emulate
{
// A machine's sound on the default output device. The emulation thread push()es
// each frame's AudioBlock; the device callback pulls what it needs. Between them
// sits AudioSync's SyncedStream: a lock-free FIFO, and a resampler whose ratio
// a rate controller nudges (by up to ±1%) to hold the FIFO half full, which
// absorbs both the machine-to-device rate conversion and the drift between
// the display clock that paces the emulation and the device's clock. Paced by
// audio instead, the emulation runs frames whenever getFramesWanted() says the
// FIFO is short, and the ratio is held still.
//
// No device, or one that fails to open, leaves the app silent, never stopped.
class AudioOutput
{
public:
    // What the stream reports, for the status line: underruns (the FIFO ran
    // dry), dropped frames (it overflowed), and a ratio adjustment pinned at
    // its limit (the display's rate is too far from the machine's for
    // resampling to absorb, which automatic pacing avoids by pacing by audio).
    struct Status
    {
        bool operator==(const Status&) const noexcept = default;

        bool isRunning = false;
        std::int64_t underruns = 0;
        std::int64_t droppedFrames = 0;
        double ratioAdjust = 1.0;
        bool isAtRateLimit = false;
        double fillLevel = 0.0;
    };

    explicit AudioOutput(const MachineInfo& info);
    ~AudioOutput();

    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    // Emulation thread. Queues one frame's samples.
    void push(const AudioBlock& block) noexcept;

    Status getStatus() const noexcept;

    // For pacing by audio, from any thread. How many sample frames (at the
    // machine's rate) the stream needs to reach its target fill: zero or less
    // when it has enough, and always zero while no device plays.
    int getFramesWanted() const noexcept;

    // Paced by audio, the emulation thread holds the fill itself, so the
    // stream's ratio stays at its nominal value instead of being steered.
    void setPacedByAudio(bool isPacedByAudio) noexcept;

private:
    bool open(const MachineInfo& info);
    void prepare(const MachineInfo& info, int outputRate, int numChannels);
    void render(MakeASound::AudioCallbackInfo& info) noexcept;

    MakeASound::AudioSync::SyncedStream stream;
    MakeASound::Buffer pushScratch;
    std::atomic<bool> isOpen {false};
    std::atomic<bool> hasMismatch {false};
    MakeASound::DeviceManager devices;
};
} // namespace Emulate
