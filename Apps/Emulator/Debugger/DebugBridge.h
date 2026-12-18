#pragma once

#include "DebugSnapshot.h"
#include "../TripleBuffer.h"

#include <Emulate/Debug/Debugger.h>
#include <Emulate/Machine/Machine.h>

#include <eacp/Core/Utils/Containers.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>

namespace Emulate
{
// The debugger's two sides, between the UI thread and the emulation thread.
//
// The UI thread never touches the machine. It asks for things (pause, step,
// a breakpoint, a byte or register changed) and each request is queued as a
// command, which the emulation thread runs between frames, or each display
// refresh while paused. After each frame and each command it takes a
// DebugSnapshot of the machine and publishes it through a TripleBuffer, which
// the UI reads; snapshots are taken only while the debugger is visible.
//
// Pausing stops frames: the emulation thread keeps waking at the display's
// rate, runs commands and publishes snapshots, and runs no frame. A
// breakpoint, a finished step or a run-to pauses it the same way, part way
// into a frame; continuing finishes that frame.
class DebugBridge
{
public:
    explicit DebugBridge(Machine& machineToUse);

    // UI thread.
    void setVisible(bool shouldBeVisible) noexcept;
    bool isVisible() const noexcept { return visible.load(); }

    // Whether the machine is paused now, so the UI can show itself when a
    // breakpoint was hit while it was hidden.
    bool isPaused() const noexcept { return pausedFlag.load(); }

    // The newest snapshot since the last call, or null; it stays valid until
    // the next call.
    const DebugSnapshot* takeSnapshot() noexcept;

    void pause();
    void resume();
    void step(int cpu);
    void runTo(int cpu, std::uint32_t address);
    void toggleBreakpoint(int cpu, std::uint32_t address);
    void clearBreakpoints();
    void poke(int space, std::uint32_t address, std::uint8_t value);
    void setRegister(int cpu, int index, std::uint32_t value);
    void setGfxColour(int gfxSet, int colour);

    // What the windows are looking at, for the spaces too big to copy whole.
    // Cheap to call every refresh: it is passed on only when it changes.
    void setViewedAddresses(const DebugViewedAddresses& viewedToUse);

    // Emulation thread.

    // Runs what the UI asked for since the last call.
    void runCommands();

    bool isPausedHere() const noexcept { return paused; }

    // Whether a step was asked for while paused; taking it clears it. The
    // thread then runs the frame on, which stops after the step.
    bool takeStepRequest() noexcept;

    // Whether a step is still under way: one from a halted CPU can outlast
    // the frame it started in.
    bool isStepping() const noexcept { return debugger.isStepping(); }

    // Runs the frame on through the debugger: true when it finished, false
    // when it stopped first (which pauses).
    bool runFrame();

    // Whether save states and rewind may run: not while part way into a frame.
    bool isAtFrameBoundary() const noexcept { return !debugger.isMidFrame(); }

    // Takes and publishes a snapshot if the UI is showing.
    void publishSnapshot();

private:
    using Command = std::function<void()>;

    void post(Command command);
    void setPaused(bool shouldPause) noexcept;
    Processor* processorAt(int cpu) const;
    eacp::Vector<AddressSpace*> collectSpaces() const;
    void takeSnapshot(DebugSnapshot& snapshot);
    void takeSpace(const AddressSpace& space, int index, DebugSnapshot& snapshot);
    void takeVideo(DebugSnapshot& snapshot);

    Machine& machine;
    Debugger debugger {machine};

    std::mutex commandLock;
    eacp::Vector<Command> commands;
    eacp::Vector<Command> running;

    // Emulation thread only.
    bool paused = false;
    bool stepRequested = false;
    eacp::Vector<int> gfxColours;
    DebugViewedAddresses viewed;

    // UI thread only: the last one passed on.
    DebugViewedAddresses postedViewed;

    std::atomic<bool> visible {false};
    std::atomic<bool> pausedFlag {false};
    TripleBuffer<DebugSnapshot> snapshots;
};
} // namespace Emulate
