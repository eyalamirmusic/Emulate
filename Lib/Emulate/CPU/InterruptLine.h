#pragma once

#include <Miro/Reflect.h>

namespace Emulate
{
class Processor;
class Scheduler;

// A wire from a device to one of a processor's input lines. Raising or
// clearing it from inside another processor's slice is deferred through
// Scheduler::synchronize(), so the target sees the change at the machine time
// it happened rather than at the start of its own, earlier, slice. From a
// timer, from setup code, or from the target processor itself it applies at
// once.
class InterruptLine
{
public:
    InterruptLine(Scheduler& schedulerToUse, Processor& targetToUse, int lineToUse);

    void raise() { set(true); }
    void clear() { set(false); }
    void set(bool shouldAssert);

    bool isRaised() const noexcept { return asserted; }

    MIRO_REFLECT(asserted)

private:
    void apply(bool shouldAssert);

    Scheduler& scheduler;
    Processor& target;
    int line = 0;
    bool asserted = false;
};

} // namespace Emulate
