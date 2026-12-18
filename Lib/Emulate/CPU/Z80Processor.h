#pragma once

#include "Processor.h"
#include "Z80/Z80.h"
#include "../Memory/AddressSpace.h"

#include <cstdint>

namespace Emulate
{
// The Z80 core as a scheduled processor: its bus goes to a 64 KB program
// space and an I/O space, and it runs instruction by instruction so a handler
// can end the slice (stopEarly) and ask the exact time (getCyclesIntoSlice).
// Ports carry all 16 address bits; an I/O space narrower than that sees only
// the low ones, as a board that decodes A0-A7 does.
//
// Input line 0 is INT. Raising it requests an interrupt with the current
// data-bus value (FF unless set: RST 38h in IM 0, the low vector byte in
// IM 2), latched until the CPU accepts it, as Z80::requestInterrupt does;
// clearing it withdraws a request not yet taken. Input line 1 is NMI, edge
// triggered: raising it makes one non-maskable interrupt.
class Z80Processor : public Processor
{
public:
    static constexpr int interruptLine = 0;
    static constexpr int nmiLine = 1;

    Z80Processor(std::string_view name,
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

    // The byte the interrupting device puts on the data bus at acknowledge.
    void setInterruptVector(std::uint8_t dataBus) noexcept
    {
        interruptVector = dataBus;
    }

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

    CPU::Z80Registers& getRegisters() noexcept { return core.registers; }

    eacp::Vector<RegisterValue> getDebugRegisters() const override;
    bool setDebugRegister(int index, std::uint32_t value) override;
    std::uint32_t getProgramCounter() const noexcept override
    {
        return core.registers.pc;
    }
    std::string getFlagsText() const override;
    Disassembler getDisassembler() const noexcept override { return disassembleZ80; }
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

        std::uint8_t in(std::uint16_t port) { return io.read(port); }
        void out(std::uint16_t port, std::uint8_t value) { io.write(port, value); }

        AddressSpace& program;
        AddressSpace& io;
    };

    Bus bus;
    CPU::Z80<Bus> core {bus};
    std::uint8_t interruptVector = 0xFF;
    bool nmiAsserted = false;
    std::int64_t cyclesIntoSlice = 0;
    bool stopRequested = false;
};

} // namespace Emulate
