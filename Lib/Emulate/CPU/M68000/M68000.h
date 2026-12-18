#pragma once

#include "M68000Bus.h"
#include "M68000Registers.h"
#include "M68000Tables.h"

#include <bit>
#include <cstdint>
#include <utility>

namespace Emulate::CPU
{
// Why the CPU has halted. It stays halted until reset.
enum class M68000Fault
{
    none,

    // An address error while the CPU was already processing an address
    // error or a reset (stacking the frame, fetching the vector or the
    // handler's first word): the chip halts rather than fault again.
    doubleFault
};

// A Motorola MC68000, instruction-accurate with the User's Manual cycle
// counts (section 8), written from the Programmer's Reference Manual.
//
// Memory is fetched as it is needed rather than through a modelled two-word
// prefetch queue, so code that rewrites the words just after the instruction
// running sees the new values a little earlier than the chip would. Long
// operands move as two word accesses, the high word first. Read-modify-write
// instructions that only write (CLR, Scc) still read first, as the chip does.
//
// Exceptions are processed as the User's Manual (section 6) describes:
//   - Address error (group 0): a word or long access, or an instruction
//     fetch, at an odd address abandons the instruction and stacks the
//     seven-word frame. What was done before the faulting access stays done.
//   - Illegal instruction, line A, line F and privilege violation (group 1)
//     stack the instruction's own address; trace (group 1) and interrupts
//     stack the next instruction's.
//   - Interrupts: setInterruptLevel() drives the IPL inputs. A level above
//     the SR mask is taken at the next instruction boundary; level 7 also
//     whenever it rises to 7 from below, whatever the mask. The vector comes
//     from the bus's acknowledgeInterrupt() if it has one (see
//     M68000AcknowledgingBus), and is the autovector otherwise.
//   - Reset: reset() loads SSP and PC from the first two vectors.
//   - TRAP, TRAPV, CHK and divide by zero (group 2) stack the next
//     instruction's address, and a traced one is traced into its handler.
//
// STOP leaves the CPU stopped (isStopped()) until an interrupt above the
// new mask, or a trace exception if T was set when STOP began. The RESET
// instruction calls the bus's resetDevices() if it has one (see
// M68000ResettingBus) and does not reset the CPU.
template <M68000Bus Bus>
class M68000
{
public:
    explicit M68000(Bus& busToUse)
        : bus(busToUse)
    {
    }

    // RESET: supervisor mode, interrupts masked, trace off, SSP and PC from
    // the first two vectors. Other registers keep their values. An odd PC
    // faults on its first fetch, which halts the CPU. Returns the cycles the
    // reset exception takes.
    int reset()
    {
        fault = M68000Fault::none;
        level7Edge = false;
        stopped = false;
        registers.setSR(M68000Flags::supervisor | M68000Flags::interruptMask);

        try
        {
            registers.a[7] = read(0, longSize);
            jumpTo(read(4, longSize), M68000Tables::targetFetchCycles);
        }
        catch (const AddressErrorAbort&)
        {
            halt(M68000Fault::doubleFault, pendingAddressError.address);
        }

        return M68000Tables::resetCycles;
    }

    bool isHalted() const { return fault != M68000Fault::none; }

    // After STOP, until an interrupt is taken.
    bool isStopped() const { return stopped; }

    // The level (0-7) the IPL inputs encode: 0 is no request. A board
    // holds it until the device is serviced.
    void setInterruptLevel(int level)
    {
        level &= 7;

        if (level == 7 && interruptLevel != 7)
            level7Edge = true;

        interruptLevel = level;
    }

    int getInterruptLevel() const { return interruptLevel; }

    // Whether the next step() takes an interrupt: one above the mask, or a
    // level 7 edge. A stopped CPU with none has nothing to do but idle.
    bool hasPendingInterrupt() const { return pendingInterrupt() != 0; }

    // Runs one instruction, with any exception it raises and the trace
    // exception after it, or takes a pending interrupt, and returns the
    // cycles that took. Once halted, or while stopped, it idles.
    int step()
    {
        if (isHalted())
            return M68000Tables::idleCycles;

        try
        {
            if (auto level = pendingInterrupt(); level != 0)
            {
                stopped = false;
                return interrupt(level);
            }

            if (stopped)
                return M68000Tables::idleCycles;

            return instruction();
        }
        catch (const AddressErrorAbort&)
        {
            return addressErrorException();
        }
    }

    // Runs whole instructions until at least cycleBudget cycles are used and
    // returns the count, which can overshoot by part of one instruction. A
    // halted CPU uses up the rest of the budget.
    int run(int cycleBudget)
    {
        auto used = 0;

        while (used < cycleBudget)
        {
            if (isHalted())
                return cycleBudget;

            used += step();
        }

        return used;
    }

    M68000Registers registers;

    // What halted the CPU, the address involved (the access for a double
    // fault, the instruction otherwise) and the last instruction it started.
    M68000Fault fault = M68000Fault::none;
    std::uint32_t faultAddress = 0;
    std::uint32_t instructionAddress = 0;

    // The state kept between instructions besides the registers, public so
    // a save state can hold it: whether STOP is waiting, the IPL level, and
    // a rise to level 7 not yet taken. Set them only to restore a state.
    bool stopped = false;
    int interruptLevel = 0;
    bool level7Edge = false;

private:
    using Mode = M68000Tables::AddressingMode;

    // Thrown on an address error to abandon the instruction, or the
    // exception processing, that made the access. The details wait in
    // pendingAddressError.
    struct AddressErrorAbort
    {
    };

    // An address error frame's contents, and the cycles the instruction
    // used before the faulting access.
    struct AddressError
    {
        std::uint32_t address = 0;
        std::uint16_t status = 0;
        std::uint32_t stackedPC = 0;
        int cycles = 0;
    };

    enum Size
    {
        byteSize = 1,
        wordSize = 2,
        longSize = 4
    };

    // How an arithmetic result sets Z and X: ADDX, SUBX and NEGX only ever
    // clear Z, so a multi-precision chain tests the whole value; compares
    // leave X alone.
    enum class Extend
    {
        normal,
        extended,
        compare
    };

    enum class Operation
    {
        add,
        subtract,
        compare,
        andOperation,
        orOperation,
        exclusiveOr
    };

    // A resolved effective address: a register, a memory address (with any
    // increment or decrement and extension words already done) or an
    // immediate value.
    struct Operand
    {
        Mode mode = Mode::invalidMode;
        int reg = 0;
        std::uint32_t address = 0;
        std::uint32_t value = 0;
    };

    static constexpr std::uint32_t addressMask = 0x00FFFFFF;

    // ------------------------------------------------------------- sizes

    static std::uint32_t maskOf(Size size)
    {
        switch (size)
        {
            case byteSize:
                return 0xFF;
            case wordSize:
                return 0xFFFF;
            default:
                return 0xFFFFFFFF;
        }
    }

    static std::uint32_t msbOf(Size size)
    {
        switch (size)
        {
            case byteSize:
                return 0x80;
            case wordSize:
                return 0x8000;
            default:
                return 0x80000000;
        }
    }

    // The size field most instructions keep in bits 6-7: 0 byte, 1 word,
    // 2 long (3 is never a size, and the callers decode it first).
    static Size sizeField(std::uint16_t opcode)
    {
        switch ((opcode >> 6) & 3)
        {
            case 0:
                return byteSize;
            case 1:
                return wordSize;
            default:
                return longSize;
        }
    }

    static std::uint32_t signExtend8(std::uint32_t value)
    {
        return static_cast<std::uint32_t>(
            static_cast<std::int32_t>(static_cast<std::int8_t>(value & 0xFF)));
    }

    static std::uint32_t signExtend16(std::uint32_t value)
    {
        return static_cast<std::uint32_t>(
            static_cast<std::int32_t>(static_cast<std::int16_t>(value & 0xFFFF)));
    }

    static std::uint32_t signExtend(std::uint32_t value, Size size)
    {
        switch (size)
        {
            case byteSize:
                return signExtend8(value);
            case wordSize:
                return signExtend16(value);
            default:
                return value;
        }
    }

    // -------------------------------------------------------- exceptions

    void halt(M68000Fault cause, std::uint32_t address)
    {
        fault = cause;
        faultAddress = address;
    }

    // Fetches and runs one instruction, then takes the trace exception if
    // T was set when it started and it did not end in a group 1 exception.
    // A traced STOP takes it too, and does not stay stopped.
    int instruction()
    {
        auto isTraced = registers.flag(M68000Flags::trace);
        instructionAddress = registers.pc;
        cyclesSoFar = 0;
        prefetchedAhead = 0;
        tookGroup1 = false;

        instructionRegister = static_cast<std::uint16_t>(fetch16());
        cyclesSoFar = 0;

        auto cycles = execute(instructionRegister);

        if (isTraced && !tookGroup1 && !isHalted())
        {
            stopped = false;
            exception(M68000Vectors::trace, registers.pc);
            cycles += M68000Tables::exceptionCycles;
        }

        return cycles;
    }

    // Illegal instruction, line A, line F and privilege violation: the
    // instruction does not run, and its own address is stacked.
    int group1(int vector)
    {
        tookGroup1 = true;
        exception(vector, instructionAddress);
        return M68000Tables::exceptionCycles;
    }

    int illegal() { return group1(M68000Vectors::illegalInstruction); }

    // TRAP, TRAPV, CHK and divide by zero: the instruction completes, and
    // the next one's address is stacked. Returns the cycles given.
    int group2(int vector, int cycles)
    {
        exception(vector, registers.pc);
        return cycles;
    }

    // A privileged instruction in user mode starts with
    //     if (!registers.isSupervisor())
    //         return privilegeViolation();
    int privilegeViolation() { return group1(M68000Vectors::privilegeViolation); }

    // Supervisor mode with trace off, keeping everything else.
    void enterSupervisor()
    {
        auto sr = static_cast<std::uint16_t>(registers.sr | M68000Flags::supervisor);
        registers.setSR(static_cast<std::uint16_t>(sr & ~M68000Flags::trace));
    }

    // Group 1 and 2 exception entry: the three-word frame of SR and the
    // return address on the supervisor stack, then the handler from the
    // vector. The callers count the cycles; TRAP, TRAPV, CHK and divide by
    // zero come here too, with the next instruction's address.
    void exception(int vector, std::uint32_t returnAddress)
    {
        auto sr = registers.sr;
        enterSupervisor();
        push32(returnAddress);
        push16(sr);
        loadHandler(vector);
    }

    void loadHandler(int vector)
    {
        auto handler = read(static_cast<std::uint32_t>(vector) * 4, longSize);
        cyclesSoFar = 0;
        jumpTo(handler, M68000Tables::targetFetchCycles);
    }

    // The highest level waiting to be taken, or 0.
    int pendingInterrupt() const
    {
        if (level7Edge)
            return 7;

        auto mask = (registers.sr & M68000Flags::interruptMask) >> 8;
        return interruptLevel > mask ? interruptLevel : 0;
    }

    int interrupt(int level)
    {
        if (level == 7)
            level7Edge = false;

        instructionAddress = registers.pc;
        cyclesSoFar = 0;

        auto sr = registers.sr;
        enterSupervisor();
        registers.sr = static_cast<std::uint16_t>(
            (registers.sr & ~M68000Flags::interruptMask) | (level << 8));

        push32(registers.pc);
        push16(sr);
        loadHandler(acknowledge(level));
        return M68000Tables::interruptCycles;
    }

    // The interrupt acknowledge cycle: the vector the device supplies, or
    // the autovector or spurious vector.
    int acknowledge(int level)
    {
        auto answer = M68000Acknowledge::autovector;

        if constexpr (M68000AcknowledgingBus<Bus>)
            answer = static_cast<int>(bus.acknowledgeInterrupt(level));

        if (answer == M68000Acknowledge::autovector)
            return M68000Vectors::firstAutovector + level - 1;

        if (answer == M68000Acknowledge::spurious)
            return M68000Vectors::spuriousInterrupt;

        return answer & 0xFF;
    }

    // Abandons what the CPU is doing with an address error. stackedPC is the
    // PC the frame records; cyclesBefore what was used before this access.
    [[noreturn]] void addressError(std::uint32_t address,
                                   bool isRead,
                                   bool isProgram,
                                   std::uint32_t stackedPC,
                                   int cyclesBefore)
    {
        // The status word: function code in bits 0-2, then a bit the
        // single-step vectors set for program fetches and clear for operand
        // accesses (the manual calls it I/N, "0 = instruction", the other
        // way round), R/W, and the rest of the instruction register above.
        auto functionCode = (registers.isSupervisor() ? 4 : 0) | (isProgram ? 2 : 1);
        auto status = (instructionRegister & 0xFFE0) | (isRead ? 0x10 : 0)
                      | (isProgram ? 0x08 : 0) | functionCode;

        pendingAddressError = {
            address, static_cast<std::uint16_t>(status), stackedPC, cyclesBefore};
        throw AddressErrorAbort {};
    }

    // Group 0: the seven-word frame (status word, access address, IR, SR,
    // PC). A second address error while stacking it halts the CPU.
    int addressErrorException()
    {
        auto error = pendingAddressError;
        auto sr = registers.sr;
        auto cycles = error.cycles + M68000Tables::addressErrorCycles;

        try
        {
            enterSupervisor();
            push32(error.stackedPC);
            push16(sr);
            push16(instructionRegister);
            push32(error.address);
            push16(error.status);
            loadHandler(M68000Vectors::addressError);
        }
        catch (const AddressErrorAbort&)
        {
            halt(M68000Fault::doubleFault, pendingAddressError.address);
        }

        return cycles;
    }

    // --------------------------------------------------------------- bus

    // An odd word or long operand address is an address error. The frame
    // stacks the PC as far as the chip's prefetch has moved it: two bytes
    // short of the next unread word, more when the instruction prefetched
    // early.
    void checkOperandAddress(std::uint32_t address, Size size, bool isRead)
    {
        if (size != byteSize && (address & 1) != 0)
            addressError(address,
                         isRead,
                         false,
                         registers.pc - 2
                             + static_cast<std::uint32_t>(prefetchedAhead),
                         cyclesSoFar);
    }

    std::uint32_t read(std::uint32_t address, Size size)
    {
        checkOperandAddress(address, size, true);
        cyclesSoFar += size == longSize ? 8 : 4;

        switch (size)
        {
            case byteSize:
                return static_cast<std::uint8_t>(bus.read8(address & addressMask));
            case wordSize:
                return static_cast<std::uint16_t>(bus.read16(address & addressMask));
            default:
            {
                auto high = static_cast<std::uint32_t>(
                    static_cast<std::uint16_t>(bus.read16(address & addressMask)));
                auto low = static_cast<std::uint32_t>(static_cast<std::uint16_t>(
                    bus.read16((address + 2) & addressMask)));
                return (high << 16) | low;
            }
        }
    }

    void write(std::uint32_t address, Size size, std::uint32_t value)
    {
        checkOperandAddress(address, size, false);
        cyclesSoFar += size == longSize ? 8 : 4;

        switch (size)
        {
            case byteSize:
                bus.write8(address & addressMask, static_cast<std::uint8_t>(value));
                break;
            case wordSize:
                bus.write16(address & addressMask,
                            static_cast<std::uint16_t>(value));
                break;
            default:
                bus.write16(address & addressMask,
                            static_cast<std::uint16_t>(value >> 16));
                bus.write16((address + 2) & addressMask,
                            static_cast<std::uint16_t>(value));
                break;
        }
    }

    // The PC is only ever odd when set from outside: jumps fault before
    // they move it.
    std::uint32_t fetch16()
    {
        checkFetchAddress(registers.pc, cyclesSoFar);
        cyclesSoFar += 4;
        auto value =
            static_cast<std::uint16_t>(bus.read16(registers.pc & addressMask));
        registers.pc += 2;
        return value;
    }

    std::uint32_t fetch32()
    {
        auto high = fetch16();
        return (high << 16) | fetch16();
    }

    void push16(std::uint32_t value)
    {
        registers.a[7] -= 2;
        write(registers.a[7], wordSize, value);
    }

    void push32(std::uint32_t value)
    {
        registers.a[7] -= 4;
        write(registers.a[7], longSize, value);
    }

    std::uint32_t pop32()
    {
        auto value = read(registers.a[7], longSize);
        registers.a[7] += 4;
        return value;
    }

    // An instruction fetch from an odd address. The frame then stacks the
    // fetch address less four, as the single-step vectors have it.
    void checkFetchAddress(std::uint32_t address, int cyclesBefore)
    {
        if ((address & 1) != 0)
            addressError(address, true, true, address - 4, cyclesBefore);
    }

    // The next instruction is fetched from the target as part of this one,
    // so an odd target faults here, before the PC moves. cycles is what the
    // whole instruction would take, two target fetches included.
    void jumpTo(std::uint32_t target, int cycles)
    {
        checkFetchAddress(target, cycles - M68000Tables::targetFetchCycles);
        registers.pc = target;
    }

    // ----------------------------------------------------------- flags

    void setFlag(std::uint16_t mask, bool value)
    {
        if (value)
            registers.sr |= mask;
        else
            registers.sr = static_cast<std::uint16_t>(registers.sr & ~mask);
    }

    bool flag(std::uint16_t mask) const { return registers.flag(mask); }

    void setNZ(std::uint32_t value, Size size)
    {
        setFlag(M68000Flags::negative, (value & msbOf(size)) != 0);
        setFlag(M68000Flags::zero, (value & maskOf(size)) == 0);
    }

    // N and Z from the value, V and C cleared: moves, logic and tests.
    void setLogical(std::uint32_t value, Size size)
    {
        setNZ(value, size);
        setFlag(M68000Flags::overflow, false);
        setFlag(M68000Flags::carry, false);
    }

    void setZeroAndExtend(std::uint32_t result, bool carry, Extend kind)
    {
        if (kind == Extend::extended)
        {
            if (result != 0)
                setFlag(M68000Flags::zero, false);
        }
        else
        {
            setFlag(M68000Flags::zero, result == 0);
        }

        setFlag(M68000Flags::carry, carry);

        if (kind != Extend::compare)
            setFlag(M68000Flags::extend, carry);
    }

    std::uint32_t add(std::uint32_t destination,
                      std::uint32_t source,
                      std::uint32_t extendIn,
                      Size size,
                      Extend kind)
    {
        auto mask = maskOf(size);
        auto msb = msbOf(size);
        destination &= mask;
        source &= mask;
        auto result = (destination + source + extendIn) & mask;

        auto carry =
            ((source & destination) | (~result & (source | destination))) & msb;
        auto overflow = (source ^ result) & (destination ^ result) & msb;

        setFlag(M68000Flags::negative, (result & msb) != 0);
        setFlag(M68000Flags::overflow, overflow != 0);
        setZeroAndExtend(result, carry != 0, kind);
        return result;
    }

    // destination - source - extendIn.
    std::uint32_t subtract(std::uint32_t destination,
                           std::uint32_t source,
                           std::uint32_t extendIn,
                           Size size,
                           Extend kind)
    {
        auto mask = maskOf(size);
        auto msb = msbOf(size);
        destination &= mask;
        source &= mask;
        auto result = (destination - source - extendIn) & mask;

        auto borrow =
            ((source & ~destination) | (result & ~destination) | (source & result))
            & msb;
        auto overflow = (source ^ destination) & (result ^ destination) & msb;

        setFlag(M68000Flags::negative, (result & msb) != 0);
        setFlag(M68000Flags::overflow, overflow != 0);
        setZeroAndExtend(result, borrow != 0, kind);
        return result;
    }

    std::uint32_t compute(Operation operation,
                          std::uint32_t destination,
                          std::uint32_t source,
                          Size size)
    {
        auto logical = [&](std::uint32_t result)
        {
            result &= maskOf(size);
            setLogical(result, size);
            return result;
        };

        switch (operation)
        {
            case Operation::add:
                return add(destination, source, 0, size, Extend::normal);
            case Operation::subtract:
                return subtract(destination, source, 0, size, Extend::normal);
            case Operation::compare:
                return subtract(destination, source, 0, size, Extend::compare);
            case Operation::andOperation:
                return logical(destination & source);
            case Operation::orOperation:
                return logical(destination | source);
            default:
                return logical(destination ^ source);
        }
    }

    // The condition field of Bcc, DBcc and Scc.
    bool condition(int code) const
    {
        auto c = flag(M68000Flags::carry);
        auto v = flag(M68000Flags::overflow);
        auto z = flag(M68000Flags::zero);
        auto n = flag(M68000Flags::negative);

        switch (code)
        {
            case 0x0:
                return true;
            case 0x1:
                return false;
            case 0x2:
                return !c && !z;
            case 0x3:
                return c || z;
            case 0x4:
                return !c;
            case 0x5:
                return c;
            case 0x6:
                return !z;
            case 0x7:
                return z;
            case 0x8:
                return !v;
            case 0x9:
                return v;
            case 0xA:
                return !n;
            case 0xB:
                return n;
            case 0xC:
                return n == v;
            case 0xD:
                return n != v;
            case 0xE:
                return !z && n == v;
            default:
                return z || n != v;
        }
    }

    // --------------------------------------------------- registers

    void setDataRegister(int reg, std::uint32_t value, Size size)
    {
        auto mask = maskOf(size);
        auto& target = registers.d[static_cast<std::size_t>(reg)];
        target = (target & ~mask) | (value & mask);
    }

    std::uint32_t& dataRegister(int reg)
    {
        return registers.d[static_cast<std::size_t>(reg)];
    }

    std::uint32_t& addressRegister(int reg)
    {
        return registers.a[static_cast<std::size_t>(reg)];
    }

    // ------------------------------------------------ effective address

    static Mode decodeMode(int mode, int reg)
    {
        if (mode < 7)
            return static_cast<Mode>(mode);

        if (reg <= 4)
            return static_cast<Mode>(7 + reg);

        return Mode::invalidMode;
    }

    // The mode in an opcode's low six bits.
    static Mode sourceMode(std::uint16_t opcode)
    {
        return decodeMode((opcode >> 3) & 7, opcode & 7);
    }

    static bool accepts(Mode mode, std::uint16_t modes)
    {
        return mode != Mode::invalidMode
               && (modes & M68000Tables::modeBit(mode)) != 0;
    }

    static int operandCycles(Mode mode, Size size)
    {
        auto index = static_cast<std::size_t>(mode);

        if (size == longSize)
            return M68000Tables::longOperandCycles[index];

        return M68000Tables::byteWordOperandCycles[index];
    }

    // (A7)+ and -(A7) move by two for a byte, keeping the stack aligned.
    static std::uint32_t stepFor(int reg, Size size)
    {
        if (size == byteSize && reg == 7)
            return 2;

        return static_cast<std::uint32_t>(size);
    }

    // d8(base, Xn): the brief extension word's index register, sign-extended
    // from a word unless the W/L bit asks for all of it, plus the displacement.
    std::uint32_t indexedAddress(std::uint32_t base)
    {
        cyclesSoFar += 2;
        auto extension = fetch16();
        auto reg = static_cast<int>((extension >> 12) & 7);
        auto index =
            (extension & 0x8000) != 0 ? addressRegister(reg) : dataRegister(reg);

        if ((extension & 0x0800) == 0)
            index = signExtend16(index);

        return base + index + signExtend8(extension);
    }

    Operand resolve(Mode mode, int reg, Size size)
    {
        auto operand = Operand {mode, reg};
        auto& an = addressRegister(reg);

        switch (mode)
        {
            case Mode::indirect:
                operand.address = an;
                break;
            case Mode::postIncrement:
                operand.address = an;
                an += stepFor(reg, size);
                break;
            case Mode::preDecrement:
                cyclesSoFar += 2;
                an -= stepFor(reg, size);
                operand.address = an;
                break;
            case Mode::displacement:
                operand.address = an + signExtend16(fetch16());
                break;
            case Mode::indexed:
                operand.address = indexedAddress(an);
                break;
            case Mode::absoluteShort:
                operand.address = signExtend16(fetch16());
                break;
            case Mode::absoluteLong:
                operand.address = fetch32();
                break;
            case Mode::pcDisplacement:
            {
                auto base = registers.pc;
                operand.address = base + signExtend16(fetch16());
                break;
            }
            case Mode::pcIndexed:
                operand.address = indexedAddress(registers.pc);
                break;
            case Mode::immediate:
                operand.value =
                    size == longSize ? fetch32() : fetch16() & maskOf(size);
                break;
            default:
                break;
        }

        return operand;
    }

    std::uint32_t readOperand(const Operand& operand, Size size)
    {
        switch (operand.mode)
        {
            case Mode::dataRegister:
                return dataRegister(operand.reg) & maskOf(size);
            case Mode::addressRegister:
                return addressRegister(operand.reg) & maskOf(size);
            case Mode::immediate:
                return operand.value;
            default:
                return read(operand.address, size);
        }
    }

    // Address registers are always written whole; the callers that allow
    // them as a destination extend the value first.
    void writeOperand(const Operand& operand, Size size, std::uint32_t value)
    {
        switch (operand.mode)
        {
            case Mode::dataRegister:
                setDataRegister(operand.reg, value, size);
                break;
            case Mode::addressRegister:
                addressRegister(operand.reg) = value;
                break;
            default:
                write(operand.address, size, value);
                break;
        }
    }

    static bool isRegisterOrImmediate(Mode mode)
    {
        return mode == Mode::dataRegister || mode == Mode::addressRegister
               || mode == Mode::immediate;
    }

    // ------------------------------------------------------ decoding

    int execute(std::uint16_t opcode)
    {
        switch (opcode >> 12)
        {
            case 0x0:
                return group0(opcode);
            case 0x1:
            case 0x2:
            case 0x3:
                return move(opcode);
            case 0x4:
                return group4(opcode);
            case 0x5:
                return group5(opcode);
            case 0x6:
                return branch(opcode);
            case 0x7:
                return moveq(opcode);
            case 0x8:
                return group8(opcode);
            case 0x9:
                return addOrSubtract(opcode, Operation::subtract);
            case 0xA:
                return group1(M68000Vectors::lineA);
            case 0xB:
                return groupB(opcode);
            case 0xC:
                return groupC(opcode);
            case 0xD:
                return addOrSubtract(opcode, Operation::add);
            case 0xE:
                return shift(opcode);
            default:
                return group1(M68000Vectors::lineF);
        }
    }

    // Bit operations, MOVEP and the immediate instructions.
    int group0(std::uint16_t opcode)
    {
        if ((opcode & 0x0100) != 0)
        {
            if (((opcode >> 3) & 7) == 1)
                return movep(opcode);

            return bitOperation(opcode, false);
        }

        auto toStatusRegister = (opcode & 0x3F) == 0x3C;

        switch ((opcode >> 9) & 7)
        {
            case 0:
                if (toStatusRegister)
                    return statusRegisterImmediate(opcode); // ORI to CCR/SR
                return immediate(opcode, Operation::orOperation);
            case 1:
                if (toStatusRegister)
                    return statusRegisterImmediate(opcode); // ANDI to CCR/SR
                return immediate(opcode, Operation::andOperation);
            case 2:
                return immediate(opcode, Operation::subtract);
            case 3:
                return immediate(opcode, Operation::add);
            case 4:
                return bitOperation(opcode, true);
            case 5:
                if (toStatusRegister)
                    return statusRegisterImmediate(opcode); // EORI to CCR/SR
                return immediate(opcode, Operation::exclusiveOr);
            case 6:
                return immediate(opcode, Operation::compare);
            default:
                return illegal();
        }
    }

    // ORI, ANDI and EORI to CCR (the byte size) or to SR (the word size,
    // privileged).
    int statusRegisterImmediate(std::uint16_t opcode)
    {
        auto sizeBits = (opcode >> 6) & 3;

        if (sizeBits >= 2)
            return illegal();

        auto isWholeSR = sizeBits == 1;

        if (isWholeSR && !registers.isSupervisor())
            return privilegeViolation();

        auto source = fetch16();
        auto current = static_cast<std::uint32_t>(registers.sr);
        auto result = std::uint32_t {0};

        switch ((opcode >> 9) & 7)
        {
            case 0:
                result = current | source;
                break;
            case 1:
                result = current & source;
                break;
            default:
                result = current ^ source;
                break;
        }

        if (isWholeSR)
            registers.setSR(static_cast<std::uint16_t>(result));
        else
            registers.setCCR(static_cast<std::uint8_t>(result));

        return M68000Tables::statusImmediateCycles;
    }

    int group4(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);
        auto sizeBits = (opcode >> 6) & 3;

        if ((opcode & 0x01C0) == 0x01C0)
            return lea(opcode);

        if ((opcode & 0x01C0) == 0x0180)
            return chk(opcode);

        if ((opcode & 0x0100) != 0)
            return illegal();

        switch ((opcode >> 9) & 7)
        {
            case 0:
                if (sizeBits == 3)
                    return moveFromSR(opcode);
                return singleOperand(opcode, SingleOperation::negx);
            case 1:
                if (sizeBits == 3)
                    return illegal();
                return singleOperand(opcode, SingleOperation::clr);
            case 2:
                if (sizeBits == 3)
                    return moveToStatus(opcode, false);
                return singleOperand(opcode, SingleOperation::neg);
            case 3:
                if (sizeBits == 3)
                    return moveToStatus(opcode, true);
                return singleOperand(opcode, SingleOperation::complement);
            case 4:
                if (sizeBits == 0)
                    return nbcd(opcode);

                if (sizeBits == 1)
                {
                    if (mode == Mode::dataRegister)
                        return swap(opcode);

                    return pea(opcode);
                }

                if (mode == Mode::dataRegister)
                    return ext(opcode);

                return movem(opcode, false);
            case 5:
                if (opcode == 0x4AFC)
                    return illegal(); // ILLEGAL

                if (sizeBits == 3)
                    return tas(opcode);

                return tst(opcode);
            case 6:
                if (sizeBits >= 2)
                    return movem(opcode, true);

                return illegal();
            default:
                if (sizeBits == 1)
                    return miscellaneous(opcode);

                if (sizeBits == 2)
                    return jsr(opcode);

                if (sizeBits == 3)
                    return jmp(opcode);

                return illegal();
        }
    }

    // 4E40-4E7F.
    int miscellaneous(std::uint16_t opcode)
    {
        switch ((opcode >> 3) & 7)
        {
            case 0:
            case 1:
                return group2(M68000Vectors::firstTrap + (opcode & 15),
                              M68000Tables::exceptionCycles); // TRAP
            case 2:
                return link(opcode);
            case 3:
                return unlk(opcode);
            case 4:
            case 5:
                return moveUsp(opcode);
            case 6:
                switch (opcode & 7)
                {
                    case 0:
                        return resetInstruction();
                    case 1:
                        return M68000Tables::nopCycles;
                    case 2:
                        return stop();
                    case 3:
                        return rte();
                    case 5:
                        return rts();
                    case 6:
                        return trapv();
                    case 7:
                        return rtr();
                    default:
                        return illegal();
                }
            default:
                return illegal();
        }
    }

    // ADDQ, SUBQ, Scc and DBcc.
    int group5(std::uint16_t opcode)
    {
        if (((opcode >> 6) & 3) == 3)
        {
            if (((opcode >> 3) & 7) == 1)
                return dbcc(opcode);

            return scc(opcode);
        }

        return quick(opcode);
    }

    // OR, DIVU, DIVS and SBCD.
    int group8(std::uint16_t opcode)
    {
        auto opmode = (opcode >> 6) & 7;

        if (opmode == 3 || opmode == 7)
            return divide(opcode, opmode == 7);

        if ((opcode & 0x01F0) == 0x0100)
            return bcdArithmetic(opcode, true);

        return registerAndOperand(opcode, Operation::orOperation);
    }

    // CMP, CMPA, CMPM and EOR.
    int groupB(std::uint16_t opcode)
    {
        auto opmode = (opcode >> 6) & 7;

        if (opmode == 3 || opmode == 7)
            return addressArithmetic(opcode, Operation::compare);

        if (opmode < 3)
            return registerAndOperand(opcode, Operation::compare);

        if (((opcode >> 3) & 7) == 1)
            return cmpm(opcode);

        return registerAndOperand(opcode, Operation::exclusiveOr);
    }

    // AND, MULU, MULS, ABCD and EXG.
    int groupC(std::uint16_t opcode)
    {
        auto opmode = (opcode >> 6) & 7;

        if (opmode == 3 || opmode == 7)
            return multiply(opcode, opmode == 7);

        if ((opcode & 0x01F0) == 0x0100)
            return bcdArithmetic(opcode, false);

        auto exchange = opcode & 0x01F8;

        if (exchange == 0x0140 || exchange == 0x0148 || exchange == 0x0188)
            return exg(opcode);

        return registerAndOperand(opcode, Operation::andOperation);
    }

    // ADD, ADDA, ADDX or SUB, SUBA, SUBX.
    int addOrSubtract(std::uint16_t opcode, Operation operation)
    {
        auto opmode = (opcode >> 6) & 7;

        if (opmode == 3 || opmode == 7)
            return addressArithmetic(opcode, operation);

        if ((opcode & 0x0130) == 0x0100)
            return extendedArithmetic(opcode, operation == Operation::subtract);

        return registerAndOperand(opcode, operation);
    }

    // ------------------------------------------------- data movement

    int move(std::uint16_t opcode)
    {
        auto size = Size {};

        switch (opcode >> 12)
        {
            case 1:
                size = byteSize;
                break;
            case 3:
                size = wordSize;
                break;
            default:
                size = longSize;
                break;
        }

        auto source = sourceMode(opcode);
        auto destinationReg = (opcode >> 9) & 7;
        auto destination = decodeMode((opcode >> 6) & 7, destinationReg);

        if (!accepts(source, M68000Tables::allModes)
            || (size == byteSize && source == Mode::addressRegister))
            return illegal();

        if (destination == Mode::addressRegister)
        {
            if (size == byteSize)
                return illegal();

            auto value = readOperand(resolve(source, opcode & 7, size), size);
            addressRegister(destinationReg) = signExtend(value, size);
            return M68000Tables::moveCycles + operandCycles(source, size);
        }

        if (!accepts(destination, M68000Tables::dataAlterableModes))
            return illegal();

        auto value = readOperand(resolve(source, opcode & 7, size), size);
        auto target = Operand {destination, destinationReg};

        if (destination != Mode::preDecrement)
            target = resolve(destination, destinationReg, size);

        setLogical(value, size);

        // How the chip orders the write shows in an address error's frame:
        //   - To -(An) it prefetches the next word in place of the
        //     decrement's two cycles, before the write, and a long goes low
        //     word first.
        //   - To (xxx).l from memory, it fetches the address's second word
        //     only after the write.
        //   - To (An)+ it steps An only after the write.
        if (destination == Mode::preDecrement)
        {
            cyclesSoFar += 4;
            prefetchedAhead = 2;
            target.address = decrementLowWordFirst(destinationReg, size, false);
        }

        if (destination == Mode::absoluteLong && !isRegisterOrImmediate(source))
        {
            cyclesSoFar -= 4;
            prefetchedAhead = -2;
        }

        if (destination == Mode::postIncrement)
        {
            auto& an = addressRegister(destinationReg);
            auto step = stepFor(destinationReg, size);
            an -= step;
            writeOperand(target, size, value);
            an += step;
        }
        else
        {
            writeOperand(target, size, value);
        }

        // A destination costs its addressing time without the read; for
        // -(An) that also drops the two cycles the decrement adds to a read.
        auto writeCycles = operandCycles(destination, size);

        if (destination == Mode::preDecrement)
            writeCycles -= 2;

        return M68000Tables::moveCycles + operandCycles(source, size) + writeCycles;
    }

    int moveq(std::uint16_t opcode)
    {
        if ((opcode & 0x0100) != 0)
            return illegal();

        auto value = signExtend8(opcode);
        dataRegister((opcode >> 9) & 7) = value;
        setLogical(value, longSize);
        return M68000Tables::moveqCycles;
    }

    int exg(std::uint16_t opcode)
    {
        auto x = (opcode >> 9) & 7;
        auto y = opcode & 7;

        switch (opcode & 0x01F8)
        {
            case 0x0140:
                std::swap(dataRegister(x), dataRegister(y));
                break;
            case 0x0148:
                std::swap(addressRegister(x), addressRegister(y));
                break;
            default:
                std::swap(dataRegister(x), addressRegister(y));
                break;
        }

        return M68000Tables::exgCycles;
    }

    int swap(std::uint16_t opcode)
    {
        auto& reg = dataRegister(opcode & 7);
        reg = (reg >> 16) | (reg << 16);
        setLogical(reg, longSize);
        return M68000Tables::swapCycles;
    }

    // EXT.W sign-extends a byte to a word, EXT.L a word to a long.
    int ext(std::uint16_t opcode)
    {
        auto reg = opcode & 7;
        auto size = ((opcode >> 6) & 3) == 2 ? wordSize : longSize;
        auto from = size == wordSize ? byteSize : wordSize;
        auto value = signExtend(dataRegister(reg), from);
        setDataRegister(reg, value, size);
        setLogical(value, size);
        return M68000Tables::extCycles;
    }

    // ------------------------------------------------ address movement

    // The address a control mode names, without reading it.
    std::uint32_t controlAddress(Mode mode, int reg)
    {
        return resolve(mode, reg, longSize).address;
    }

    int lea(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::controlModes))
            return illegal();

        addressRegister((opcode >> 9) & 7) = controlAddress(mode, opcode & 7);
        return M68000Tables::leaCycles[static_cast<std::size_t>(mode)];
    }

    int pea(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::controlModes))
            return illegal();

        push32(controlAddress(mode, opcode & 7));
        return M68000Tables::peaCycles[static_cast<std::size_t>(mode)];
    }

    int link(std::uint16_t opcode)
    {
        auto reg = opcode & 7;
        auto displacement = signExtend16(fetch16());

        // SP moves first, so LINK A7 stacks the decremented value.
        registers.a[7] -= 4;
        write(registers.a[7], longSize, addressRegister(reg));
        addressRegister(reg) = registers.a[7];
        registers.a[7] += displacement;
        return M68000Tables::linkCycles;
    }

    int unlk(std::uint16_t opcode)
    {
        auto reg = opcode & 7;
        registers.a[7] = addressRegister(reg);
        addressRegister(reg) = pop32();
        return M68000Tables::unlkCycles;
    }

    // ---------------------------------------------------- arithmetic

    // The <ea>,Dn and Dn,<ea> forms of ADD, SUB, CMP, AND, OR and EOR
    // (opmodes 0-2 and 4-6).
    int registerAndOperand(std::uint16_t opcode, Operation operation)
    {
        auto reg = (opcode >> 9) & 7;
        auto size = sizeField(opcode);
        auto mode = sourceMode(opcode);
        auto toOperand = (opcode & 0x0100) != 0;
        auto isLogical = operation == Operation::andOperation
                         || operation == Operation::orOperation;

        if (!toOperand)
        {
            auto modes =
                isLogical ? M68000Tables::dataModes : M68000Tables::allModes;

            if (!accepts(mode, modes)
                || (size == byteSize && mode == Mode::addressRegister))
                return illegal();

            auto source = readOperand(resolve(mode, opcode & 7, size), size);
            auto result = compute(operation, dataRegister(reg), source, size);

            if (operation != Operation::compare)
                setDataRegister(reg, result, size);

            auto cycles = 4;

            if (size == longSize)
                cycles =
                    operation != Operation::compare && isRegisterOrImmediate(mode)
                        ? 8
                        : 6;

            return cycles + operandCycles(mode, size);
        }

        auto modes = operation == Operation::exclusiveOr
                         ? M68000Tables::dataAlterableModes
                         : M68000Tables::memoryAlterableModes;

        if (!accepts(mode, modes))
            return illegal();

        auto target = resolve(mode, opcode & 7, size);
        auto value = readOperand(target, size);
        writeOperand(
            target, size, compute(operation, value, dataRegister(reg), size));

        if (mode == Mode::dataRegister)
            return size == longSize ? 8 : 4;

        return (size == longSize ? 12 : 8) + operandCycles(mode, size);
    }

    // ADDA, SUBA and CMPA: a word source is sign-extended and the whole
    // address register takes part. ADDA and SUBA leave the flags alone.
    int addressArithmetic(std::uint16_t opcode, Operation operation)
    {
        auto reg = (opcode >> 9) & 7;
        auto size = (opcode & 0x0100) != 0 ? longSize : wordSize;
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::allModes))
            return illegal();

        auto source =
            signExtend(readOperand(resolve(mode, opcode & 7, size), size), size);
        auto& target = addressRegister(reg);
        auto cycles = operandCycles(mode, size);

        switch (operation)
        {
            case Operation::compare:
                subtract(target, source, 0, longSize, Extend::compare);
                return 6 + cycles;
            case Operation::add:
                target += source;
                break;
            default:
                target -= source;
                break;
        }

        if (size == wordSize || isRegisterOrImmediate(mode))
            return 8 + cycles;

        return 6 + cycles;
    }

    // ADDX and SUBX, register to register or -(Ay) to -(Ax).
    int extendedArithmetic(std::uint16_t opcode, bool isSubtract)
    {
        auto size = sizeField(opcode);
        auto sourceReg = opcode & 7;
        auto destinationReg = (opcode >> 9) & 7;
        auto extendIn = flag(M68000Flags::extend) ? 1u : 0u;

        auto operate = [&](std::uint32_t destination, std::uint32_t source)
        {
            if (isSubtract)
                return subtract(
                    destination, source, extendIn, size, Extend::extended);

            return add(destination, source, extendIn, size, Extend::extended);
        };

        if ((opcode & 0x0008) == 0)
        {
            auto result =
                operate(dataRegister(destinationReg), dataRegister(sourceReg));
            setDataRegister(destinationReg, result, size);
            return size == longSize ? 8 : 4;
        }

        // One decrement time covers both operands.
        cyclesSoFar += 2;
        auto source = read(decrementLowWordFirst(sourceReg, size, true), size);
        auto destinationAddress = decrementLowWordFirst(destinationReg, size, true);
        auto destination = read(destinationAddress, size);
        write(destinationAddress, size, operate(destination, source));
        return size == longSize ? 30 : 18;
    }

    // -(An) as ADDX, SUBX and MOVE do it: a long goes low word first, An
    // stepping down a word at a time, so an odd An faults with only the
    // first step taken, at that word's address. Returns the operand's
    // address, without the decrement's cycles.
    std::uint32_t decrementLowWordFirst(int reg, Size size, bool isRead)
    {
        auto& an = addressRegister(reg);

        if (size != longSize)
        {
            an -= stepFor(reg, size);
            return an;
        }

        an -= 2;
        checkOperandAddress(an, wordSize, isRead);
        an -= 2;
        return an;
    }

    int cmpm(std::uint16_t opcode)
    {
        auto size = sizeField(opcode);
        auto source =
            readOperand(resolve(Mode::postIncrement, opcode & 7, size), size);
        auto destination =
            readOperand(resolve(Mode::postIncrement, (opcode >> 9) & 7, size), size);
        subtract(destination, source, 0, size, Extend::compare);
        return size == longSize ? 20 : 12;
    }

    // ORI, ANDI, SUBI, ADDI, EORI and CMPI.
    int immediate(std::uint16_t opcode, Operation operation)
    {
        if (((opcode >> 6) & 3) == 3)
            return illegal();

        auto size = sizeField(opcode);
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataAlterableModes))
            return illegal();

        auto source = size == longSize ? fetch32() : fetch16() & maskOf(size);
        auto target = resolve(mode, opcode & 7, size);
        auto result = compute(operation, readOperand(target, size), source, size);

        if (operation != Operation::compare)
            writeOperand(target, size, result);

        if (mode == Mode::dataRegister)
        {
            if (size != longSize)
                return 8;

            return operation == Operation::compare ? 14 : 16;
        }

        if (operation == Operation::compare)
            return (size == longSize ? 12 : 8) + operandCycles(mode, size);

        return (size == longSize ? 20 : 12) + operandCycles(mode, size);
    }

    // ADDQ and SUBQ: data 1-8, with 0 meaning 8. To an address register the
    // whole register changes and the flags do not.
    int quick(std::uint16_t opcode)
    {
        auto size = sizeField(opcode);
        auto mode = sourceMode(opcode);
        auto data = static_cast<std::uint32_t>((opcode >> 9) & 7);
        auto isSubtract = (opcode & 0x0100) != 0;

        if (data == 0)
            data = 8;

        if (!accepts(mode, M68000Tables::alterableModes))
            return illegal();

        if (mode == Mode::addressRegister)
        {
            if (size == byteSize)
                return illegal();

            auto& target = addressRegister(opcode & 7);
            target = isSubtract ? target - data : target + data;

            // The User's Manual lists 8 for both sizes; the single-step
            // vectors, derived from the chip's microcode, have 6 for a long.
            return size == longSize ? 6 : 8;
        }

        auto target = resolve(mode, opcode & 7, size);
        auto value = readOperand(target, size);
        auto operation = isSubtract ? Operation::subtract : Operation::add;
        writeOperand(target, size, compute(operation, value, data, size));

        if (mode == Mode::dataRegister)
            return size == longSize ? 8 : 4;

        return (size == longSize ? 12 : 8) + operandCycles(mode, size);
    }

    enum class SingleOperation
    {
        negx,
        clr,
        neg,
        complement
    };

    // NEGX, CLR, NEG and NOT.
    int singleOperand(std::uint16_t opcode, SingleOperation operation)
    {
        auto size = sizeField(opcode);
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataAlterableModes))
            return illegal();

        auto target = resolve(mode, opcode & 7, size);
        auto value = readOperand(target, size);
        auto result = std::uint32_t {0};

        switch (operation)
        {
            case SingleOperation::negx:
                result = subtract(0,
                                  value,
                                  flag(M68000Flags::extend) ? 1u : 0u,
                                  size,
                                  Extend::extended);
                break;
            case SingleOperation::clr:
                setLogical(0, size);
                break;
            case SingleOperation::neg:
                result = subtract(0, value, 0, size, Extend::normal);
                break;
            case SingleOperation::complement:
                result = ~value & maskOf(size);
                setLogical(result, size);
                break;
        }

        writeOperand(target, size, result);

        if (mode == Mode::dataRegister)
            return size == longSize ? 6 : 4;

        return (size == longSize ? 12 : 8) + operandCycles(mode, size);
    }

    int tst(std::uint16_t opcode)
    {
        auto size = sizeField(opcode);
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataAlterableModes))
            return illegal();

        setLogical(readOperand(resolve(mode, opcode & 7, size), size), size);
        return 4 + operandCycles(mode, size);
    }

    // ------------------------------------------------- bit operations

    // BTST, BCHG, BCLR and BSET, with the bit number in a data register or
    // (static) an extension word. A data register operand is a long, its bit
    // number taken modulo 32; a memory operand is a byte, modulo 8.
    int bitOperation(std::uint16_t opcode, bool isStatic)
    {
        auto kind = (opcode >> 6) & 3;
        auto mode = sourceMode(opcode);
        auto isTest = kind == 0;

        auto modes = M68000Tables::dataAlterableModes;

        // BTST alone may read its operand from the program; a static BTST
        // has no room for an immediate operand after its bit number.
        if (isTest)
            modes = static_cast<std::uint16_t>(
                isStatic ? M68000Tables::dataModes
                               & ~M68000Tables::modeBit(Mode::immediate)
                         : M68000Tables::dataModes);

        if (!accepts(mode, modes))
            return illegal();

        auto bitNumber =
            isStatic ? fetch16() & 0xFF : dataRegister((opcode >> 9) & 7);
        auto apply = [&](std::uint32_t value, std::uint32_t mask)
        {
            setFlag(M68000Flags::zero, (value & mask) == 0);

            switch (kind)
            {
                case 1:
                    return value ^ mask;
                case 2:
                    return value & ~mask;
                case 3:
                    return value | mask;
                default:
                    return value;
            }
        };

        if (mode == Mode::dataRegister)
        {
            auto bit = bitNumber & 31;
            auto& target = dataRegister(opcode & 7);
            target = apply(target, 1u << bit);

            // Changing a bit in the upper word takes two cycles more.
            auto upper = bit >= 16 ? 2 : 0;
            auto base = isStatic ? 4 : 0;

            switch (kind)
            {
                case 0:
                    return base + 6;
                case 2:
                    return base + 8 + upper;
                default:
                    return base + 6 + upper;
            }
        }

        auto target = resolve(mode, opcode & 7, byteSize);
        auto value = readOperand(target, byteSize);
        auto result = apply(value, 1u << (bitNumber & 7));

        if (!isTest)
            writeOperand(target, byteSize, result);

        // BTST Dn,#data tests the immediate byte like a register: the
        // register count plus the extension word.
        if (mode == Mode::immediate)
            return 10;

        auto base = (isTest ? 4 : 8) + (isStatic ? 4 : 0);
        return base + operandCycles(mode, byteSize);
    }

    // ---------------------------------------------- shifts and rotates

    enum ShiftType
    {
        arithmeticShift,
        logicalShift,
        rotateExtended,
        rotate
    };

    std::uint32_t
        shiftValue(int type, bool left, std::uint32_t value, int count, Size size)
    {
        auto msb = msbOf(size);
        auto mask = maskOf(size);
        auto extend = flag(M68000Flags::extend);
        auto carry = false;
        auto msbChanged = false;
        value &= mask;

        for (auto i = 0; i < count; ++i)
        {
            auto out = left ? (value & msb) != 0 : (value & 1) != 0;

            if (left)
            {
                auto shifted = (value << 1) & mask;

                if (type == rotateExtended)
                    shifted |= extend ? 1u : 0u;
                else if (type == rotate)
                    shifted |= out ? 1u : 0u;

                msbChanged = msbChanged || ((shifted & msb) != 0) != out;
                value = shifted;
            }
            else
            {
                auto shifted = value >> 1;

                if (type == arithmeticShift)
                    shifted |= value & msb;
                else if (type == rotateExtended)
                    shifted |= extend ? msb : 0;
                else if (type == rotate)
                    shifted |= out ? msb : 0;

                value = shifted;
            }

            carry = out;

            if (type == rotateExtended)
                extend = out;
        }

        setNZ(value, size);
        setFlag(M68000Flags::overflow,
                type == arithmeticShift && left && msbChanged);

        if (type == rotateExtended)
        {
            setFlag(M68000Flags::carry, extend);
            setFlag(M68000Flags::extend, extend);
        }
        else
        {
            setFlag(M68000Flags::carry, carry);

            if (count > 0 && type != rotate)
                setFlag(M68000Flags::extend, carry);
        }

        return value;
    }

    int shift(std::uint16_t opcode)
    {
        auto left = (opcode & 0x0100) != 0;

        if (((opcode >> 6) & 3) == 3)
        {
            // Memory: one word, shifted by one.
            auto mode = sourceMode(opcode);

            if ((opcode & 0x0800) != 0
                || !accepts(mode, M68000Tables::memoryAlterableModes))
                return illegal();

            auto target = resolve(mode, opcode & 7, wordSize);
            auto value = readOperand(target, wordSize);
            auto type = (opcode >> 9) & 3;
            writeOperand(
                target, wordSize, shiftValue(type, left, value, 1, wordSize));
            return 8 + operandCycles(mode, wordSize);
        }

        auto size = sizeField(opcode);
        auto reg = opcode & 7;
        auto countField = (opcode >> 9) & 7;
        auto count = 0;

        if ((opcode & 0x0020) != 0)
            count = static_cast<int>(dataRegister(countField) & 63);
        else
            count = countField == 0 ? 8 : countField;

        auto type = (opcode >> 3) & 3;
        auto result = shiftValue(type, left, dataRegister(reg), count, size);
        setDataRegister(reg, result, size);
        return (size == longSize ? 8 : 6) + 2 * count;
    }

    // ------------------------------------------------ program control

    // Bcc, BRA and BSR: an 8-bit displacement, or a 16-bit one in an
    // extension word when that is zero, from the address after the opcode.
    int branch(std::uint16_t opcode)
    {
        auto base = registers.pc;
        auto displacement = signExtend8(opcode);
        auto isWord = displacement == 0;

        if (isWord)
            displacement = signExtend16(fetch16());

        auto code = (opcode >> 8) & 0xF;

        if (code == 1)
        {
            push32(registers.pc);
            jumpTo(base + displacement, M68000Tables::bsrCycles);
            return M68000Tables::bsrCycles;
        }

        if (condition(code))
        {
            jumpTo(base + displacement, M68000Tables::branchTakenCycles);
            return M68000Tables::branchTakenCycles;
        }

        return isWord ? M68000Tables::branchWordNotTakenCycles
                      : M68000Tables::branchByteNotTakenCycles;
    }

    // Decrement and branch until the condition holds or the low word of Dn
    // runs out at -1.
    int dbcc(std::uint16_t opcode)
    {
        auto base = registers.pc;
        auto displacement = signExtend16(fetch16());

        if (condition((opcode >> 8) & 0xF))
            return M68000Tables::dbccConditionTrueCycles;

        auto reg = opcode & 7;
        auto counter = (dataRegister(reg) - 1) & 0xFFFF;
        setDataRegister(reg, counter, wordSize);

        if (counter == 0xFFFF)
            return M68000Tables::dbccExpiredCycles;

        jumpTo(base + displacement, M68000Tables::dbccBranchCycles);
        return M68000Tables::dbccBranchCycles;
    }

    int scc(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataAlterableModes))
            return illegal();

        auto isTrue = condition((opcode >> 8) & 0xF);
        auto target = resolve(mode, opcode & 7, byteSize);
        readOperand(target, byteSize);
        writeOperand(target, byteSize, isTrue ? 0xFF : 0);

        if (mode == Mode::dataRegister)
            return isTrue ? 6 : 4;

        return 8 + operandCycles(mode, byteSize);
    }

    int jmp(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::controlModes))
            return illegal();

        auto cycles = M68000Tables::jmpCycles[static_cast<std::size_t>(mode)];
        jumpTo(controlAddress(mode, opcode & 7), cycles);
        return cycles;
    }

    // The chip fetches from the target before it stacks the return
    // address, so an odd target faults with nothing pushed.
    int jsr(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::controlModes))
            return illegal();

        auto index = static_cast<std::size_t>(mode);
        auto target = controlAddress(mode, opcode & 7);
        checkFetchAddress(target,
                          M68000Tables::jmpCycles[index]
                              - M68000Tables::targetFetchCycles);
        push32(registers.pc);
        registers.pc = target;
        return M68000Tables::jsrCycles[index];
    }

    int rts()
    {
        jumpTo(pop32(), M68000Tables::rtsCycles);
        return M68000Tables::rtsCycles;
    }

    // RTE (whole SR, privileged) and RTR (CCR only): the status word, then
    // the PC, from the stack.
    int rte()
    {
        if (!registers.isSupervisor())
            return privilegeViolation();

        auto sr = read(registers.a[7], wordSize);
        auto pc = read(registers.a[7] + 2, longSize);
        registers.a[7] += 6;
        registers.setSR(static_cast<std::uint16_t>(sr));
        jumpTo(pc, M68000Tables::rteCycles);
        return M68000Tables::rteCycles;
    }

    int rtr()
    {
        auto ccr = read(registers.a[7], wordSize);
        auto pc = read(registers.a[7] + 2, longSize);
        registers.a[7] += 6;
        registers.setCCR(static_cast<std::uint8_t>(ccr));
        jumpTo(pc, M68000Tables::rtrCycles);
        return M68000Tables::rtrCycles;
    }

    int trapv()
    {
        if (!flag(M68000Flags::overflow))
            return M68000Tables::trapvNotTakenCycles;

        return group2(M68000Vectors::trapv, M68000Tables::exceptionCycles);
    }

    // ------------------------------------------------- system control

    // Loads SR from the extension word and waits for an interrupt.
    int stop()
    {
        if (!registers.isSupervisor())
            return privilegeViolation();

        registers.setSR(static_cast<std::uint16_t>(fetch16()));
        stopped = true;
        return M68000Tables::stopCycles;
    }

    int resetInstruction()
    {
        if (!registers.isSupervisor())
            return privilegeViolation();

        if constexpr (M68000ResettingBus<Bus>)
            bus.resetDevices();

        return M68000Tables::resetInstructionCycles;
    }

    // MOVE An,USP and MOVE USP,An.
    int moveUsp(std::uint16_t opcode)
    {
        if (!registers.isSupervisor())
            return privilegeViolation();

        auto reg = opcode & 7;

        if ((opcode & 0x0008) != 0)
            addressRegister(reg) = registers.usp();
        else
            registers.setUsp(addressRegister(reg));

        return M68000Tables::moveUspCycles;
    }

    // Not privileged on the 68000. Like CLR, it reads before it writes.
    int moveFromSR(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataAlterableModes))
            return illegal();

        auto target = resolve(mode, opcode & 7, wordSize);
        readOperand(target, wordSize);
        writeOperand(target, wordSize, registers.sr);

        if (mode == Mode::dataRegister)
            return 6;

        return 8 + operandCycles(mode, wordSize);
    }

    // MOVE <ea>,CCR takes the low byte of a word; MOVE <ea>,SR is
    // privileged.
    int moveToStatus(std::uint16_t opcode, bool isWholeSR)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataModes))
            return illegal();

        if (isWholeSR && !registers.isSupervisor())
            return privilegeViolation();

        auto value = readOperand(resolve(mode, opcode & 7, wordSize), wordSize);

        if (isWholeSR)
            registers.setSR(static_cast<std::uint16_t>(value));
        else
            registers.setCCR(static_cast<std::uint8_t>(value));

        return M68000Tables::moveToStatusCycles + operandCycles(mode, wordSize);
    }

    // CHK <ea>,Dn: traps when the low word of Dn, signed, is below zero
    // (N set) or above the bound (N clear).
    int chk(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataModes))
            return illegal();

        auto bound = static_cast<std::int16_t>(
            readOperand(resolve(mode, opcode & 7, wordSize), wordSize));
        auto value = static_cast<std::int16_t>(dataRegister((opcode >> 9) & 7));
        auto addressing = operandCycles(mode, wordSize);

        setFlag(M68000Flags::zero, false);
        setFlag(M68000Flags::overflow, false);
        setFlag(M68000Flags::carry, false);

        if (value >= 0 && value <= bound)
            return M68000Tables::chkCycles + addressing;

        // The chip compares with the bound first, so above it (even when
        // below zero, with a negative bound) traps two cycles sooner.
        setFlag(M68000Flags::negative, value < 0);
        auto cycles = M68000Tables::chkTrapCycles + addressing;
        return group2(M68000Vectors::chk, value > bound ? cycles - 2 : cycles);
    }

    // Test and set: the flags from the byte, then bit 7 set, in one
    // read-modify-write.
    int tas(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataAlterableModes))
            return illegal();

        auto target = resolve(mode, opcode & 7, byteSize);
        auto value = readOperand(target, byteSize);
        setLogical(value, byteSize);
        writeOperand(target, byteSize, value | 0x80);

        if (mode == Mode::dataRegister)
            return 4;

        return 10 + operandCycles(mode, byteSize);
    }

    // ------------------------------------------- multiply and divide

    // MULU and MULS: 16 x 16 to 32 bits. The time grows by two cycles for
    // each 1 bit of an unsigned source, or each change between adjacent
    // bits of a signed one (with a 0 below bit 0).
    int multiply(std::uint16_t opcode, bool isSigned)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataModes))
            return illegal();

        auto source = readOperand(resolve(mode, opcode & 7, wordSize), wordSize);
        auto& target = dataRegister((opcode >> 9) & 7);
        auto result = std::uint32_t {0};
        auto bits = 0;

        if (isSigned)
        {
            result = static_cast<std::uint32_t>(
                static_cast<std::int32_t>(static_cast<std::int16_t>(source))
                * static_cast<std::int32_t>(static_cast<std::int16_t>(target)));
            bits = std::popcount((source ^ (source << 1)) & 0xFFFF);
        }
        else
        {
            result = source * (target & 0xFFFF);
            bits = std::popcount(source);
        }

        target = result;
        setLogical(result, longSize);
        return M68000Tables::multiplyCycles + 2 * bits
               + operandCycles(mode, wordSize);
    }

    // DIVU and DIVS: 32 / 16 bits, the quotient in the low word and the
    // remainder (with the dividend's sign) in the high one. A quotient that
    // does not fit sets V and leaves Dn alone.
    int divide(std::uint16_t opcode, bool isSigned)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataModes))
            return illegal();

        auto divisor = readOperand(resolve(mode, opcode & 7, wordSize), wordSize);
        auto& target = dataRegister((opcode >> 9) & 7);
        auto addressing = operandCycles(mode, wordSize);

        setFlag(M68000Flags::carry, false);

        // The manual leaves N, Z and V undefined here; the chip clears them.
        if (divisor == 0)
        {
            setFlag(M68000Flags::negative, false);
            setFlag(M68000Flags::zero, false);
            setFlag(M68000Flags::overflow, false);
            return group2(M68000Vectors::zeroDivide,
                          M68000Tables::zeroDivideCycles + addressing);
        }

        auto result = isSigned ? divideSigned(target, divisor)
                               : divideUnsigned(target, divisor);

        if (result.isOverflow)
        {
            setFlag(M68000Flags::overflow, true);
            return result.cycles + addressing;
        }

        target = (result.remainder << 16) | (result.quotient & 0xFFFF);
        setNZ(result.quotient, wordSize);
        setFlag(M68000Flags::overflow, false);
        return result.cycles + addressing;
    }

    struct Division
    {
        std::uint32_t quotient = 0;
        std::uint32_t remainder = 0;
        bool isOverflow = false;
        int cycles = 0;
    };

    // The chip divides by shift and subtract, one quotient bit at a time,
    // and its time depends on the path each bit takes. Overflow shows
    // before the loop starts, from the dividend's high word alone.
    static Division divideUnsigned(std::uint32_t dividend, std::uint32_t divisor)
    {
        auto division = Division {};

        if ((dividend >> 16) >= divisor)
        {
            division.isOverflow = true;
            division.cycles = 10;
            return division;
        }

        division.quotient = dividend / divisor;
        division.remainder = dividend % divisor;
        division.cycles = unsignedDivisionCycles(dividend, divisor);
        return division;
    }

    // 76 cycles, then for each of the first 15 quotient bits: none more when
    // the partial remainder had its top bit set, 2 when the subtraction
    // went ahead, 4 when it was skipped.
    static int unsignedDivisionCycles(std::uint32_t remainder, std::uint32_t divisor)
    {
        auto cycles = 76;
        auto shiftedDivisor = divisor << 16;

        for (auto i = 0; i < 15; ++i)
        {
            auto wasTopBitSet = (remainder & 0x80000000) != 0;
            remainder <<= 1;

            if (wasTopBitSet)
            {
                remainder -= shiftedDivisor;
            }
            else if (remainder >= shiftedDivisor)
            {
                remainder -= shiftedDivisor;
                cycles += 2;
            }
            else
            {
                cycles += 4;
            }
        }

        return cycles;
    }

    // DIVS divides the magnitudes, then fixes the signs. Its time depends on
    // the signs and on the zero bits among the magnitude quotient's bits
    // 15-1. Overflow shows before the division whenever the magnitude
    // quotient needs 16 bits, so -32768 overflows too.
    static Division divideSigned(std::uint32_t dividend, std::uint32_t divisor)
    {
        auto division = Division {};
        auto signedDividend =
            static_cast<std::int64_t>(static_cast<std::int32_t>(dividend));
        auto signedDivisor =
            static_cast<std::int64_t>(static_cast<std::int16_t>(divisor));
        auto dividendMagnitude = static_cast<std::uint32_t>(
            signedDividend < 0 ? -signedDividend : signedDividend);
        auto divisorMagnitude = static_cast<std::uint32_t>(
            signedDivisor < 0 ? -signedDivisor : signedDivisor);

        auto cycles = signedDividend < 0 ? 14 : 12;

        if ((dividendMagnitude >> 15) >= divisorMagnitude)
        {
            division.isOverflow = true;
            division.cycles = cycles + 4;
            return division;
        }

        cycles += 110;

        if (signedDivisor >= 0)
            cycles += signedDividend < 0 ? 2 : -2;

        auto magnitudeQuotient = dividendMagnitude / divisorMagnitude;

        for (auto bit = 15; bit >= 1; --bit)
            if ((magnitudeQuotient & (1u << bit)) == 0)
                cycles += 2;

        division.cycles = cycles;
        division.quotient =
            static_cast<std::uint32_t>(signedDividend / signedDivisor) & 0xFFFF;
        division.remainder =
            static_cast<std::uint32_t>(signedDividend % signedDivisor) & 0xFFFF;
        return division;
    }

    // ------------------------------------------------------------- BCD

    // destination + source + X in packed BCD, as the chip computes it: the
    // binary sum, then 6 added to each digit that carried or is over 9.
    // N, and V (bit 7 set by the correction alone), come from the result,
    // and only matter for invalid BCD.
    std::uint32_t bcdAdd(std::uint32_t destination, std::uint32_t source)
    {
        destination &= 0xFF;
        source &= 0xFF;
        auto extendIn = flag(M68000Flags::extend) ? 1u : 0u;
        auto binary = destination + source + extendIn;
        auto lowCarry = (destination & 0xF) + (source & 0xF) + extendIn > 0xF;
        auto correction = 0u;

        if (lowCarry || (binary & 0xF) > 9)
            correction += 0x06;

        if (binary > 0x99)
            correction += 0x60;

        auto result = binary + correction;
        auto carry = correction >= 0x60;
        setBcdFlags(result, carry, (~binary & result & 0x80) != 0);
        return result & 0xFF;
    }

    // destination - source - X in packed BCD: the binary difference, then 6
    // taken from each digit that borrowed.
    std::uint32_t bcdSubtract(std::uint32_t destination, std::uint32_t source)
    {
        destination &= 0xFF;
        source &= 0xFF;
        auto extendIn = flag(M68000Flags::extend) ? 1u : 0u;
        auto binary = destination - source - extendIn;
        auto lowBorrow = (destination & 0xF) < (source & 0xF) + extendIn;
        auto borrow = destination < source + extendIn;
        auto correction = (lowBorrow ? 0x06u : 0u) + (borrow ? 0x60u : 0u);

        auto result = binary - correction;
        auto carry = borrow || (~binary & result & 0x80) != 0;
        setBcdFlags(result, carry, (binary & ~result & 0x80) != 0);
        return result & 0xFF;
    }

    // Z only ever clears, as for ADDX.
    void setBcdFlags(std::uint32_t result, bool carry, bool overflow)
    {
        setFlag(M68000Flags::carry, carry);
        setFlag(M68000Flags::extend, carry);
        setFlag(M68000Flags::overflow, overflow);
        setFlag(M68000Flags::negative, (result & 0x80) != 0);

        if ((result & 0xFF) != 0)
            setFlag(M68000Flags::zero, false);
    }

    // ABCD and SBCD, register to register or -(Ay) to -(Ax).
    int bcdArithmetic(std::uint16_t opcode, bool isSubtract)
    {
        auto sourceReg = opcode & 7;
        auto destinationReg = (opcode >> 9) & 7;

        auto operate = [&](std::uint32_t destination, std::uint32_t source)
        {
            return isSubtract ? bcdSubtract(destination, source)
                              : bcdAdd(destination, source);
        };

        if ((opcode & 0x0008) == 0)
        {
            setDataRegister(
                destinationReg,
                operate(dataRegister(destinationReg), dataRegister(sourceReg)),
                byteSize);
            return M68000Tables::bcdRegisterCycles;
        }

        auto source =
            readOperand(resolve(Mode::preDecrement, sourceReg, byteSize), byteSize);
        auto target = resolve(Mode::preDecrement, destinationReg, byteSize);
        auto destination = readOperand(target, byteSize);
        writeOperand(target, byteSize, operate(destination, source));
        return M68000Tables::bcdMemoryCycles;
    }

    int nbcd(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (!accepts(mode, M68000Tables::dataAlterableModes))
            return illegal();

        auto target = resolve(mode, opcode & 7, byteSize);
        auto value = readOperand(target, byteSize);
        writeOperand(target, byteSize, bcdSubtract(0, value));

        if (mode == Mode::dataRegister)
            return 6;

        return 8 + operandCycles(mode, byteSize);
    }

    // ------------------------------------------------ multiple moves

    // The register MOVEM's mask bit names, 0-7 for D0-D7 and 8-15 for
    // A0-A7, with mask bit 0 first.
    std::uint32_t& movemRegister(int index)
    {
        return index < 8 ? dataRegister(index) : addressRegister(index - 8);
    }

    // MOVEM: the mask word, then the registers it names from D0 up to A7, at
    // rising addresses. To -(An) the mask runs the other way (bit 0 is A7)
    // and the registers are stored from A7 down to D0, at falling
    // addresses; An itself is stored as it was before the instruction.
    // Words loaded into registers are sign-extended.
    int movem(std::uint16_t opcode, bool toRegisters)
    {
        auto size = (opcode & 0x0040) != 0 ? longSize : wordSize;
        auto mode = sourceMode(opcode);
        auto reg = opcode & 7;
        auto& table = toRegisters ? M68000Tables::movemToRegistersCycles
                                  : M68000Tables::movemToMemoryCycles;

        if (mode == Mode::invalidMode || table[static_cast<std::size_t>(mode)] == 0)
            return illegal();

        auto mask = fetch16();
        auto perRegister = size == longSize ? 8 : 4;
        auto cycles = table[static_cast<std::size_t>(mode)]
                      + perRegister * std::popcount(mask);

        if (mode == Mode::preDecrement)
        {
            auto original = addressRegister(reg);
            auto address = original;

            for (auto bit = 0; bit < 16; ++bit)
            {
                if ((mask & (1u << bit)) == 0)
                    continue;

                auto index = 15 - bit;
                auto value = index == reg + 8 ? original : movemRegister(index);
                address -= static_cast<std::uint32_t>(size);

                // A long goes low word first, so an odd An faults at An - 2.
                if (size == longSize)
                {
                    write(address + 2, wordSize, value);
                    write(address, wordSize, value >> 16);
                }
                else
                {
                    write(address, size, value);
                }
            }

            addressRegister(reg) = address;
            return cycles;
        }

        auto address = mode == Mode::postIncrement ? addressRegister(reg)
                                                   : controlAddress(mode, reg);

        // From (An)+ the chip has already stepped An by a word when the
        // first read faults on an odd An; done, An ends past the last one.
        if (mode == Mode::postIncrement)
            addressRegister(reg) = address + 2;

        for (auto index = 0; index < 16; ++index)
        {
            if ((mask & (1u << index)) == 0)
                continue;

            if (toRegisters)
                movemRegister(index) = signExtend(read(address, size), size);
            else
                write(address, size, movemRegister(index));

            address += static_cast<std::uint32_t>(size);
        }

        if (toRegisters)
        {
            read(address, wordSize);

            if (mode == Mode::postIncrement)
                addressRegister(reg) = address;
        }

        return cycles;
    }

    // MOVEP: a word or long between Dn and alternate bytes of memory from
    // d16(An), the high byte first, for 8-bit devices on one half of the bus.
    int movep(std::uint16_t opcode)
    {
        auto dataReg = (opcode >> 9) & 7;
        auto address = addressRegister(opcode & 7) + signExtend16(fetch16());
        auto isLong = (opcode & 0x0040) != 0;
        auto bytes = isLong ? 4 : 2;
        auto& value = dataRegister(dataReg);

        if ((opcode & 0x0080) != 0)
        {
            for (auto i = bytes - 1; i >= 0; --i)
            {
                write(address, byteSize, value >> (8 * i));
                address += 2;
            }
        }
        else
        {
            auto loaded = std::uint32_t {0};

            for (auto i = 0; i < bytes; ++i)
            {
                loaded = (loaded << 8) | read(address, byteSize);
                address += 2;
            }

            setDataRegister(dataReg, loaded, isLong ? longSize : wordSize);
        }

        return isLong ? M68000Tables::movepLongCycles
                      : M68000Tables::movepWordCycles;
    }

    Bus& bus;

    // IR: the opcode running, for the address error frame.
    std::uint16_t instructionRegister = 0;

    // Cycles used so far in the instruction, by the faulting access's
    // reckoning: four per bus word after the opcode and two for each
    // pre-decrement or index calculation.
    int cyclesSoFar = 0;

    // How many bytes the chip's prefetch has run ahead of (or behind) this
    // core's PC.
    int prefetchedAhead = 0;

    bool tookGroup1 = false;
    AddressError pendingAddressError;
};
} // namespace Emulate::CPU
