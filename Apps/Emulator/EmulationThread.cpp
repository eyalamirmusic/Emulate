#include "EmulationThread.h"
#include "Pacing.h"

#include <Emulate/Machine/StateFile.h>

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

namespace Emulate
{
namespace
{
// How long the thread waits for a request before checking whether to stop.
constexpr auto requestTimeout = eacp::Time::MS {100};

// The most frames one wake-up runs paced by audio: after a stall the stream
// has drained, and refilling it a few frames at a time keeps the debugger and
// the stop flag responsive.
constexpr int maxFramesPerWake = 4;

constexpr int numButtons = static_cast<int>(Button::count);
static_assert(numButtons <= 64);

std::uint64_t toBits(const Inputs& inputs) noexcept
{
    auto bits = std::uint64_t {0};

    for (auto i = 0; i < numButtons; ++i)
        if (inputs.isDown(static_cast<Button>(i)))
            bits |= std::uint64_t {1} << i;

    return bits;
}

void applyBits(std::uint64_t bits, Inputs& inputs) noexcept
{
    for (auto i = 0; i < numButtons; ++i)
        inputs.set(static_cast<Button>(i), (bits >> i & 1) != 0);
}
} // namespace

EmulationThread::EmulationThread(Machine& machineToUse,
                                 std::string driverNameToUse,
                                 eacp::FilePath stateFileToUse)
    : machine(machineToUse)
    , driverName(std::move(driverNameToUse))
    , stateFile(std::move(stateFileToUse))
{
}

EmulationThread::~EmulationThread()
{
    stop();
}

void EmulationThread::start()
{
    if (running.exchange(true))
        return;

    thread.start([this] { run(); });
}

void EmulationThread::stop()
{
    if (!running.exchange(false))
        return;

    frameRequested.signal();
    thread.join();
}

void EmulationThread::requestFrame()
{
    frameRequested.signal();
}

const Picture* EmulationThread::takePicture() noexcept
{
    return pictures.takeLatest();
}

void EmulationThread::setInputs(const Inputs& inputs) noexcept
{
    heldButtons.store(toBits(inputs), std::memory_order_relaxed);
}

void EmulationThread::requestSave() noexcept
{
    saveRequested = true;
}

void EmulationThread::requestLoad() noexcept
{
    loadRequested = true;
}

void EmulationThread::setRewinding(bool shouldRewind) noexcept
{
    rewinding = shouldRewind;
}

void EmulationThread::setPacedByAudio(bool shouldPaceByAudio) noexcept
{
    pacedByAudio = shouldPaceByAudio;
}

// Paced by audio, the thread wakes when the stream's surplus should have
// played, or at a request, and runs what the stream is short of. Rewinding and
// a debugger pause stay on the display's requests whatever the pacing.
void EmulationThread::run()
{
    auto sampleRate = static_cast<double>(machine.getInfo().sampleRate);

    while (running.load())
    {
        auto timeout = isRunningOnAudio()
                           ? getAudioWait(getAudioWanted(), sampleRate)
                           : requestTimeout;
        auto wasRequested = frameRequested.waitFor(timeout);

        if (!running.load())
            continue;

        auto numFrames = getFramesDue(wasRequested);

        if (numFrames == 0 && !wasRequested)
            continue;

        debug.runCommands();

        // Paused by the debugger: no frames, only a step when one is asked.
        if (debug.isPausedHere())
        {
            if (debug.takeStepRequest())
                runStep();

            debug.publishSnapshot();
            continue;
        }

        auto isAtFrameBoundary = debug.isAtFrameBoundary();

        if (isAtFrameBoundary)
            runStateRequests();

        if (rewinding.load() && isAtFrameBoundary)
        {
            if (wasRequested)
                stepBackOneFrame();
        }
        else
            runFrames(numFrames);

        debug.publishSnapshot();
    }
}

bool EmulationThread::isRunningOnAudio() const noexcept
{
    return pacedByAudio.load() && !rewinding.load() && !debug.isPausedHere();
}

int EmulationThread::getFramesDue(bool wasRequested) const noexcept
{
    if (!isRunningOnAudio())
        return wasRequested ? 1 : 0;

    auto& info = machine.getInfo();
    auto frameHz = info.frameRate.toHz();
    auto samplesPerFrame = frameHz > 0.0 ? info.sampleRate / frameHz : 0.0;

    return getFramesToRun(getAudioWanted(), samplesPerFrame, maxFramesPerWake);
}

// Stops early if a frame stops the debugger.
void EmulationThread::runFrames(int numFrames)
{
    for (auto i = 0; i < numFrames && !debug.isPausedHere(); ++i)
        runOneFrame();
}

// A step from a halted CPU waits up to a frame's time for it to wake, so it
// can run past the end of the frame it started in: frames run on until it
// stops. The cap only matters for a CPU held suspended, which never steps.
void EmulationThread::runStep()
{
    constexpr auto maxFrames = 3;

    for (auto i = 0; i < maxFrames; ++i)
    {
        runOneFrame();

        if (!debug.isStepping())
            return;
    }
}

void EmulationThread::runStateRequests()
{
    if (saveRequested.exchange(false))
    {
        auto error = saveStateFile(machine, driverName, stateFile);
        eacp::Console::printError(
            error.empty() ? eacp::Strings::format("saved {}", stateFile.str())
                          : error);
    }

    if (loadRequested.exchange(false))
    {
        auto error = loadStateFile(machine, driverName, stateFile);

        if (error.empty())
        {
            rewind.clear();
            showingRewoundFrame = false;
        }

        eacp::Console::printError(
            error.empty() ? eacp::Strings::format("loaded {}", stateFile.str())
                          : error);
    }
}

void EmulationThread::runOneFrame()
{
    applyBits(heldButtons.load(std::memory_order_relaxed), machine.getInputs());

    // Stopped part way by the debugger: nothing to show or hear until the
    // frame is finished.
    if (!debug.runFrame())
        return;

    auto& frame = machine.getFrame();
    rewind.afterFrame();
    showingRewoundFrame = false;

    publishPicture();
    onAudio(frame.audio);
}

// The frame shown while rewinding is run from a snapshot, which leaves the
// machine one frame past it: the first stepBack() returns to that snapshot,
// the second goes one further back. The frame run to show it is silent and
// takes no snapshot, so the timeline is untouched until rewinding stops.
void EmulationThread::stepBackOneFrame()
{
    if (showingRewoundFrame)
        rewind.stepBack();

    rewind.stepBack();

    applyBits(heldButtons.load(std::memory_order_relaxed), machine.getInputs());
    machine.runFrame();
    showingRewoundFrame = true;

    publishPicture();
}

void EmulationThread::publishPicture()
{
    pictures.getWriteSlot() = machine.getFrame().picture;
    pictures.publish();
}
} // namespace Emulate
