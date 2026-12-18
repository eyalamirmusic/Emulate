#include "M6502Processor.h"

#include "../Debug/RegisterTable.h"

#include <array>

namespace Emulate
{
namespace
{
using Field = RegisterField<CPU::M6502Registers>;
using Registers = CPU::M6502Registers;

constexpr auto debugRegisters = std::array<Field, 6> {{
    {"A",
     8,
     [](const Registers& r) -> std::uint32_t { return r.a; },
     [](Registers& r, std::uint32_t v) { r.a = static_cast<std::uint8_t>(v); }},
    {"X",
     8,
     [](const Registers& r) -> std::uint32_t { return r.x; },
     [](Registers& r, std::uint32_t v) { r.x = static_cast<std::uint8_t>(v); }},
    {"Y",
     8,
     [](const Registers& r) -> std::uint32_t { return r.y; },
     [](Registers& r, std::uint32_t v) { r.y = static_cast<std::uint8_t>(v); }},
    {"S",
     8,
     [](const Registers& r) -> std::uint32_t { return r.s; },
     [](Registers& r, std::uint32_t v) { r.s = static_cast<std::uint8_t>(v); }},
    {"P",
     8,
     [](const Registers& r) -> std::uint32_t { return r.p; },
     [](Registers& r, std::uint32_t v) { r.p = static_cast<std::uint8_t>(v); }},
    {"PC",
     16,
     [](const Registers& r) -> std::uint32_t { return r.pc; },
     [](Registers& r, std::uint32_t v) { r.pc = static_cast<std::uint16_t>(v); }},
}};

struct RegisterState
{
    void reflect(Miro::Reflector& ref)
    {
        ref["a"](registers.a);
        ref["x"](registers.x);
        ref["y"](registers.y);
        ref["s"](registers.s);
        ref["p"](registers.p);
        ref["pc"](registers.pc);
        ref["irqLine"](registers.irqLine);
        ref["nmiLine"](registers.nmiLine);
        ref["overflowLine"](registers.overflowLine);
        ref["nmiPending"](registers.nmiPending);
        ref["interruptPending"](registers.interruptPending);
        ref["resetPending"](registers.resetPending);
        ref["jammed"](registers.jammed);
    }

    CPU::M6502Registers& registers;
};
} // namespace

M6502Processor::M6502Processor(std::string_view name,
                               Clock clock,
                               AddressSpace& programToUse)
    : Processor(name, clock)
    , bus {programToUse, cyclesIntoSlice}
{
}

bool M6502Processor::isIdle() const noexcept
{
    auto& registers = core.registers;
    return notReady || (registers.jammed && !registers.resetPending);
}

std::int64_t M6502Processor::execute(std::int64_t cycles)
{
    stopRequested = false;
    cyclesIntoSlice = 0;

    while (cyclesIntoSlice < cycles && !stopRequested)
    {
        if (isIdle())
        {
            cyclesIntoSlice +=
                limitIdle(core.registers.pc, cycles - cyclesIntoSlice);
            break;
        }

        if (shouldStopAt(core.registers.pc)) [[unlikely]]
            break;

        // The bus counts each access into cyclesIntoSlice as it happens.
        core.step();
    }

    auto used = cyclesIntoSlice;
    cyclesIntoSlice = 0;
    return used;
}

void M6502Processor::setInputLine(int line, bool asserted)
{
    switch (line)
    {
        case irqLine:
            core.setIrqLine(asserted);
            break;
        case nmiLine:
            core.setNmiLine(asserted);
            break;
        case overflowLine:
            core.setOverflowLine(asserted);
            break;
        case readyLine:
            notReady = asserted;
            break;
        default:
            break;
    }
}

void M6502Processor::reset()
{
    core.reset();
}

void M6502Processor::reflect(Miro::Reflector& ref)
{
    Processor::reflect(ref);

    auto registers = RegisterState {core.registers};
    ref["registers"](registers);
    ref["notReady"](notReady);
}

eacp::Vector<RegisterValue> M6502Processor::getDebugRegisters() const
{
    return readRegisters(debugRegisters, core.registers);
}

bool M6502Processor::setDebugRegister(int index, std::uint32_t value)
{
    return writeRegister(debugRegisters, core.registers, index, value);
}

std::string M6502Processor::getFlagsText() const
{
    return flagLetters(core.registers.p, "NV-BDIZC");
}

} // namespace Emulate
