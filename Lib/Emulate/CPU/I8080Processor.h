#pragma once

#include "Processor.h"
#include "I8080/I8080.h"
#include "../Memory/AddressSpace.h"

#include <cstdint>

namespace Emulate
{
// The 8080 core as a scheduled processor: its bus goes to a 64 KB program
// space and a 256-port I/O space, and it runs instruction by instruction so a
// handler can end the slice (stopEarly) and ask the exact time
// (getCyclesIntoSlice).
//
// Input line 0 is INT. Raising it requests an interrupt with the current
// interrupt opcode (RST 7 unless set), latched until the CPU accepts it, as
// I8080::requestInterrupt does; clearing it withdraws a request not yet taken.
class I8080Processor : public Processor
{
public:
    static constexpr int interruptLine = 0;

    I8080Processor(std::string_view name,
                   Clock clock,
                   AddressSpace& programToUse,
                   AddressSpace& ioToUse);

    std::int64_t execute(std::int64_t cycles) override;
    void stopEarly() noexcept override { stopRequested = true; }
    std::int64_t getCyclesIntoSlice() const noexcept override
    {
        return cyclesIntoSlice;
    }
    void setInputLine(int line, bool asserted) override;

    // The instruction the interrupting device puts on the bus at INTA.
    void setInterruptOpcode(std::uint8_t opcode) noexcept
    {
        interruptOpcode = opcode;
    }

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

    CPU::I8080Registers& getRegisters() noexcept { return core.registers; }

    eacp::Vector<RegisterValue> getDebugRegisters() const override;
    bool setDebugRegister(int index, std::uint32_t value) override;
    std::uint32_t getProgramCounter() const noexcept override
    {
        return core.registers.pc;
    }
    std::string getFlagsText() const override;
    Disassembler getDisassembler() const noexcept override
    {
        return disassembleI8080;
    }
    eacp::Vector<AddressSpace*> getAddressSpaces() const override
    {
        return {&bus.program, &bus.io};
    }

private:
    struct Bus
    {
        std::uint8_t read8(std::uint16_t address) { return program.read(address); }

        void write8(std::uint16_t address, std::uint8_t value)
        {
            program.write(address, value);
        }

        std::uint8_t in(std::uint8_t port) { return io.read(port); }
        void out(std::uint8_t port, std::uint8_t value) { io.write(port, value); }

        AddressSpace& program;
        AddressSpace& io;
    };

    bool isIdle() const noexcept;

    Bus bus;
    CPU::I8080<Bus> core {bus};
    std::uint8_t interruptOpcode = CPU::I8080<Bus>::rstOpcode(7);
    std::int64_t cyclesIntoSlice = 0;
    bool stopRequested = false;
};

} // namespace Emulate
