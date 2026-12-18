#include "Scheduler.h"

#include "../CPU/Processor.h"

#include <algorithm>
#include <cassert>
#include <utility>

namespace Emulate
{
namespace
{
// The timers as an object keyed by timer name, so a save state does not
// depend on the order devices registered them in.
struct TimerTable
{
    void reflect(Miro::Reflector& ref)
    {
        for (auto* timer: timers)
            ref[timer->getName()](*timer);
    }

    eacp::Vector<Timer*>& timers;
};
} // namespace

Timer::Timer(Scheduler& schedulerToUse,
             std::string_view nameToUse,
             std::function<void()> callbackToUse)
    : scheduler(schedulerToUse)
    , name(nameToUse)
    , callback(std::move(callbackToUse))
{
    if (!callback)
        callback = [] {};

    scheduler.addTimer(*this);
}

Timer::~Timer()
{
    scheduler.removeTimer(*this);
}

void Timer::start(Time delay)
{
    period = {};
    arm(scheduler.getCurrentTime() + delay);
}

void Timer::startAt(Time when)
{
    period = {};
    arm(when);
}

void Timer::startPeriodic(Time firstDelay, Time periodToUse)
{
    assert(periodToUse > Time {});
    period = periodToUse;
    arm(scheduler.getCurrentTime() + firstDelay);
}

void Timer::stop() noexcept
{
    armed = false;
}

void Timer::arm(Time when)
{
    armed = true;
    fireTime = when;
    sequence = scheduler.takeSequence();
    scheduler.onTimerArmed(*this);
}

void Timer::reflect(Miro::Reflector& ref)
{
    MIRO_FIELDS(ref, armed, fireTime, period, sequence)
}

void Scheduler::addProcessor(Processor& processor)
{
    assert(!processors.contains(&processor));
    processors.add(&processor);
}

void Scheduler::addTimer(Timer& timer)
{
    for ([[maybe_unused]] auto* other: timers)
        assert(other->getName() != timer.getName());

    timers.add(&timer);
}

void Scheduler::removeTimer(Timer& timer) noexcept
{
    timers.removeAllMatches(&timer);
}

Time Scheduler::getCurrentTime() const noexcept
{
    if (running != nullptr)
        return running->getCurrentTime();

    if (pausedProcessor != nullptr)
        return pausedProcessor->getLocalTime();

    return now;
}

void Scheduler::runFor(Time duration)
{
    runUntil(now + duration);
}

void Scheduler::runUntil(Time target)
{
    assert(running == nullptr);

    breakTaken = false;

    // A slice a break paused is finished first, as if it had never stopped.
    if (pausedProcessor != nullptr) [[unlikely]]
    {
        pausedProcessor = nullptr;

        if (!finishSlice())
            return;
    }
    else
    {
        fireDueEvents();
    }

    while (now < target)
    {
        sliceEnd = getNextSliceEnd(target);
        nextProcessor = 0;

        if (!finishSlice()) [[unlikely]]
            return;
    }
}

bool Scheduler::finishSlice()
{
    for (; nextProcessor < processors.size(); ++nextProcessor)
    {
        auto* processor = processors[nextProcessor];

        if (processor->isSuspended())
            continue;

        runProcessor(*processor);

        if (breakRequested) [[unlikely]]
        {
            breakRequested = false;
            breakTaken = true;
            pausedProcessor = processor;
            return false;
        }
    }

    for (auto* processor: processors)
        if (processor->isSuspended())
            processor->skipTo(sliceEnd);

    now = std::max(now, sliceEnd);
    fireDueEvents();
    return true;
}

void Scheduler::requestBreak() noexcept
{
    if (running == nullptr)
        return;

    breakRequested = true;
    endSlice();
}

void Scheduler::endSlice() noexcept
{
    if (running == nullptr)
        return;

    stopRequested = true;
    running->stopEarly();
}

void Scheduler::endSliceAt(Time time) noexcept
{
    if (running == nullptr)
        return;

    auto end = std::max(time, now);

    if (end >= sliceEnd)
        return;

    sliceEnd = end;
    endSlice();
}

void Scheduler::synchronize(std::function<void()> callback)
{
    pendingSynchronizations.add(std::move(callback));
    endSlice();
}

void Scheduler::onTimerArmed(Timer& timer) noexcept
{
    if (running != nullptr && timer.getFireTime() < sliceEnd)
        endSliceAt(timer.getFireTime());

    // Armed while a break has paused a slice (from the debugger, say): the
    // rest of the slice ends no later than the timer, as a slice that is
    // running would.
    if (pausedProcessor != nullptr && timer.getFireTime() < sliceEnd)
        sliceEnd = std::max(timer.getFireTime(), pausedProcessor->getLocalTime());
}

Timer* Scheduler::findNextTimer() const noexcept
{
    Timer* next = nullptr;

    for (auto* timer: timers)
    {
        if (!timer->isArmed())
            continue;

        if (next == nullptr
            || std::pair(timer->fireTime, timer->sequence)
                   < std::pair(next->fireTime, next->sequence))
            next = timer;
    }

    return next;
}

Time Scheduler::getNextSliceEnd(Time target) const noexcept
{
    assert(quantum > Time {});

    auto end = std::min(target, saturatingAdd(now, quantum));

    if (auto* next = findNextTimer())
        end = std::min(end, next->getFireTime());

    return std::max(end, now);
}

void Scheduler::runProcessor(Processor& processor)
{
    auto budget = processor.cyclesAt(sliceEnd) - processor.getTotalCycles();

    if (budget <= 0)
        return;

    running = &processor;
    stopRequested = false;

    auto used = processor.execute(budget);

    // Only a debugger break stops a processor before its first instruction.
    assert(used > 0 || breakRequested);

    running = nullptr;
    processor.addCycles(used);

    // A break pauses the slice rather than ending it (see requestBreak()). A
    // processor stops at the first boundary after an endSlice(), before its
    // monitor is asked again, so a break never comes after one.
    if (stopRequested && !breakRequested)
        sliceEnd = std::min(sliceEnd, std::max(now, processor.getLocalTime()));

    stopRequested = false;
}

bool Scheduler::runPendingSynchronizations()
{
    if (pendingSynchronizations.empty())
        return false;

    auto callbacks = std::move(pendingSynchronizations);
    pendingSynchronizations.clear();

    for (auto& callback: callbacks)
        callback();

    return true;
}

void Scheduler::fireDueEvents()
{
    while (true)
    {
        if (runPendingSynchronizations())
            continue;

        auto* next = findNextTimer();

        if (next == nullptr || next->getFireTime() > now)
            return;

        if (next->period > Time {})
        {
            next->fireTime += next->period;
            next->sequence = takeSequence();
        }
        else
        {
            next->armed = false;
        }

        next->callback();
    }
}

void Scheduler::reflect(Miro::Reflector& ref)
{
    assert(pendingSynchronizations.empty());
    assert(pausedProcessor == nullptr);

    auto table = TimerTable {timers};
    ref["now"](now);
    ref["nextSequence"](nextSequence);
    ref["timers"](table);
}

} // namespace Emulate
