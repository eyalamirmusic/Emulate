#pragma once

#include "Time.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace Emulate
{
class Processor;
class Scheduler;

// A callback at a machine time, one-shot or periodic. A timer is an object a
// device owns for its whole life, registered with the scheduler by a name
// unique in the machine. The callback is bound once, here, so a save state
// only needs the timer's schedule (armed, when, period) and not the function.
//
// Timers due at the same time fire in the order they were armed.
class Timer
{
public:
    Timer(Scheduler& schedulerToUse,
          std::string_view nameToUse,
          std::function<void()> callbackToUse);
    ~Timer();

    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;

    // Fires once, `delay` after the scheduler's current time.
    void start(Time delay);

    // Fires once at an absolute machine time.
    void startAt(Time when);

    // Fires `firstDelay` from now, then every `period`. Prefer re-arming with
    // startAt() from a Clock when the period is not a whole picosecond and
    // must not drift against other clocks (a frame or scanline rate).
    void startPeriodic(Time firstDelay, Time period);

    void stop() noexcept;

    bool isArmed() const noexcept { return armed; }
    Time getFireTime() const noexcept { return fireTime; }
    Time getPeriod() const noexcept { return period; }
    const std::string& getName() const noexcept { return name; }

    void reflect(Miro::Reflector& ref);

private:
    friend class Scheduler;

    void arm(Time when);

    Scheduler& scheduler;
    std::string name;
    std::function<void()> callback;

    bool armed = false;
    Time fireTime;
    Time period;
    std::uint64_t sequence = 0;
};

// Runs a machine's processors in time slices against one shared time base and
// fires timers between slices. Single-threaded and deterministic: the same
// devices, inputs and calls give the same results, bit for bit.
//
// A slice runs every processor, in registration order, up to the slice end:
// the earliest of the run target, the next timer and now + quantum. Anything
// that must be seen by the other processors at the right time ends the slice
// early: endSlice() from a memory handler (a cross-CPU write, a latch), a
// timer armed to fire inside the running slice, or synchronize(). The
// processors after the running one then only run up to its time, and the
// processors before it, which ran further, simply sit out until time catches
// up with them.
class Scheduler
{
public:
    Scheduler() = default;

    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;

    // Processors run in the order they are added.
    void addProcessor(Processor& processor);

    // The current machine time: inside a processor's execute() that
    // processor's own time, otherwise the end of the last slice (or the time
    // of the timer being fired). While a break has paused a slice, the time
    // the processor it paused in stopped at.
    Time getCurrentTime() const noexcept;

    // The end of the last completed slice. Every processor has run at least
    // this far.
    Time getSliceTime() const noexcept { return now; }

    Processor* getRunningProcessor() const noexcept { return running; }

    void runUntil(Time target);
    void runFor(Time duration);

    // Ends the running slice at the running processor's current time. Does
    // nothing between slices.
    void endSlice() noexcept;

    // Ends the running slice no later than `time`.
    void endSliceAt(Time time) noexcept;

    // Runs `callback` once every processor has caught up to the current
    // time: ends the running slice and queues the callback for its end.
    // Between slices it runs before the next slice. Pending callbacks are
    // transient: a save state is taken between frames, when none are left.
    void synchronize(std::function<void()> callback);

    // The longest slice, for processors that talk to each other often
    // without telling the scheduler. Time::never() (the default) means slices
    // are bounded only by targets and timers.
    void setQuantum(Time newQuantum) noexcept { quantum = newQuantum; }
    Time getQuantum() const noexcept { return quantum; }

    // For a debugger: called from inside a processor's execute() (by its
    // ExecutionMonitor, at a breakpoint or the end of a step), it pauses the
    // running slice at that processor's time and makes runUntil() return
    // there, short of its target. The processor may have used no cycles at
    // all. The slice is paused, not cut: the next runUntil() first finishes it
    // exactly as it would have run, that processor carrying on to the slice's
    // end, then the processors after it, then the timers and synchronizations
    // due. So a break moves no slice boundary, interrupt or timer, and the run
    // gives the same results as one without breaks. Save states wait for the
    // slice to finish.
    void requestBreak() noexcept;

    // Whether the last runUntil() returned at a break.
    bool stoppedAtBreak() const noexcept { return breakTaken; }

    // Whether a break has paused a slice part way (see requestBreak()).
    bool isPaused() const noexcept { return pausedProcessor != nullptr; }

    const eacp::Vector<Processor*>& getProcessors() const noexcept
    {
        return processors;
    }

    // Saves the time and every timer's schedule, keyed by timer name.
    // Processors save their own cycle counts as devices.
    void reflect(Miro::Reflector& ref);

private:
    friend class Timer;

    void addTimer(Timer& timer);
    void removeTimer(Timer& timer) noexcept;
    void onTimerArmed(Timer& timer) noexcept;
    std::uint64_t takeSequence() noexcept { return nextSequence++; }

    Timer* findNextTimer() const noexcept;
    Time getNextSliceEnd(Time target) const noexcept;
    bool finishSlice();
    void runProcessor(Processor& processor);
    void fireDueEvents();
    bool runPendingSynchronizations();

    eacp::Vector<Processor*> processors;
    eacp::Vector<Timer*> timers;
    eacp::Vector<std::function<void()>> pendingSynchronizations;

    Time now;
    Time sliceEnd;
    Time quantum = Time::never();
    Processor* running = nullptr;
    bool stopRequested = false;
    bool breakRequested = false;
    bool breakTaken = false;

    // The slice in progress: the index of the next processor to run in it,
    // and the one a break paused it in.
    int nextProcessor = 0;
    Processor* pausedProcessor = nullptr;

    std::uint64_t nextSequence = 0;
};

} // namespace Emulate
