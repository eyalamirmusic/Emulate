#pragma once

#include "Processor.h"
#include "M6502/M6502.h"
#include "../Memory/AddressSpace.h"

#include <cstdint>

namespace Emulate
{
// The 6502 core as a scheduled processor: its bus goes to a 64 KB program
// space. The core makes one bus access per cycle, and the adapter counts them
// as they happen, so a handler asking the time (getCyclesIntoSlice) gets the
// cycle of its own access, not the start of the instruction. A handler can
// end the slice (stopEarly) at the next instruction boundary.
//
// Input lines, asserted meaning pulled low:
//   0 IRQ, level triggered, taken while asserted and I is clear.
//   1 NMI, edge triggered: asserting it makes one interrupt.
//   2 SO, set overflow: asserting it sets V.
//   3 RDY, held low: the CPU stops at the next instruction boundary and
//     burns cycles until it is released.
//
// reset() starts the chip's seven-cycle reset sequence, which runs at the
// start of the next slice and loads PC from FFFC.
class M6502Processor : public Processor
{
public:
    static constexpr int irqLine = 0;
    static constexpr int nmiLine = 1;
    static constexpr int overflowLine = 2;
    static constexpr int readyLine = 3;

    M6502Processor(std::string_view name, Clock clock, AddressSpace& programToUse);

    std::int64_t execute(std::int64_t cycles) override;
    void stopEarly() noexcept override { stopRequested = true; }
    std::int64_t getCyclesIntoSlice() const noexcept override
    {
        return cyclesIntoSlice;
    }
    void setInputLine(int line, bool asserted) override;

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

    CPU::M6502Registers& getRegisters() noexcept { return core.registers; }

    eacp::Vector<RegisterValue> getDebugRegisters() const override;
    bool setDebugRegister(int index, std::uint32_t value) override;
    std::uint32_t getProgramCounter() const noexcept override
    {
        return core.registers.pc;
    }
    std::string getFlagsText() const override;
    Disassembler getDisassembler() const noexcept override
    {
        return disassembleM6502;
    }
    eacp::Vector<AddressSpace*> getAddressSpaces() const override
    {
        return {&bus.program};
    }

private:
    struct Bus
    {
        std::uint8_t read8(std::uint16_t address)
        {
            auto value = program.read(address);
            ++cycles;
            return value;
        }

        void write8(std::uint16_t address, std::uint8_t value)
        {
            program.write(address, value);
            ++cycles;
        }

        AddressSpace& program;
        std::int64_t& cycles;
    };

    bool isIdle() const noexcept;

    std::int64_t cyclesIntoSlice = 0;
    Bus bus;
    CPU::M6502<Bus> core {bus};
    bool notReady = false;
    bool stopRequested = false;
};

} // namespace Emulate
