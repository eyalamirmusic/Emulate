#include "M6809Processor.h"

#include "../Debug/RegisterTable.h"

#include <array>

namespace Emulate
{
namespace
{
using Field = RegisterField<CPU::M6809Registers>;
using Registers = CPU::M6809Registers;

constexpr auto debugRegisters = std::array<Field, 10> {{
    {"A",
     8,
     [](const Registers& r) -> std::uint32_t { return r.a; },
     [](Registers& r, std::uint32_t v) { r.a = static_cast<std::uint8_t>(v); }},
    {"B",
     8,
     [](const Registers& r) -> std::uint32_t { return r.b; },
     [](Registers& r, std::uint32_t v) { r.b = static_cast<std::uint8_t>(v); }},
    {"D",
     16,
     [](const Registers& r) -> std::uint32_t { return r.d(); },
     [](Registers& r, std::uint32_t v) { r.setD(static_cast<std::uint16_t>(v)); }},
    {"X",
     16,
     [](const Registers& r) -> std::uint32_t { return r.x; },
     [](Registers& r, std::uint32_t v) { r.x = static_cast<std::uint16_t>(v); }},
    {"Y",
     16,
     [](const Registers& r) -> std::uint32_t { return r.y; },
     [](Registers& r, std::uint32_t v) { r.y = static_cast<std::uint16_t>(v); }},
    {"U",
     16,
     [](const Registers& r) -> std::uint32_t { return r.u; },
     [](Registers& r, std::uint32_t v) { r.u = static_cast<std::uint16_t>(v); }},
    {"S",
     16,
     [](const Registers& r) -> std::uint32_t { return r.s; },
     [](Registers& r, std::uint32_t v) { r.s = static_cast<std::uint16_t>(v); }},
    {"PC",
     16,
     [](const Registers& r) -> std::uint32_t { return r.pc; },
     [](Registers& r, std::uint32_t v) { r.pc = static_cast<std::uint16_t>(v); }},
    {"DP",
     8,
     [](const Registers& r) -> std::uint32_t { return r.dp; },
     [](Registers& r, std::uint32_t v) { r.dp = static_cast<std::uint8_t>(v); }},
    {"CC",
     8,
     [](const Registers& r) -> std::uint32_t { return r.cc; },
     [](Registers& r, std::uint32_t v) { r.cc = static_cast<std::uint8_t>(v); }},
}};

struct RegisterState
{
    void reflect(Miro::Reflector& ref)
    {
        ref["a"](registers.a);
        ref["b"](registers.b);
        ref["dp"](registers.dp);
        ref["cc"](registers.cc);
        ref["x"](registers.x);
        ref["y"](registers.y);
        ref["u"](registers.u);
        ref["s"](registers.s);
        ref["pc"](registers.pc);
        ref["nmiArmed"](registers.nmiArmed);
        ref["nmiLine"](registers.nmiLine);
        ref["nmiPending"](registers.nmiPending);
        ref["firqLine"](registers.firqLine);
        ref["irqLine"](registers.irqLine);
        ref["waitingForInterrupt"](registers.waitingForInterrupt);
        ref["synchronizing"](registers.synchronizing);
        ref["stopped"](registers.stopped);
    }

    CPU::M6809Registers& registers;
};
} // namespace

M6809Processor::M6809Processor(std::string_view name,
                               Clock clock,
                               AddressSpace& programToUse)
    : Processor(name, clock)
    , bus {programToUse}
{
}

std::int64_t M6809Processor::execute(std::int64_t cycles)
{
    stopRequested = false;
    cyclesIntoSlice = 0;

    while (cyclesIntoSlice < cycles && !stopRequested)
    {
        if (core.isWaiting())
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

void M6809Processor::setInputLine(int line, bool asserted)
{
    switch (line)
    {
        case irqLine:
            core.setIrqLine(asserted);
            break;
        case firqLine:
            core.setFirqLine(asserted);
            break;
        case nmiLine:
            core.setNmiLine(asserted);
            break;
        default:
            break;
    }
}

void M6809Processor::reset()
{
    core.reset();
}

void M6809Processor::reflect(Miro::Reflector& ref)
{
    Processor::reflect(ref);

    auto registers = RegisterState {core.registers};
    ref["registers"](registers);
}

eacp::Vector<RegisterValue> M6809Processor::getDebugRegisters() const
{
    return readRegisters(debugRegisters, core.registers);
}

bool M6809Processor::setDebugRegister(int index, std::uint32_t value)
{
    return writeRegister(debugRegisters, core.registers, index, value);
}

std::string M6809Processor::getFlagsText() const
{
    return flagLetters(core.registers.cc, "EFHINZVC");
}

} // namespace Emulate
