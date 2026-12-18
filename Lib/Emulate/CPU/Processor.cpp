#include "Processor.h"

#include <algorithm>

namespace Emulate
{
Processor::Processor(std::string_view name, Clock clockToUse)
    : Device(name)
    , clock(clockToUse)
{
}

void Processor::setInputLine(int, bool) {}

bool Processor::setDebugRegister(int, std::uint32_t)
{
    return false;
}

void Processor::setClock(Clock newClock) noexcept
{
    clockOrigin = getLocalTime();
    clockOriginCycles = totalCycles;
    clock = newClock;
}

Time Processor::getLocalTime() const noexcept
{
    return clockOrigin + clock.timeOf(totalCycles - clockOriginCycles);
}

Time Processor::getCurrentTime() const noexcept
{
    return clockOrigin
           + clock.timeOf(totalCycles - clockOriginCycles + getCyclesIntoSlice());
}

std::int64_t Processor::cyclesAt(Time time) const noexcept
{
    if (time <= clockOrigin)
        return clockOriginCycles;

    return clockOriginCycles + clock.cyclesAt(time - clockOrigin);
}

void Processor::skipTo(Time time) noexcept
{
    totalCycles = std::max(totalCycles, cyclesAt(time));
}

void Processor::reflect(Miro::Reflector& ref)
{
    MIRO_FIELDS(ref, clock, totalCycles, clockOriginCycles, clockOrigin, suspended)
}

} // namespace Emulate
