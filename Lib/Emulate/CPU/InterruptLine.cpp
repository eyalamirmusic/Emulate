#include "InterruptLine.h"

#include "Processor.h"
#include "../Core/Scheduler.h"

namespace Emulate
{
InterruptLine::InterruptLine(Scheduler& schedulerToUse,
                             Processor& targetToUse,
                             int lineToUse)
    : scheduler(schedulerToUse)
    , target(targetToUse)
    , line(lineToUse)
{
}

void InterruptLine::set(bool shouldAssert)
{
    auto* running = scheduler.getRunningProcessor();

    if (running == nullptr || running == &target)
    {
        apply(shouldAssert);
        return;
    }

    scheduler.synchronize([this, shouldAssert] { apply(shouldAssert); });
}

void InterruptLine::apply(bool shouldAssert)
{
    asserted = shouldAssert;
    target.setInputLine(line, shouldAssert);
}

} // namespace Emulate
