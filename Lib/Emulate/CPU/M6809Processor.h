#pragma once

#include "Processor.h"
#include "M6809/M6809.h"
#include "../Memory/AddressSpace.h"

#include <cstdint>

namespace Emulate
{
// The 6809 core as a scheduled processor: its bus goes to one 64 KB address
// space (I/O is memory mapped), and it runs instruction by instruction so a
// handler can end the slice (stopEarly) and ask the exact time
// (getCyclesIntoSlice). Cycles are the 6809's E-clock cycles, so the clock
// given is the E frequency (the crystal divided by four on an MC6809).
//
// Input lines: IRQ and FIRQ are levels, held until cleared. NMI is taken on
// the rising edge, and only once the program has loaded S after reset.
class M6809Processor : public Processor
{
public:
    static constexpr int irqLine = 0;
    static constexpr int firqLine = 1;
    static constexpr int nmiLine = 2;

    M6809Processor(std::string_view name, Clock clock, AddressSpace& programToUse);

    std::int64_t execute(std::int64_t cycles) override;
    void stopEarly() noexcept override { stopRequested = true; }
    std::int64_t getCyclesIntoSlice() const noexcept override
    {
        return cyclesIntoSlice;
    }
    void setInputLine(int line, bool asserted) override;

    // Reads the reset vector through the address space, so the memory map
    // must be in place first.
    void reset() override;
    void reflect(Miro::Reflector& ref) override;

    CPU::M6809Registers& getRegisters() noexcept { return core.registers; }

    eacp::Vector<RegisterValue> getDebugRegisters() const override;
    bool setDebugRegister(int index, std::uint32_t value) override;
    std::uint32_t getProgramCounter() const noexcept override
    {
        return core.registers.pc;
    }
    std::string getFlagsText() const override;
    Disassembler getDisassembler() const noexcept override
    {
        return disassembleM6809;
    }
    eacp::Vector<AddressSpace*> getAddressSpaces() const override
    {
        return {&bus.program};
    }

private:
    struct Bus
    {
        std::uint8_t read8(std::uint16_t address) { return program.read(address); }

        void write8(std::uint16_t address, std::uint8_t value)
        {
            program.write(address, value);
        }

        AddressSpace& program;
    };

    Bus bus;
    CPU::M6809<Bus> core {bus};
    std::int64_t cyclesIntoSlice = 0;
    bool stopRequested = false;
};

} // namespace Emulate
