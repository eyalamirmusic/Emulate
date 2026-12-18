#include "M68000Processor.h"

#include "../Debug/RegisterTable.h"

#include <array>
#include <bit>

namespace Emulate
{
namespace
{
using Field = RegisterField<CPU::M68000Registers>;
using Registers = CPU::M68000Registers;

template <int index>
constexpr Field dataRegister(std::string_view name)
{
    return {name,
            32,
            [](const Registers& r) -> std::uint32_t { return r.d[index]; },
            [](Registers& r, std::uint32_t v) { r.d[index] = v; }};
}

template <int index>
constexpr Field addressRegister(std::string_view name)
{
    return {name,
            32,
            [](const Registers& r) -> std::uint32_t { return r.a[index]; },
            [](Registers& r, std::uint32_t v) { r.a[index] = v; }};
}

// A7 is the active stack pointer; USP and SSP name the two whatever the mode.
constexpr auto debugRegisters = std::array<Field, 20> {{
    dataRegister<0>("D0"),
    dataRegister<1>("D1"),
    dataRegister<2>("D2"),
    dataRegister<3>("D3"),
    dataRegister<4>("D4"),
    dataRegister<5>("D5"),
    dataRegister<6>("D6"),
    dataRegister<7>("D7"),
    addressRegister<0>("A0"),
    addressRegister<1>("A1"),
    addressRegister<2>("A2"),
    addressRegister<3>("A3"),
    addressRegister<4>("A4"),
    addressRegister<5>("A5"),
    addressRegister<6>("A6"),
    addressRegister<7>("A7"),
    {"USP",
     32,
     [](const Registers& r) -> std::uint32_t { return r.usp(); },
     [](Registers& r, std::uint32_t v) { r.setUsp(v); }},
    {"SSP",
     32,
     [](const Registers& r) -> std::uint32_t { return r.ssp(); },
     [](Registers& r, std::uint32_t v) { r.setSsp(v); }},
    {"PC",
     24,
     [](const Registers& r) -> std::uint32_t { return r.pc; },
     [](Registers& r, std::uint32_t v) { r.pc = v; }},
    {"SR",
     16,
     [](const Registers& r) -> std::uint32_t { return r.sr; },
     [](Registers& r, std::uint32_t v) { r.setSR(static_cast<std::uint16_t>(v)); }},
}};

struct RegisterState
{
    void reflect(Miro::Reflector& ref)
    {
        ref["d"](registers.d);
        ref["a"](registers.a);
        ref["otherStackPointer"](registers.otherStackPointer);
        ref["pc"](registers.pc);
        ref["sr"](registers.sr);
    }

    CPU::M68000Registers& registers;
};
} // namespace

M68000Processor::M68000Processor(std::string_view name,
                                 Clock clock,
                                 AddressSpace& programToUse)
    : Processor(name, clock)
    , bus {programToUse, {}, {}}
{
}

std::int64_t M68000Processor::execute(std::int64_t cycles)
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

void M68000Processor::setInputLine(int line, bool asserted)
{
    if (line >= interruptLine(1) && line <= interruptLine(7))
    {
        auto bit = static_cast<std::uint8_t>(1 << (line - interruptLine(1)));

        if (asserted)
            assertedLevels |= bit;
        else
            assertedLevels &= static_cast<std::uint8_t>(~bit);

        updateInterruptLevel();
        return;
    }

    if (line == haltLine)
    {
        haltAsserted = asserted;
        return;
    }

    if (line == resetLine)
    {
        if (resetAsserted && !asserted)
            core.reset();

        resetAsserted = asserted;
    }
}

void M68000Processor::updateInterruptLevel()
{
    // The highest level held: bit level - 1 is set for each.
    core.setInterruptLevel(std::bit_width(static_cast<unsigned>(assertedLevels)));
}

void M68000Processor::reset()
{
    core.reset();
}

void M68000Processor::reflect(Miro::Reflector& ref)
{
    Processor::reflect(ref);

    auto registers = RegisterState {core.registers};
    ref["registers"](registers);

    auto halted = core.isHalted();
    ref["halted"](halted);
    core.fault = halted ? CPU::M68000Fault::doubleFault : CPU::M68000Fault::none;

    ref["faultAddress"](core.faultAddress);
    ref["instructionAddress"](core.instructionAddress);
    ref["stopped"](core.stopped);
    ref["interruptLevel"](core.interruptLevel);
    ref["level7Edge"](core.level7Edge);
    ref["assertedLevels"](assertedLevels);
    ref["haltAsserted"](haltAsserted);
    ref["resetAsserted"](resetAsserted);
}

eacp::Vector<RegisterValue> M68000Processor::getDebugRegisters() const
{
    return readRegisters(debugRegisters, core.registers);
}

bool M68000Processor::setDebugRegister(int index, std::uint32_t value)
{
    return writeRegister(debugRegisters, core.registers, index, value);
}

std::string M68000Processor::getFlagsText() const
{
    auto sr = core.registers.sr;
    auto mask = (sr & CPU::M68000Flags::interruptMask) >> 8;
    auto text = std::string {};

    text += (sr & CPU::M68000Flags::trace) != 0 ? 'T' : '.';
    text += (sr & CPU::M68000Flags::supervisor) != 0 ? 'S' : '.';
    text += static_cast<char>('0' + mask);
    text += flagLetters(static_cast<std::uint8_t>(sr), "---XNZVC").substr(3);
    return text;
}

} // namespace Emulate
