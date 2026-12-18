#include "Debugger.h"

#include "../Machine/Machine.h"

namespace Emulate
{
Debugger::Debugger(Machine& machineToUse)
    : machine(machineToUse)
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
