#include "I8080Processor.h"

#include "../Debug/RegisterTable.h"

#include <array>

namespace Emulate
{
namespace
{
using Field = RegisterField<CPU::I8080Registers>;
using Registers = CPU::I8080Registers;

constexpr auto debugRegisters = std::array<Field, 11> {{
    {"A",
     8,
     [](const Registers& r) -> std::uint32_t { return r.a; },
     [](Registers& r, std::uint32_t v) { r.a = static_cast<std::uint8_t>(v); }},
    {"F",
     8,
     [](const Registers& r) -> std::uint32_t { return r.f; },
     [](Registers& r, std::uint32_t v)
     { r.setPSW(static_cast<std::uint16_t>((r.a << 8) | v)); }},
    {"B",
     8,
     [](const Registers& r) -> std::uint32_t { return r.b; },
     [](Registers& r, std::uint32_t v) { r.b = static_cast<std::uint8_t>(v); }},
    {"C",
     8,
     [](const Registers& r) -> std::uint32_t { return r.c; },
     [](Registers& r, std::uint32_t v) { r.c = static_cast<std::uint8_t>(v); }},
    {"D",
     8,
     [](const Registers& r) -> std::uint32_t { return r.d; },
     [](Registers& r, std::uint32_t v) { r.d = static_cast<std::uint8_t>(v); }},
    {"E",
     8,
     [](const Registers& r) -> std::uint32_t { return r.e; },
     [](Registers& r, std::uint32_t v) { r.e = static_cast<std::uint8_t>(v); }},
    {"H",
     8,
     [](const Registers& r) -> std::uint32_t { return r.h; },
     [](Registers& r, std::uint32_t v) { r.h = static_cast<std::uint8_t>(v); }},
    {"L",
     8,
     [](const Registers& r) -> std::uint32_t { return r.l; },
     [](Registers& r, std::uint32_t v) { r.l = static_cast<std::uint8_t>(v); }},
    {"SP",
     16,
     [](const Registers& r) -> std::uint32_t { return r.sp; },
     [](Registers& r, std::uint32_t v) { r.sp = static_cast<std::uint16_t>(v); }},
    {"PC",
     16,
     [](const Registers& r) -> std::uint32_t { return r.pc; },
     [](Registers& r, std::uint32_t v) { r.pc = static_cast<std::uint16_t>(v); }},
    {"IE",
     1,
     [](const Registers& r) -> std::uint32_t { return r.interruptsEnabled ? 1 : 0; },
     [](Registers& r, std::uint32_t v) { r.interruptsEnabled = v != 0; }},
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
        ref["sp"](registers.sp);
        ref["pc"](registers.pc);
        ref["interruptsEnabled"](registers.interruptsEnabled);
        ref["interruptEnableDelay"](registers.interruptEnableDelay);
        ref["halted"](registers.halted);
        ref["interruptRequested"](registers.interruptRequested);
        ref["interruptOpcode"](registers.interruptOpcode);
    }

    CPU::I8080Registers& registers;
};
} // namespace

I8080Processor::I8080Processor(std::string_view name,
                               Clock clock,
                               AddressSpace& programToUse,
                               AddressSpace& ioToUse)
    : Processor(name, clock)
    , bus {programToUse, ioToUse}
{
}

bool I8080Processor::isIdle() const noexcept
{
    auto& registers = core.registers;
    return registers.halted
           && !(registers.interruptRequested && registers.interruptsEnabled);
}

std::int64_t I8080Processor::execute(std::int64_t cycles)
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

        cyclesIntoSlice += core.step();
    }

    auto used = cyclesIntoSlice;
    cyclesIntoSlice = 0;
    return used;
}

void I8080Processor::setInputLine(int line, bool asserted)
{
    if (line != interruptLine)
        return;

    if (asserted)
        core.requestInterrupt(interruptOpcode);
    else
        core.clearInterruptRequest();
}

void I8080Processor::reset()
{
    core.reset();
}

void I8080Processor::reflect(Miro::Reflector& ref)
{
    Processor::reflect(ref);

    auto registers = RegisterState {core.registers};
    ref["registers"](registers);
    ref["interruptOpcode"](interruptOpcode);
}

eacp::Vector<RegisterValue> I8080Processor::getDebugRegisters() const
{
    return readRegisters(debugRegisters, core.registers);
}

bool I8080Processor::setDebugRegister(int index, std::uint32_t value)
{
    return writeRegister(debugRegisters, core.registers, index, value);
}

std::string I8080Processor::getFlagsText() const
{
    return flagLetters(core.registers.f, "SZ-A-P-C");
}

} // namespace Emulate
