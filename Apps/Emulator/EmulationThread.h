#pragma once

#include "TripleBuffer.h"
#include "Debugger/DebugBridge.h"

#include <Emulate/Machine/Machine.h>
#include <Emulate/Machine/Rewind.h>

#include <eacp/Core/Threads/TaskSemaphore.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Utils/FilePath.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace Emulate
{
// Runs a machine on a thread of its own, one frame per request. The render
// side calls requestFrame() once per display refresh (the default pacing: one
// emulated frame per refresh) and takes the newest finished picture with
// takePicture(); requests that arrive while a frame is still running fold into
// one, so a machine slower than the display drops refreshes rather than
// falling ever further behind. Each frame's audio goes to onAudio, on the
// emulation thread, as soon as the frame is done.
//
// Paced by audio (setPacedByAudio), frames run instead whenever
// getAudioWanted says the audio stream is short of its target fill, so the
// machine keeps its own rate on the audio clock and the render side shows
// whichever picture is newest (repeating or skipping some). Requests then only
// drive what still follows the display: rewinding and the debugger's pause.
//
// Everything that touches the machine happens on the emulation thread, between
// frames: the controls, saving and loading the state file, and rewind (a
// snapshot every few frames; while rewinding is held, each request steps back
// one snapshot and shows its frame, silently). The render side only sets flags,
// so the core stays single-threaded and lock-free as it was written.
class EmulationThread
{
public:
    // `driverName` and `stateFile` are what save and load use.
    EmulationThread(Machine& machineToUse,
                    std::string driverName,
                    eacp::FilePath stateFile);
    ~EmulationThread();

    EmulationThread(const EmulationThread&) = delete;
    EmulationThread& operator=(const EmulationThread&) = delete;

    // Set before start(). Called on the emulation thread with each frame's
    // audio; the block is valid only during the call.
    std::function<void(const AudioBlock&)> onAudio = [](const AudioBlock&) {};

    // Set before start(). Called on the emulation thread when paced by audio:
    // the sample frames the audio stream wants (AudioOutput::getFramesWanted).
    std::function<int()> getAudioWanted = [] { return 0; };

    void start();
    void stop();

    // Render side.
    void requestFrame();
    const Picture* takePicture() noexcept;

    // Render side. The controls held now; the next frame runs with them.
    void setInputs(const Inputs& inputs) noexcept;

    // Render side. Done before the next frame.
    void requestSave() noexcept;
    void requestLoad() noexcept;
    void setRewinding(bool shouldRewind) noexcept;

    // Render side. Switches between display pacing (requests) and audio pacing.
    void setPacedByAudio(bool shouldPaceByAudio) noexcept;

    // The debugger's handoff (see DebugBridge): its commands run on this
    // thread before each frame, and while it is paused no frames run. Save,
    // load and rewind wait while the machine is stopped part way into a frame.
    DebugBridge& getDebugBridge() noexcept { return debug; }

private:
    void run();
    bool isRunningOnAudio() const noexcept;
    int getFramesDue(bool wasRequested) const noexcept;
    void runFrames(int numFrames);
    void runOneFrame();
    void runStep();
    void runStateRequests();
    void stepBackOneFrame();
    void publishPicture();

    Machine& machine;
    std::string driverName;
    eacp::FilePath stateFile;
    Rewind rewind {machine};
    bool showingRewoundFrame = false;
    DebugBridge debug {machine};

    eacp::Threads::TaskSemaphore frameRequested;
    TripleBuffer<Picture> pictures;

    // One bit per Button, so the handoff is a single lock-free store.
    std::atomic<std::uint64_t> heldButtons {0};
    std::atomic<bool> saveRequested {false};
    std::atomic<bool> loadRequested {false};
    std::atomic<bool> rewinding {false};
    std::atomic<bool> pacedByAudio {false};
    std::atomic<bool> running {false};
    eacp::Threads::Thread thread {{.name = "Emulation"}};
};
} // namespace Emulate
