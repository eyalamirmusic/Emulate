#pragma once

#include "../Core/Device.h"
#include "../Core/Time.h"
#include "../Debug/Disassembler.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace Emulate
{
class AddressSpace;
class Processor;

// One register as a debugger shows it: its name, width in bits and value.
struct RegisterValue
{
    std::string_view name;
    int bits = 8;
    std::uint32_t value = 0;
};

// Watches a processor's instructions for a debugger (see Debugger). While one
// is attached, the processor asks it before each instruction it runs; true
// stops it there, before the instruction, and the monitor has asked the
// scheduler to break (Scheduler::requestBreak). With none attached, which is
// always the case outside a debugger, the check is a single null test.
class ExecutionMonitor
{
public:
    virtual ~ExecutionMonitor() = default;

    virtual bool shouldStop(Processor& processor, std::uint32_t pc) = 0;

    // Asked instead of shouldStop() while the processor is halted, waiting
    // for something to wake it (HALT, SYNC, CWAI, RDY held low), before it
    // idles `cycles` cycles at `pc`. Returns how many of them it may idle:
    // fewer stops it once those are idled, and then the monitor has asked the
    // scheduler to break. A pause in idling changes nothing about the run.
    virtual std::int64_t limitIdle(Processor&, std::uint32_t, std::int64_t cycles)
    {
        return cycles;
    }
};

// A device the scheduler runs in time slices: a CPU, or anything else that
// executes on its own clock (an MCU, a DSP). The scheduler asks it to run a
// budget of cycles, and it runs whole instructions until the budget is used,
// returning how many cycles it actually took (which may overshoot by part of
// an instruction). The scheduler then keeps its cycle count and so its time.
//
// A processor that is halted, waiting for an interrupt, burns the budget and
// returns it (a debugger may cut that short, see limitIdle()). A processor that is suspended (held in reset, bus granted away)
// is not run; the scheduler moves its clock along with the slice instead.
class Processor : public Device
{
public:
    Processor(std::string_view name, Clock clockToUse);

    // Runs at least `cycles` cycles unless stopEarly() is called meanwhile, and
    // returns the cycles used. `cycles` is always positive.
    virtual std::int64_t execute(std::int64_t cycles) = 0;

    // Asks a running execute() to return at the next instruction boundary.
    // Called from inside execute(), by a memory handler or a timer arming,
    // when something the other devices must see has happened. A processor
    // that cannot stop early may ignore it: the slice is still cut correctly
    // for every other device, only this one overshoots.
    virtual void stopEarly() noexcept {}

    // The cycles the running execute() has used so far, so a handler called
    // from inside it can ask the exact time. 0 when not running, and 0 is
    // also an acceptable answer from a core that does not track it.
    virtual std::int64_t getCyclesIntoSlice() const noexcept { return 0; }

    // An input pin: an interrupt (IRQ, NMI, INT), RESET, HOLD, WAIT. Numbering
    // is the processor's own. The processor samples it at its own instruction
    // boundaries; see InterruptLine for delivering one from another device.
    virtual void setInputLine(int line, bool asserted);

    Clock getClock() const noexcept { return clock; }

    // Changes the clock from the current cycle on, without moving the time
    // already run.
    void setClock(Clock newClock) noexcept;

    std::int64_t getTotalCycles() const noexcept { return totalCycles; }

    // The time the processor has run to, at the end of its last slice.
    Time getLocalTime() const noexcept;

    // The time inside a running slice, as exact as getCyclesIntoSlice().
    Time getCurrentTime() const noexcept;

    // The cycle count that brings the processor to `time`.
    std::int64_t cyclesAt(Time time) const noexcept;

    void setSuspended(bool shouldSuspend) noexcept { suspended = shouldSuspend; }
    bool isSuspended() const noexcept { return suspended; }

    void reflect(Miro::Reflector& ref) override;

    // The debugger's view of the processor. None of it is used while running,
    // and a processor that offers none keeps these defaults.

    // Every register, in the order a debugger lists them, with their values
    // now. setDebugRegister() takes an index into that list.
    virtual eacp::Vector<RegisterValue> getDebugRegisters() const { return {}; }
    virtual bool setDebugRegister(int index, std::uint32_t value);

    // The address of the next instruction.
    virtual std::uint32_t getProgramCounter() const noexcept { return 0; }

    // The flags as letters, most significant bit first, '.' for a clear flag.
    virtual std::string getFlagsText() const { return {}; }

    // Decodes the instruction set; null for a processor without one.
    virtual Disassembler getDisassembler() const noexcept { return nullptr; }

    // Instructions start on multiples of this many bytes: 1 for the 8-bit
    // CPUs, 2 for one whose code is word aligned.
    virtual int getInstructionAlignment() const noexcept { return 1; }

    // The buses it drives, the one the program counter addresses first.
    virtual eacp::Vector<AddressSpace*> getAddressSpaces() const { return {}; }

    // Attaches the debugger's watch over every instruction; null detaches.
    void setMonitor(ExecutionMonitor* monitorToUse) noexcept
    {
        monitor = monitorToUse;
    }
    ExecutionMonitor* getMonitor() const noexcept { return monitor; }

protected:
    // For execute(), before each instruction: true means stop the slice here,
    // without running it. One well-predicted branch when no monitor is set.
    bool shouldStopAt(std::uint32_t pc)
    {
        return monitor != nullptr && monitor->shouldStop(*this, pc);
    }

    // For execute(), while halted: how many of the `cycles` left in the slice
    // to idle (see ExecutionMonitor::limitIdle). All of them without a monitor.
    std::int64_t limitIdle(std::uint32_t pc, std::int64_t cycles)
    {
        return monitor == nullptr ? cycles : monitor->limitIdle(*this, pc, cycles);
    }

private:
    friend class Scheduler;

    void addCycles(std::int64_t cycles) noexcept { totalCycles += cycles; }
    void skipTo(Time time) noexcept;

    Clock clock;
    std::int64_t totalCycles = 0;
    std::int64_t clockOriginCycles = 0;
    Time clockOrigin;
    bool suspended = false;
    ExecutionMonitor* monitor = nullptr;
};

} // namespace Emulate
