#pragma once

#include "Processor.h"
#include "M68000/M68000.h"
#include "../Memory/AddressSpace.h"

#include <cstdint>
#include <functional>
#include <utility>

namespace Emulate
{
// The 68000 core as a scheduled processor: its bus goes to one address space
// (I/O is memory mapped) through AddressSpace's word accesses, so RAM and ROM
// mapped directly cost a page lookup and two loads per word. The space is
// normally 24 bits wide; a narrower one sees only the low address lines. It
// runs instruction by instruction so a handler can end the slice (stopEarly)
// and ask the exact time (getCyclesIntoSlice), which is the start of the
// instruction making the access.
//
// Input lines, asserted meaning pulled low:
//   1-7 an interrupt source at that level (interruptLine(level)). Any number
//       may be held at once: the IPL inputs see the highest, as through the
//       priority encoder a board puts in front of them. Each is a level, held
//       until the device is serviced; level 7 is also taken on each rise to
//       7, whatever the mask.
//   8 HALT, held: the CPU stops at the next instruction boundary and burns
//     cycles until it is released.
//   9 RESET, held: the CPU is in reset and burns cycles; releasing it runs
//     the reset exception (SSP and PC from the first two vectors).
//
// The interrupt acknowledge cycle asks the acknowledge handler, which returns
// a vector number (0-255) or one of CPU::M68000Acknowledge; without one every
// interrupt is autovectored. The RESET instruction calls the reset handler,
// which resets the board's other devices.
class M68000Processor : public Processor
{
public:
    static constexpr int haltLine = 8;
    static constexpr int resetLine = 9;

    static constexpr int interruptLine(int level) noexcept { return level; }

    using AcknowledgeHandler = std::function<int(int level)>;
    using ResetHandler = std::function<void()>;

    M68000Processor(std::string_view name, Clock clock, AddressSpace& programToUse);

    std::int64_t execute(std::int64_t cycles) override;
    void stopEarly() noexcept override { stopRequested = true; }
    std::int64_t getCyclesIntoSlice() const noexcept override
    {
        return cyclesIntoSlice;
    }
    void setInputLine(int line, bool asserted) override;

    void setAcknowledgeHandler(AcknowledgeHandler handler)
    {
        bus.acknowledge = std::move(handler);
    }

    void setResetHandler(ResetHandler handler) { bus.resetHandler = std::move(handler); }

    // Reads the reset vectors through the address space, so the memory map
    // must be in place first.
    void reset() override;
    void reflect(Miro::Reflector& ref) override;

    CPU::M68000Registers& getRegisters() noexcept { return core.registers; }
    const CPU::M68000Registers& getRegisters() const noexcept { return core.registers; }

    // Halted by a double fault, until reset.
    bool isHalted() const noexcept { return core.isHalted(); }

    // Waiting after STOP.
    bool isStopped() const noexcept { return core.isStopped(); }

    // The level the IPL inputs see now.
    int getInterruptLevel() const noexcept { return core.getInterruptLevel(); }

    eacp::Vector<RegisterValue> getDebugRegisters() const override;
    bool setDebugRegister(int index, std::uint32_t value) override;
    std::uint32_t getProgramCounter() const noexcept override
    {
        return core.registers.pc;
    }
    std::string getFlagsText() const override;
    Disassembler getDisassembler() const noexcept override
    {
        return disassembleM68000;
    }
    int getInstructionAlignment() const noexcept override { return 2; }
    eacp::Vector<AddressSpace*> getAddressSpaces() const override
    {
        return {&bus.program};
    }

private:
    struct Bus
    {
        std::uint8_t read8(std::uint32_t address) { return program.read(address); }
        std::uint16_t read16(std::uint32_t address) { return program.read16(address); }

        void write8(std::uint32_t address, std::uint8_t value)
        {
            program.write(address, value);
        }

        void write16(std::uint32_t address, std::uint16_t value)
        {
            program.write16(address, value);
        }

        int acknowledgeInterrupt(int level)
        {
            if (acknowledge)
                return acknowledge(level);

            return CPU::M68000Acknowledge::autovector;
        }

        void resetDevices()
        {
            if (resetHandler)
                resetHandler();
        }

        AddressSpace& program;
        AcknowledgeHandler acknowledge;
        ResetHandler resetHandler;
    };

    // Nothing to run: halted, stopped with no interrupt to take, or held by
    // HALT or RESET.
    bool isIdle() const noexcept
    {
        return haltAsserted || resetAsserted || core.isHalted()
               || (core.isStopped() && !core.hasPendingInterrupt());
    }

    void updateInterruptLevel();

    Bus bus;
    CPU::M68000<Bus> core {bus};

    // Bit level - 1 for each interrupt source held.
    std::uint8_t assertedLevels = 0;
    bool haltAsserted = false;
    bool resetAsserted = false;

    std::int64_t cyclesIntoSlice = 0;
    bool stopRequested = false;
};

} // namespace Emulate
