#include "Debugger.h"

#include "../Machine/Machine.h"

#include <algorithm>

namespace Emulate
{
Debugger::Debugger(Machine& machineToUse)
    : machine(machineToUse)
    , haltedStepLimit(machine.getInfo().frameRate.timeOf(1))
{
    for (auto* processor: machine.getProcessors())
        watches.add({processor});
}

Debugger::~Debugger()
{
    for (auto& watch: watches)
        if (watch.processor->getMonitor() == this)
            watch.processor->setMonitor(nullptr);
}

Debugger::Watch* Debugger::findWatch(const Processor& processor)
{
    return watches.findIf([&](const Watch& watch)
                          { return watch.processor == &processor; });
}

const Debugger::Watch* Debugger::findWatch(const Processor& processor) const
{
    return watches.findIf([&](const Watch& watch)
                          { return watch.processor == &processor; });
}

void Debugger::addBreakpoint(Processor& processor, std::uint32_t address)
{
    if (auto* watch = findWatch(processor))
        watch->breakpoints.addIfNotThere(address);

    updateMonitors();
}

void Debugger::removeBreakpoint(Processor& processor, std::uint32_t address)
{
    if (auto* watch = findWatch(processor))
        watch->breakpoints.removeAllMatches(address);

    updateMonitors();
}

void Debugger::toggleBreakpoint(Processor& processor, std::uint32_t address)
{
    if (hasBreakpoint(processor, address))
        removeBreakpoint(processor, address);
    else
        addBreakpoint(processor, address);
}

bool Debugger::hasBreakpoint(const Processor& processor, std::uint32_t address) const
{
    auto* watch = findWatch(processor);
    return watch != nullptr && watch->breakpoints.contains(address);
}

eacp::Vector<std::uint32_t> Debugger::getBreakpoints(const Processor& processor) const
{
    if (auto* watch = findWatch(processor))
        return watch->breakpoints;

    return {};
}

void Debugger::clearBreakpoints()
{
    for (auto& watch: watches)
        watch.breakpoints.clear();

    updateMonitors();
}

void Debugger::step(Processor& processor)
{
    armed = Armed::step;
    armedProcessor = &processor;
    stepStarted = false;
    idleStepStarted = false;
    updateMonitors();
}

void Debugger::runTo(Processor& processor, std::uint32_t address)
{
    armed = Armed::runTo;
    armedProcessor = &processor;
    runToAddress = address;
    updateMonitors();
}

void Debugger::cancelStep()
{
    armed = Armed::nothing;
    armedProcessor = nullptr;
    updateMonitors();
}

bool Debugger::runFrame()
{
    stopped = false;
    stoppedProcessor = nullptr;

    auto finished = machine.advanceFrame();
    midFrame = !finished;

    updateMonitors();
    return finished;
}

bool Debugger::shouldStop(Processor& processor, std::uint32_t pc)
{
    auto* watch = findWatch(processor);

    if (watch == nullptr)
        return false;

    if (armed == Armed::step && armedProcessor == &processor)
    {
        if (stepStarted)
        {
            stopAt(*watch, pc);
            return true;
        }

        // The stepped instruction runs, even over a breakpoint.
        stepStarted = true;
        watch->hasResumeAddress = false;
        return false;
    }

    if (watch->hasResumeAddress)
    {
        watch->hasResumeAddress = false;

        if (watch->resumeAddress == pc)
            return false;
    }

    if (armed == Armed::runTo && armedProcessor == &processor && pc == runToAddress)
    {
        stopAt(*watch, pc);
        return true;
    }

    if (watch->breakpoints.contains(pc))
    {
        stopAt(*watch, pc);
        return true;
    }

    return false;
}

std::int64_t
    Debugger::limitIdle(Processor& processor, std::uint32_t pc, std::int64_t cycles)
{
    if (armed != Armed::step || armedProcessor != &processor)
        return cycles;

    auto* watch = findWatch(processor);

    if (watch == nullptr)
        return cycles;

    // The stepped instruction halted the processor: that is the step done.
    if (stepStarted)
    {
        stopAt(*watch, pc);
        return 0;
    }

    // Halted from the start: wait for a wake, up to the limit. Waking calls
    // shouldStop(), which runs the step as usual.
    auto cyclesNow = processor.getTotalCycles() + processor.getCyclesIntoSlice();

    if (!idleStepStarted)
    {
        idleStepStarted = true;
        idleStepDeadline = saturatingAdd(processor.getCurrentTime(), haltedStepLimit);
    }

    auto allowed = processor.cyclesAt(idleStepDeadline) - cyclesNow;

    if (allowed >= cycles)
        return cycles;

    stopAt(*watch, pc);
    return std::max<std::int64_t>(allowed, 0);
}

void Debugger::stopAt(Watch& watch, std::uint32_t pc)
{
    stopped = true;
    stoppedProcessor = watch.processor;
    stoppedAddress = pc;

    watch.hasResumeAddress = true;
    watch.resumeAddress = pc;

    armed = Armed::nothing;
    armedProcessor = nullptr;

    machine.getScheduler().requestBreak();
}

void Debugger::updateMonitors()
{
    for (auto& watch: watches)
    {
        auto isArmedHere = armed != Armed::nothing && armedProcessor == watch.processor;
        auto needed =
            !watch.breakpoints.empty() || watch.hasResumeAddress || isArmedHere;

        watch.processor->setMonitor(needed ? this : nullptr);
    }
}

} // namespace Emulate
