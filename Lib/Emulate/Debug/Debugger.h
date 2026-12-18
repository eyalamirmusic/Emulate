#pragma once

#include "../CPU/Processor.h"
#include "../Core/Time.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>

namespace Emulate
{
class Machine;

// Breakpoints, single steps and run-to-cursor over a machine's processors.
//
// It watches a processor (as its ExecutionMonitor) only while there is
// something to watch for: a breakpoint on it, a step or run-to armed on it, or
// the instruction it stopped at still to run. Otherwise the processor runs
// with no monitor at all, exactly as it does without a debugger, so a machine
// with a debugger attached and no breakpoints gives the same frames.
//
// A stop leaves the machine part way into a frame, before the instruction it
// stopped at. runFrame() carries on from there; that instruction runs first,
// whatever breakpoint is on it. A stop pauses the scheduler's slice rather
// than cutting it (Scheduler::requestBreak), so carrying on gives exactly the
// interrupts, timers, frames and audio of a run that never stopped. While
// stopped mid-frame the machine's state
// is not at a frame boundary: save states and rewind wait for the frame's end.
//
// Single-threaded like the rest of the core: use it on the thread that runs
// the machine, between calls to runFrame().
class Debugger final : public ExecutionMonitor
{
public:
    explicit Debugger(Machine& machineToUse);
    ~Debugger() override;

    Debugger(const Debugger&) = delete;
    Debugger& operator=(const Debugger&) = delete;

    Machine& getMachine() noexcept { return machine; }

    // Breakpoints, by the program counter of the instruction to stop before.
    void addBreakpoint(Processor& processor, std::uint32_t address);
    void removeBreakpoint(Processor& processor, std::uint32_t address);
    void toggleBreakpoint(Processor& processor, std::uint32_t address);
    bool hasBreakpoint(const Processor& processor, std::uint32_t address) const;
    eacp::Vector<std::uint32_t> getBreakpoints(const Processor& processor) const;
    void clearBreakpoints();

    // Arms one instruction of `processor`: the next runFrame() runs it and
    // stops before the one after. Other processors run alongside as the
    // scheduler interleaves them.
    //
    // A halted processor (HALT, HLT, SYNC, CWAI, a 6502 with RDY low or
    // jammed) has no next instruction until something wakes it, so a step
    // from there idles until it wakes, runs the first thing it does then
    // (taking the interrupt that woke it, or the instruction after SYNC), and
    // stops before the next instruction: at the handler's first one. If
    // nothing wakes it within the halted-step limit of its own time, the step
    // stops where it is, still halted, so a CPU halted for good cannot run
    // away. A step that halts the processor (stepping HALT itself) stops as
    // soon as it is halted. A step may outlast a frame: runFrame() returns
    // true at the frame's end with the step still armed (see isStepping()),
    // and the next runFrame() carries it on.
    void step(Processor& processor);

    // Whether a step is armed and has not stopped yet.
    bool isStepping() const noexcept { return armed == Armed::step; }

    // How long a step from a halted processor waits for it to wake. A frame of
    // the machine's time by default.
    void setHaltedStepLimit(Time limit) noexcept { haltedStepLimit = limit; }
    Time getHaltedStepLimit() const noexcept { return haltedStepLimit; }

    // Arms a stop before `processor` next runs the instruction at `address`.
    void runTo(Processor& processor, std::uint32_t address);

    // Drops an armed step or run-to (breakpoints stay).
    void cancelStep();

    // Runs to the end of the frame, or to the next stop. True when the frame
    // finished (Machine::getFrame() holds it), false at a stop.
    bool runFrame();

    // Whether the last runFrame() returned at a stop, and where.
    bool isStopped() const noexcept { return stopped; }
    Processor* getStoppedProcessor() const noexcept { return stoppedProcessor; }
    std::uint32_t getStoppedAddress() const noexcept { return stoppedAddress; }

    // Whether the machine is part way into a frame: stopped there by a
    // break, or stepped since.
    bool isMidFrame() const noexcept { return midFrame; }

    bool shouldStop(Processor& processor, std::uint32_t pc) override;
    std::int64_t limitIdle(Processor& processor,
                           std::uint32_t pc,
                           std::int64_t cycles) override;

private:
    struct Watch
    {
        Processor* processor = nullptr;
        eacp::Vector<std::uint32_t> breakpoints {};

        // The instruction a stop was made before, which runs when the machine
        // carries on rather than stopping it again.
        bool hasResumeAddress = false;
        std::uint32_t resumeAddress = 0;
    };

    enum class Armed
    {
        nothing,
        step,
        runTo
    };

    Watch* findWatch(const Processor& processor);
    const Watch* findWatch(const Processor& processor) const;
    void stopAt(Watch& watch, std::uint32_t pc);
    void updateMonitors();

    Machine& machine;
    eacp::Vector<Watch> watches;

    Armed armed = Armed::nothing;
    Processor* armedProcessor = nullptr;
    std::uint32_t runToAddress = 0;
    bool stepStarted = false;

    // A step from a halted processor: when it gives up waiting for a wake.
    bool idleStepStarted = false;
    Time idleStepDeadline;
    Time haltedStepLimit;

    bool stopped = false;
    bool midFrame = false;
    Processor* stoppedProcessor = nullptr;
    std::uint32_t stoppedAddress = 0;
};

} // namespace Emulate
