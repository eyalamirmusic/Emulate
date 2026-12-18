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
    for (auto* other: timers)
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
    fireDueEvents();

    while (now < target)
    {
        runSlice(getNextSliceEnd(target));
        fireDueEvents();

        if (breakRequested) [[unlikely]]
        {
            breakRequested = false;
            breakTaken = true;
            return;
        }
    }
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

void Scheduler::runSlice(Time end)
{
    sliceEnd = end;

    for (auto* processor: processors)
        if (!processor->isSuspended())
            runProcessor(*processor);

    for (auto* processor: processors)
        if (processor->isSuspended())
            processor->skipTo(sliceEnd);

    now = std::max(now, sliceEnd);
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

    if (stopRequested)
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

    auto table = TimerTable {timers};
    ref["now"](now);
    ref["nextSequence"](nextSequence);
    ref["timers"](table);
}

} // namespace Emulate
