#include "Z80Processor.h"

#include "../Debug/RegisterTable.h"

#include <algorithm>
#include <array>

namespace Emulate
{
namespace
{
using Field = RegisterField<CPU::Z80Registers>;
using Registers = CPU::Z80Registers;

constexpr auto debugRegisters = std::array<Field, 17> {{
    {"AF",
     16,
     [](const Registers& r) -> std::uint32_t { return r.af(); },
     [](Registers& r, std::uint32_t v) { r.setAF(static_cast<std::uint16_t>(v)); }},
    {"BC",
     16,
     [](const Registers& r) -> std::uint32_t { return r.bc(); },
     [](Registers& r, std::uint32_t v) { r.setBC(static_cast<std::uint16_t>(v)); }},
    {"DE",
     16,
     [](const Registers& r) -> std::uint32_t { return r.de(); },
     [](Registers& r, std::uint32_t v) { r.setDE(static_cast<std::uint16_t>(v)); }},
    {"HL",
     16,
     [](const Registers& r) -> std::uint32_t { return r.hl(); },
     [](Registers& r, std::uint32_t v) { r.setHL(static_cast<std::uint16_t>(v)); }},
    {"IX",
     16,
     [](const Registers& r) -> std::uint32_t { return r.ix; },
     [](Registers& r, std::uint32_t v) { r.ix = static_cast<std::uint16_t>(v); }},
    {"IY",
     16,
     [](const Registers& r) -> std::uint32_t { return r.iy; },
     [](Registers& r, std::uint32_t v) { r.iy = static_cast<std::uint16_t>(v); }},
    {"SP",
     16,
     [](const Registers& r) -> std::uint32_t { return r.sp; },
     [](Registers& r, std::uint32_t v) { r.sp = static_cast<std::uint16_t>(v); }},
    {"PC",
     16,
     [](const Registers& r) -> std::uint32_t { return r.pc; },
     [](Registers& r, std::uint32_t v) { r.pc = static_cast<std::uint16_t>(v); }},
    {"AF'",
     16,
     [](const Registers& r) -> std::uint32_t { return r.afAlternate; },
     [](Registers& r, std::uint32_t v)
     { r.afAlternate = static_cast<std::uint16_t>(v); }},
    {"BC'",
     16,
     [](const Registers& r) -> std::uint32_t { return r.bcAlternate; },
     [](Registers& r, std::uint32_t v)
     { r.bcAlternate = static_cast<std::uint16_t>(v); }},
    {"DE'",
     16,
     [](const Registers& r) -> std::uint32_t { return r.deAlternate; },
     [](Registers& r, std::uint32_t v)
     { r.deAlternate = static_cast<std::uint16_t>(v); }},
    {"HL'",
     16,
     [](const Registers& r) -> std::uint32_t { return r.hlAlternate; },
     [](Registers& r, std::uint32_t v)
     { r.hlAlternate = static_cast<std::uint16_t>(v); }},
    {"I",
     8,
     [](const Registers& r) -> std::uint32_t { return r.i; },
     [](Registers& r, std::uint32_t v) { r.i = static_cast<std::uint8_t>(v); }},
    {"R",
     8,
     [](const Registers& r) -> std::uint32_t { return r.r; },
     [](Registers& r, std::uint32_t v) { r.r = static_cast<std::uint8_t>(v); }},
    {"IM",
     2,
     [](const Registers& r) -> std::uint32_t { return r.interruptMode; },
     [](Registers& r, std::uint32_t v)
     { r.interruptMode = static_cast<std::uint8_t>(v > 2 ? 2 : v); }},
    {"IFF1",
     1,
     [](const Registers& r) -> std::uint32_t { return r.iff1 ? 1 : 0; },
     [](Registers& r, std::uint32_t v) { r.iff1 = v != 0; }},
    {"IFF2",
     1,
     [](const Registers& r) -> std::uint32_t { return r.iff2 ? 1 : 0; },
     [](Registers& r, std::uint32_t v) { r.iff2 = v != 0; }},
}};

struct RegisterState
{
    void reflect(Miro::Reflector& ref)
    {
        ref["a"](registers.a);
        ref["f"](registers.f);
        ref["b"](registers.b);
        ref["c"](registers.c);
        ref["d"](registers.d);
        ref["e"](registers.e);
        ref["h"](registers.h);
        ref["l"](registers.l);
        ref["afAlternate"](registers.afAlternate);
        ref["bcAlternate"](registers.bcAlternate);
        ref["deAlternate"](registers.deAlternate);
        ref["hlAlternate"](registers.hlAlternate);
        ref["ix"](registers.ix);
        ref["iy"](registers.iy);
        ref["sp"](registers.sp);
        ref["pc"](registers.pc);
        ref["i"](registers.i);
        ref["r"](registers.r);
        ref["memptr"](registers.memptr);
        ref["q"](registers.q);
        ref["iff1"](registers.iff1);
        ref["iff2"](registers.iff2);
        ref["interruptMode"](registers.interruptMode);
        ref["interruptEnableDelay"](registers.interruptEnableDelay);
        ref["interruptClearsParity"](registers.interruptClearsParity);
        ref["halted"](registers.halted);
        ref["interruptRequested"](registers.interruptRequested);
        ref["interruptVector"](registers.interruptVector);
        ref["nmiPending"](registers.nmiPending);
    }

    CPU::Z80Registers& registers;
};
} // namespace

Z80Processor::Z80Processor(std::string_view name,
                           Clock clock,
                           AddressSpace& programToUse,
                           AddressSpace& ioToUse)
    : Processor(name, clock)
    , bus {programToUse, ioToUse}
{
}

std::int64_t Z80Processor::execute(std::int64_t cycles)
{
    stopRequested = false;
    cyclesIntoSlice = 0;

    while (cyclesIntoSlice < cycles && !stopRequested)
    {
        if (core.isIdle())
        {
            // Halted: the rest of the slice is internal no-ops, which still
            // count R up. The slice is far below int range. idle() rounds up
            // to whole no-ops, so idling in parts ends where one idle would.
            auto remaining = std::min<std::int64_t>(
                limitIdle(core.registers.pc, cycles - cyclesIntoSlice), 1 << 30);
            cyclesIntoSlice += core.idle(static_cast<int>(remaining));
            break;
        }

        if (shouldStopAt(core.registers.pc)) [[unlikely]]
            break;

        cyclesIntoSlice += core.step();
    }

    auto used = cyclesIntoSlice;
    cyclesIntoSlice = 0;
    return used;
}

void Z80Processor::setInputLine(int line, bool asserted)
{
    if (line == interruptLine)
    {
        if (asserted)
            core.requestInterrupt(interruptVector);
        else
            core.clearInterruptRequest();

        return;
    }

    if (line == nmiLine)
    {
        if (asserted && !nmiAsserted)
            core.requestNonMaskableInterrupt();

        nmiAsserted = asserted;
    }
}

void Z80Processor::reset()
{
    core.reset();
}

void Z80Processor::reflect(Miro::Reflector& ref)
{
    Processor::reflect(ref);

    auto registers = RegisterState {core.registers};
    ref["registers"](registers);
    ref["interruptVector"](interruptVector);
    ref["nmiAsserted"](nmiAsserted);
}

eacp::Vector<RegisterValue> Z80Processor::getDebugRegisters() const
{
    return readRegisters(debugRegisters, core.registers);
}

bool Z80Processor::setDebugRegister(int index, std::uint32_t value)
{
    return writeRegister(debugRegisters, core.registers, index, value);
}

std::string Z80Processor::getFlagsText() const
{
    return flagLetters(core.registers.f, "SZYHXPNC");
}

} // namespace Emulate
