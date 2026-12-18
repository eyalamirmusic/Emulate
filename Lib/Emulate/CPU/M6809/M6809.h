#pragma once

#include "M6809Bus.h"
#include "M6809Registers.h"
#include "M6809Tables.h"

#include <cstdint>

namespace Emulate::CPU
{
// A Motorola MC6809, instruction-accurate with datasheet cycle counts,
// indexed-mode extra cycles included.
//
// Interrupts: IRQ and FIRQ are level-sensitive and sampled at instruction
// boundaries; NMI is edge-triggered, latched on a rising edge, and ignored
// from reset until the program first loads S (LDS, LEAS, TFR/EXG to S or
// PULU S). Priority is NMI, then FIRQ, then IRQ. CWAI stacks the entire state
// and waits; SYNC waits for any line, masked or not, and carries on with the
// next instruction when the line that woke it is masked.
//
// Mixed-size TFR and EXG follow the behaviour measured on real chips: an
// 8-bit source reads as $FF in the high byte, a 16-bit value written to an
// 8-bit register keeps its low byte, and the undefined register codes read
// as $FF/$FFFF and ignore writes.
//
// Dead bus cycles are counted but not performed, so a read-sensitive device
// never sees the datasheet's dummy accesses.
template <M6809Bus Bus>
class M6809
{
public:
    explicit M6809(Bus& busToUse)
        : bus(busToUse)
    {
    }

    // RESET: DP cleared, FIRQ and IRQ masked, NMI disarmed, any wait ended,
    // and PC loaded from the reset vector. Other registers keep their values.
    void reset()
    {
        registers.dp = 0;
        registers.cc |= M6809Flags::irqMask | M6809Flags::firqMask;
        registers.nmiArmed = false;
        registers.nmiPending = false;
        registers.waitingForInterrupt = false;
        registers.synchronizing = false;
        registers.stopped = false;
        registers.pc = read16(M6809Vectors::reset);
    }

    void setIrqLine(bool asserted) { registers.irqLine = asserted; }
    void setFirqLine(bool asserted) { registers.firqLine = asserted; }

    // A rising edge is latched for the next instruction boundary, if armed.
    void setNmiLine(bool asserted)
    {
        if (asserted && !registers.nmiLine && registers.nmiArmed)
            registers.nmiPending = true;

        registers.nmiLine = asserted;
    }

    // In CWAI or SYNC with nothing to end the wait, or stopped for good.
    bool isWaiting() const
    {
        if (registers.stopped)
            return true;

        if (registers.waitingForInterrupt)
            return interruptToTake() == Interrupt::none;

        if (registers.synchronizing)
            return !anyInterruptLine();

        return false;
    }

    // Runs one instruction, or takes a pending interrupt, and returns the
    // cycles it took. While waiting it idles for one cycle.
    int step()
    {
        if (registers.stopped)
            return M6809Tables::idleCycles;

        if (registers.synchronizing)
            return stepSynchronizing();

        if (registers.waitingForInterrupt)
            return stepWaitingForInterrupt();

        if (auto pending = interruptToTake(); pending != Interrupt::none)
            return takeInterrupt(pending);

        return execute(fetch8());
    }

    // Runs whole instructions until at least cycleBudget cycles are used and
    // returns the count, which can overshoot by part of one instruction. A
    // waiting CPU uses up the rest of the budget.
    int run(int cycleBudget)
    {
        auto used = 0;

        while (used < cycleBudget)
        {
            if (isWaiting())
                return cycleBudget;

            used += step();
        }

        return used;
    }

    M6809Registers registers;

private:
    enum class Interrupt
    {
        none,
        nmi,
        firq,
        irq
    };

    // Register codes in TFR/EXG postbytes.
    enum TransferRegister
    {
        transferD = 0x0,
        transferX = 0x1,
        transferY = 0x2,
        transferU = 0x3,
        transferS = 0x4,
        transferPC = 0x5,
        transferA = 0x8,
        transferB = 0x9,
        transferCC = 0xA,
        transferDP = 0xB
    };

    // Addressing mode bits 4-5 of the opcodes from 0x80 up.
    enum Mode
    {
        immediate,
        direct,
        indexed,
        extended
    };

    // ---------------------------------------------------------------- bus

    std::uint8_t read8(std::uint16_t address)
    {
        return static_cast<std::uint8_t>(bus.read8(address));
    }

    void write8(std::uint16_t address, std::uint8_t value)
    {
        bus.write8(address, value);
    }

    std::uint16_t read16(std::uint16_t address)
    {
        auto high = read8(address);
        auto low = read8(static_cast<std::uint16_t>(address + 1));
        return static_cast<std::uint16_t>((high << 8) | low);
    }

    void write16(std::uint16_t address, std::uint16_t value)
    {
        write8(address, static_cast<std::uint8_t>(value >> 8));
        write8(static_cast<std::uint16_t>(address + 1),
               static_cast<std::uint8_t>(value));
    }

    std::uint8_t fetch8() { return read8(registers.pc++); }

    std::uint16_t fetch16()
    {
        auto value = read16(registers.pc);
        registers.pc = static_cast<std::uint16_t>(registers.pc + 2);
        return value;
    }

    void push8(std::uint16_t& stack, std::uint8_t value)
    {
        --stack;
        write8(stack, value);
    }

    void push16(std::uint16_t& stack, std::uint16_t value)
    {
        push8(stack, static_cast<std::uint8_t>(value));
        push8(stack, static_cast<std::uint8_t>(value >> 8));
    }

    std::uint8_t pull8(std::uint16_t& stack) { return read8(stack++); }

    std::uint16_t pull16(std::uint16_t& stack)
    {
        auto high = pull8(stack);
        auto low = pull8(stack);
        return static_cast<std::uint16_t>((high << 8) | low);
    }

    // ---------------------------------------------------------- registers

    // Every load of S, not the stack's own pushes and pulls, arms NMI.
    void loadS(std::uint16_t value)
    {
        registers.s = value;
        registers.nmiArmed = true;
    }

    std::uint16_t& indexRegister(int code)
    {
        switch (code & 3)
        {
            case 0:
                return registers.x;
            case 1:
                return registers.y;
            case 2:
                return registers.u;
            default:
                return registers.s;
        }
    }

    std::uint16_t readTransferRegister(int code) const
    {
        auto eight = [](std::uint8_t value)
        { return static_cast<std::uint16_t>(0xFF00 | value); };

        switch (code)
        {
            case transferD:
                return registers.d();
            case transferX:
                return registers.x;
            case transferY:
                return registers.y;
            case transferU:
                return registers.u;
            case transferS:
                return registers.s;
            case transferPC:
                return registers.pc;
            case transferA:
                return eight(registers.a);
            case transferB:
                return eight(registers.b);
            case transferCC:
                return eight(registers.cc);
            case transferDP:
                return eight(registers.dp);
            default:
                return 0xFFFF;
        }
    }

    void writeTransferRegister(int code, std::uint16_t value)
    {
        auto low = static_cast<std::uint8_t>(value);

        switch (code)
        {
            case transferD:
                registers.setD(value);
                break;
            case transferX:
                registers.x = value;
                break;
            case transferY:
                registers.y = value;
                break;
            case transferU:
                registers.u = value;
                break;
            case transferS:
                loadS(value);
                break;
            case transferPC:
                registers.pc = value;
                break;
            case transferA:
                registers.a = low;
                break;
            case transferB:
                registers.b = low;
                break;
            case transferCC:
                registers.cc = low;
                break;
            case transferDP:
                registers.dp = low;
                break;
            default:
                break;
        }
    }

    // -------------------------------------------------------------- flags

    void setFlag(std::uint8_t mask, bool value)
    {
        if (value)
            registers.cc |= mask;
        else
            registers.cc = static_cast<std::uint8_t>(registers.cc & ~mask);
    }

    void setNZ8(std::uint8_t value)
    {
        setFlag(M6809Flags::negative, (value & 0x80) != 0);
        setFlag(M6809Flags::zero, value == 0);
    }

    void setNZ16(std::uint16_t value)
    {
        setFlag(M6809Flags::negative, (value & 0x8000) != 0);
        setFlag(M6809Flags::zero, value == 0);
    }

    // N and Z from the value, V cleared: loads, stores and logic.
    void setLogical8(std::uint8_t value)
    {
        setNZ8(value);
        setFlag(M6809Flags::overflow, false);
    }

    void setLogical16(std::uint16_t value)
    {
        setNZ16(value);
        setFlag(M6809Flags::overflow, false);
    }

    int carryBit() const { return registers.cc & M6809Flags::carry; }

    // -------------------------------------------------------- arithmetic

    std::uint8_t add8(std::uint8_t left, std::uint8_t right, int carryIn)
    {
        auto sum = left + right + carryIn;
        auto result = static_cast<std::uint8_t>(sum);

        setFlag(M6809Flags::halfCarry, ((left ^ right ^ sum) & 0x10) != 0);
        setNZ8(result);
        setFlag(M6809Flags::overflow, ((left ^ sum) & (right ^ sum) & 0x80) != 0);
        setFlag(M6809Flags::carry, (sum & 0x100) != 0);
        return result;
    }

    // H is undefined after a subtraction; it is left as it was.
    std::uint8_t subtract8(std::uint8_t left, std::uint8_t right, int borrowIn)
    {
        auto difference = left - right - borrowIn;
        auto result = static_cast<std::uint8_t>(difference);

        setNZ8(result);
        setFlag(M6809Flags::overflow,
                ((left ^ right) & (left ^ difference) & 0x80) != 0);
        setFlag(M6809Flags::carry, (difference & 0x100) != 0);
        return result;
    }

    std::uint16_t add16(std::uint16_t left, std::uint16_t right)
    {
        auto sum = static_cast<std::uint32_t>(left) + right;
        auto result = static_cast<std::uint16_t>(sum);

        setNZ16(result);
        setFlag(M6809Flags::overflow, ((left ^ sum) & (right ^ sum) & 0x8000) != 0);
        setFlag(M6809Flags::carry, (sum & 0x10000) != 0);
        return result;
    }

    std::uint16_t subtract16(std::uint16_t left, std::uint16_t right)
    {
        auto difference = static_cast<std::uint32_t>(left) - right;
        auto result = static_cast<std::uint16_t>(difference);

        setNZ16(result);
        setFlag(M6809Flags::overflow,
                ((left ^ right) & (left ^ difference) & 0x8000) != 0);
        setFlag(M6809Flags::carry, (difference & 0x10000) != 0);
        return result;
    }

    // ------------------------------------------- read-modify-write group

    // The operation in the low nibble of 00-0F and 40-7F. Returns the result
    // to store; TST's is never stored.
    std::uint8_t modify(int operation, std::uint8_t value)
    {
        switch (operation)
        {
            case 0x0:
            case 0x1:
                return negate(value);
            case 0x2:
                // Undocumented: COM when carry is set, NEG when it is clear.
                return carryBit() != 0 ? complement(value) : negate(value);
            case 0x3:
                return complement(value);
            case 0x4:
            case 0x5:
                return shiftRightLogical(value);
            case 0x6:
                return rotateRight(value);
            case 0x7:
                return shiftRightArithmetic(value);
            case 0x8:
                return shiftLeft(value);
            case 0x9:
                return rotateLeft(value);
            case 0xA:
                return decrement(value);
            case 0xB:
            {
                // Undocumented: DEC that also sets C unless the value was 0.
                auto result = decrement(value);
                setFlag(M6809Flags::carry, value != 0);
                return result;
            }
            case 0xC:
                return increment(value);
            case 0xD:
                setLogical8(value);
                return value;
            case 0xE:
            {
                // Undocumented 4E/5E: CLR that leaves C alone.
                auto keptCarry = carryBit();
                clear();
                setFlag(M6809Flags::carry, keptCarry != 0);
                return 0;
            }
            default:
                return clear();
        }
    }

    std::uint8_t negate(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(0 - value);
        setNZ8(result);
        setFlag(M6809Flags::overflow, value == 0x80);
        setFlag(M6809Flags::carry, value != 0);
        return result;
    }

    std::uint8_t complement(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(~value);
        setLogical8(result);
        setFlag(M6809Flags::carry, true);
        return result;
    }

    std::uint8_t shiftRightLogical(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value >> 1);
        setNZ8(result);
        setFlag(M6809Flags::carry, (value & 1) != 0);
        return result;
    }

    std::uint8_t rotateRight(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>((carryBit() << 7) | (value >> 1));
        setNZ8(result);
        setFlag(M6809Flags::carry, (value & 1) != 0);
        return result;
    }

    std::uint8_t shiftRightArithmetic(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>((value & 0x80) | (value >> 1));
        setNZ8(result);
        setFlag(M6809Flags::carry, (value & 1) != 0);
        return result;
    }

    std::uint8_t shiftLeft(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value << 1);
        setNZ8(result);
        setFlag(M6809Flags::overflow, ((value ^ (value << 1)) & 0x80) != 0);
        setFlag(M6809Flags::carry, (value & 0x80) != 0);
        return result;
    }

    std::uint8_t rotateLeft(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>((value << 1) | carryBit());
        setNZ8(result);
        setFlag(M6809Flags::overflow, ((value ^ (value << 1)) & 0x80) != 0);
        setFlag(M6809Flags::carry, (value & 0x80) != 0);
        return result;
    }

    std::uint8_t decrement(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value - 1);
        setNZ8(result);
        setFlag(M6809Flags::overflow, value == 0x80);
        return result;
    }

    std::uint8_t increment(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value + 1);
        setNZ8(result);
        setFlag(M6809Flags::overflow, value == 0x7F);
        return result;
    }

    std::uint8_t clear()
    {
        registers.cc = static_cast<std::uint8_t>(
            (registers.cc
             & ~(M6809Flags::negative | M6809Flags::overflow | M6809Flags::carry))
            | M6809Flags::zero);
        return 0;
    }

    // 00-0F direct, 40-4F A, 50-5F B, 60-6F indexed, 70-7F extended.
    int executeModify(std::uint8_t opcode, int cycles)
    {
        auto operation = opcode & 0x0F;
        auto row = opcode >> 4;

        if (row == 0x4 || row == 0x5)
        {
            auto& target = row == 0x4 ? registers.a : registers.b;
            target = modify(operation, target);
            return cycles;
        }

        auto address = std::uint16_t {};

        if (row == 0x0)
            address = directAddress();
        else if (row == 0x6)
            address = indexedAddress(cycles);
        else
            address = fetch16();

        if (operation == 0xE)
        {
            registers.pc = address;
            return cycles;
        }

        auto value = read8(address);
        auto result = modify(operation, value);

        if (operation != 0xD)
            write8(address, result);

        return cycles;
    }

    // ------------------------------------------------- effective address

    std::uint16_t directAddress()
    {
        return static_cast<std::uint16_t>((registers.dp << 8) | fetch8());
    }

    // Decodes an indexed postbyte, applying any auto increment or decrement,
    // and adds its extra cycles.
    std::uint16_t indexedAddress(int& cycles)
    {
        auto postbyte = fetch8();
        auto& base = indexRegister(postbyte >> 5);

        if ((postbyte & 0x80) == 0)
        {
            auto offset = static_cast<std::int8_t>(postbyte << 3) >> 3;
            cycles += M6809Tables::fiveBitOffsetExtraCycles;
            return static_cast<std::uint16_t>(base + offset);
        }

        auto form = postbyte & 0x0F;
        auto address = std::uint16_t {};
        cycles += M6809Tables::indexedExtraCycles[static_cast<std::size_t>(form)];

        switch (form)
        {
            case 0x0:
                address = base++;
                break;
            case 0x1:
                address = base;
                base = static_cast<std::uint16_t>(base + 2);
                break;
            case 0x2:
                address = --base;
                break;
            case 0x3:
                base = static_cast<std::uint16_t>(base - 2);
                address = base;
                break;
            case 0x4:
                address = base;
                break;
            case 0x5:
                address = offsetFrom(base, static_cast<std::int8_t>(registers.b));
                break;
            case 0x6:
                address = offsetFrom(base, static_cast<std::int8_t>(registers.a));
                break;
            case 0x8:
                address = offsetFrom(base, static_cast<std::int8_t>(fetch8()));
                break;
            case 0x9:
                address = static_cast<std::uint16_t>(base + fetch16());
                break;
            case 0xB:
                address = static_cast<std::uint16_t>(base + registers.d());
                break;
            case 0xC:
            {
                auto offset = static_cast<std::int8_t>(fetch8());
                address = offsetFrom(registers.pc, offset);
                break;
            }
            case 0xD:
            {
                auto offset = fetch16();
                address = static_cast<std::uint16_t>(registers.pc + offset);
                break;
            }
            case 0xF:
                // Extended indirect; the register bits are ignored.
                address = fetch16();
                break;
            default:
                // 7, A and E are undefined; this core takes address 0.
                address = 0;
                break;
        }

        if ((postbyte & 0x10) != 0)
        {
            address = read16(address);
            cycles += M6809Tables::indirectExtraCycles;
        }

        return address;
    }

    static std::uint16_t offsetFrom(std::uint16_t base, int offset)
    {
        return static_cast<std::uint16_t>(base + offset);
    }

    std::uint16_t effectiveAddress(int mode, int& cycles)
    {
        switch (mode)
        {
            case direct:
                return directAddress();
            case indexed:
                return indexedAddress(cycles);
            default:
                return fetch16();
        }
    }

    std::uint8_t readOperand8(int mode, int& cycles)
    {
        if (mode == immediate)
            return fetch8();

        return read8(effectiveAddress(mode, cycles));
    }

    std::uint16_t readOperand16(int mode, int& cycles)
    {
        if (mode == immediate)
            return fetch16();

        return read16(effectiveAddress(mode, cycles));
    }

    // Undocumented store-immediate, as the published single-step vectors
    // record it: the operand bytes are skipped and the flags set as for a
    // store. An 8-bit register is not written anywhere; a 16-bit register's
    // low byte is written over the second operand byte.
    void storeImmediate8(std::uint8_t value)
    {
        registers.pc = static_cast<std::uint16_t>(registers.pc + 1);
        setLogical8(value);
    }

    void storeImmediate16(std::uint16_t value)
    {
        registers.pc = static_cast<std::uint16_t>(registers.pc + 1);
        write8(registers.pc++, static_cast<std::uint8_t>(value));
        setLogical16(value);
    }

    void store8(int mode, int& cycles, std::uint8_t value)
    {
        if (mode == immediate)
        {
            storeImmediate8(value);
            return;
        }

        write8(effectiveAddress(mode, cycles), value);
        setLogical8(value);
    }

    // The register is read after the address is worked out, so STX ,X++
    // stores the incremented X.
    void store16(int mode, int& cycles, const std::uint16_t& source)
    {
        if (mode == immediate)
        {
            storeImmediate16(source);
            return;
        }

        auto address = effectiveAddress(mode, cycles);
        write16(address, source);
        setLogical16(source);
    }

    // --------------------------------------------------------- ALU group

    // 80-FF: the 8-bit operations on A (80-BF) or B (C0-FF), and the 16-bit
    // ones sharing their columns.
    int executeAlu(std::uint8_t opcode, int cycles)
    {
        auto mode = (opcode >> 4) & 3;
        auto column = opcode & 0x0F;
        auto isB = opcode >= 0xC0;
        auto& accumulator = isB ? registers.b : registers.a;

        switch (column)
        {
            case 0x0:
                accumulator = subtract8(accumulator, readOperand8(mode, cycles), 0);
                break;
            case 0x1:
                subtract8(accumulator, readOperand8(mode, cycles), 0);
                break;
            case 0x2:
            {
                auto value = readOperand8(mode, cycles);
                accumulator = subtract8(accumulator, value, carryBit());
                break;
            }
            case 0x3:
            {
                auto value = readOperand16(mode, cycles);

                if (isB)
                    registers.setD(add16(registers.d(), value));
                else
                    registers.setD(subtract16(registers.d(), value));

                break;
            }
            case 0x4:
                accumulator &= readOperand8(mode, cycles);
                setLogical8(accumulator);
                break;
            case 0x5:
                setLogical8(static_cast<std::uint8_t>(accumulator
                                                      & readOperand8(mode, cycles)));
                break;
            case 0x6:
                accumulator = readOperand8(mode, cycles);
                setLogical8(accumulator);
                break;
            case 0x7:
                store8(mode, cycles, accumulator);
                break;
            case 0x8:
                accumulator ^= readOperand8(mode, cycles);
                setLogical8(accumulator);
                break;
            case 0x9:
            {
                auto value = readOperand8(mode, cycles);
                accumulator = add8(accumulator, value, carryBit());
                break;
            }
            case 0xA:
                accumulator |= readOperand8(mode, cycles);
                setLogical8(accumulator);
                break;
            case 0xB:
                accumulator = add8(accumulator, readOperand8(mode, cycles), 0);
                break;
            case 0xC:
                if (isB)
                {
                    registers.setD(readOperand16(mode, cycles));
                    setLogical16(registers.d());
                }
                else
                {
                    auto value = readOperand16(mode, cycles);
                    subtract16(registers.x, value);
                }
                break;
            case 0xD:
                return executeSubroutineOrStoreD(mode, isB, cycles);
            case 0xE:
            {
                auto& target = isB ? registers.u : registers.x;
                target = readOperand16(mode, cycles);
                setLogical16(target);
                break;
            }
            default:
                store16(mode, cycles, isB ? registers.u : registers.x);
                break;
        }

        return cycles;
    }

    // 8D BSR, 9D/AD/BD JSR, DD/ED/FD STD, and the undocumented CD.
    int executeSubroutineOrStoreD(int mode, bool isB, int cycles)
    {
        if (isB)
        {
            if (mode == immediate)
            {
                registers.stopped = true;
                return cycles;
            }

            auto d = registers.d();
            store16(mode, cycles, d);
            return cycles;
        }

        auto target = std::uint16_t {};

        if (mode == immediate)
        {
            auto offset = static_cast<std::int8_t>(fetch8());
            target = offsetFrom(registers.pc, offset);
        }
        else
        {
            target = effectiveAddress(mode, cycles);
        }

        push16(registers.s, registers.pc);
        registers.pc = target;
        return cycles;
    }

    // ---------------------------------------------------------- branches

    bool condition(int code) const
    {
        auto c = registers.flag(M6809Flags::carry);
        auto v = registers.flag(M6809Flags::overflow);
        auto z = registers.flag(M6809Flags::zero);
        auto n = registers.flag(M6809Flags::negative);

        switch (code & 0x0F)
        {
            case 0x0:
                return true;
            case 0x1:
                return false;
            case 0x2:
                return !(c || z);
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

    void shortBranch(bool taken)
    {
        auto offset = static_cast<std::int8_t>(fetch8());

        if (taken)
            registers.pc = offsetFrom(registers.pc, offset);
    }

    void longBranch(bool taken)
    {
        auto offset = fetch16();

        if (taken)
            registers.pc = static_cast<std::uint16_t>(registers.pc + offset);
    }

    // ------------------------------------------------------------- stack

    // Push order, last stacked first: PC, U or S, Y, X, DP, B, A, CC.
    int pushRegisters(std::uint16_t& stack, std::uint16_t& other, std::uint8_t mask)
    {
        auto bytes = 0;

        if ((mask & 0x80) != 0)
        {
            push16(stack, registers.pc);
            bytes += 2;
        }

        if ((mask & 0x40) != 0)
        {
            push16(stack, other);
            bytes += 2;
        }

        if ((mask & 0x20) != 0)
        {
            push16(stack, registers.y);
            bytes += 2;
        }

        if ((mask & 0x10) != 0)
        {
            push16(stack, registers.x);
            bytes += 2;
        }

        if ((mask & 0x08) != 0)
        {
            push8(stack, registers.dp);
            ++bytes;
        }

        if ((mask & 0x04) != 0)
        {
            push8(stack, registers.b);
            ++bytes;
        }

        if ((mask & 0x02) != 0)
        {
            push8(stack, registers.a);
            ++bytes;
        }

        if ((mask & 0x01) != 0)
        {
            push8(stack, registers.cc);
            ++bytes;
        }

        return bytes;
    }

    // Pulling into S from the U stack counts as loading S.
    int pullRegisters(std::uint16_t& stack, bool otherIsS, std::uint8_t mask)
    {
        auto bytes = 0;

        if ((mask & 0x01) != 0)
        {
            registers.cc = pull8(stack);
            ++bytes;
        }

        if ((mask & 0x02) != 0)
        {
            registers.a = pull8(stack);
            ++bytes;
        }

        if ((mask & 0x04) != 0)
        {
            registers.b = pull8(stack);
            ++bytes;
        }

        if ((mask & 0x08) != 0)
        {
            registers.dp = pull8(stack);
            ++bytes;
        }

        if ((mask & 0x10) != 0)
        {
            registers.x = pull16(stack);
            bytes += 2;
        }

        if ((mask & 0x20) != 0)
        {
            registers.y = pull16(stack);
            bytes += 2;
        }

        if ((mask & 0x40) != 0)
        {
            auto value = pull16(stack);

            if (otherIsS)
                loadS(value);
            else
                registers.u = value;

            bytes += 2;
        }

        if ((mask & 0x80) != 0)
        {
            registers.pc = pull16(stack);
            bytes += 2;
        }

        return bytes;
    }

    void pushEntireState() { pushRegisters(registers.s, registers.u, 0xFF); }

    // SWI, SWI2, SWI3 and the undocumented traps: stack everything, mask as
    // asked, and jump through the vector.
    void trap(std::uint16_t vector, bool setEntire, std::uint8_t masks)
    {
        if (setEntire)
            registers.cc |= M6809Flags::entire;

        pushEntireState();
        registers.cc |= masks;
        registers.pc = read16(vector);
    }

    int returnFromInterrupt(int cycles)
    {
        registers.cc = pull8(registers.s);

        if (registers.flag(M6809Flags::entire))
        {
            pullRegisters(registers.s, false, 0xFE);
            return cycles + M6809Tables::rtiEntireExtraCycles;
        }

        registers.pc = pull16(registers.s);
        return cycles;
    }

    // -------------------------------------------------------- interrupts

    bool anyInterruptLine() const
    {
        return registers.nmiPending || registers.firqLine || registers.irqLine;
    }

    Interrupt interruptToTake() const
    {
        if (registers.nmiPending && registers.nmiArmed)
            return Interrupt::nmi;

        if (registers.firqLine && !registers.flag(M6809Flags::firqMask))
            return Interrupt::firq;

        if (registers.irqLine && !registers.flag(M6809Flags::irqMask))
            return Interrupt::irq;

        return Interrupt::none;
    }

    int takeInterrupt(Interrupt interrupt)
    {
        switch (interrupt)
        {
            case Interrupt::nmi:
                registers.nmiPending = false;
                trap(M6809Vectors::nmi,
                     true,
                     M6809Flags::irqMask | M6809Flags::firqMask);
                return M6809Tables::nmiCycles;
            case Interrupt::firq:
                registers.cc =
                    static_cast<std::uint8_t>(registers.cc & ~M6809Flags::entire);
                push16(registers.s, registers.pc);
                push8(registers.s, registers.cc);
                registers.cc |= M6809Flags::irqMask | M6809Flags::firqMask;
                registers.pc = read16(M6809Vectors::firq);
                return M6809Tables::firqCycles;
            default:
                trap(M6809Vectors::irq, true, M6809Flags::irqMask);
                return M6809Tables::irqCycles;
        }
    }

    // CWAI already stacked the entire state with E set, so whichever
    // interrupt ends the wait, FIRQ included, only masks and vectors.
    int stepWaitingForInterrupt()
    {
        auto pending = interruptToTake();

        if (pending == Interrupt::none)
            return M6809Tables::idleCycles;

        registers.waitingForInterrupt = false;
        auto vector = M6809Vectors::irq;
        auto masks = M6809Flags::irqMask;

        if (pending == Interrupt::nmi)
        {
            registers.nmiPending = false;
            vector = M6809Vectors::nmi;
            masks = M6809Flags::irqMask | M6809Flags::firqMask;
        }
        else if (pending == Interrupt::firq)
        {
            vector = M6809Vectors::firq;
            masks = M6809Flags::irqMask | M6809Flags::firqMask;
        }

        registers.cc |= masks;
        registers.pc = read16(vector);
        return M6809Tables::cwaiWakeCycles;
    }

    int stepSynchronizing()
    {
        if (!anyInterruptLine())
            return M6809Tables::idleCycles;

        registers.synchronizing = false;

        // A disarmed NMI's edge is never latched, so it cannot end SYNC.
        auto cycles = M6809Tables::syncWakeCycles;

        if (auto pending = interruptToTake(); pending != Interrupt::none)
            cycles += takeInterrupt(pending);

        return cycles;
    }

    // -------------------------------------------------------- misc group

    void transfer(std::uint8_t postbyte)
    {
        writeTransferRegister(postbyte & 0x0F, readTransferRegister(postbyte >> 4));
    }

    // Both values are read first, then the second register is written before
    // the first, which matters only when D meets A or B: EXG D,A leaves
    // D = $FF:old A, EXG A,D swaps A and B.
    void exchange(std::uint8_t postbyte)
    {
        auto first = postbyte >> 4;
        auto second = postbyte & 0x0F;
        auto firstValue = readTransferRegister(first);
        auto secondValue = readTransferRegister(second);
        writeTransferRegister(second, firstValue);
        writeTransferRegister(first, secondValue);
    }

    void decimalAdjust()
    {
        auto value = registers.a;
        auto low = value & 0x0F;
        auto high = value >> 4;
        auto correction = 0;

        if (registers.flag(M6809Flags::halfCarry) || low > 9)
            correction |= 0x06;

        if (registers.flag(M6809Flags::carry) || high > 9 || (high > 8 && low > 9))
            correction |= 0x60;

        // V is undefined; it is cleared.
        auto sum = value + correction;
        registers.a = static_cast<std::uint8_t>(sum);
        setLogical8(registers.a);

        if ((sum & 0x100) != 0)
            setFlag(M6809Flags::carry, true);
    }

    void multiply()
    {
        auto product = static_cast<std::uint16_t>(registers.a * registers.b);
        registers.setD(product);
        setFlag(M6809Flags::zero, product == 0);
        setFlag(M6809Flags::carry, (product & 0x80) != 0);
    }

    void signExtend()
    {
        registers.a = (registers.b & 0x80) != 0 ? 0xFF : 0x00;
        setNZ16(registers.d());
    }

    int loadEffectiveAddress(std::uint8_t opcode, int cycles)
    {
        auto address = indexedAddress(cycles);

        switch (opcode)
        {
            case 0x30:
                registers.x = address;
                setFlag(M6809Flags::zero, address == 0);
                break;
            case 0x31:
                registers.y = address;
                setFlag(M6809Flags::zero, address == 0);
                break;
            case 0x32:
                loadS(address);
                break;
            default:
                registers.u = address;
                break;
        }

        return cycles;
    }

    // 10-3F: inherent, branch, stack and register instructions.
    int executeMisc(std::uint8_t opcode, int cycles)
    {
        if (opcode >= 0x20 && opcode <= 0x2F)
        {
            shortBranch(condition(opcode));
            return cycles;
        }

        switch (opcode)
        {
            case 0x10:
            case 0x11:
                return executePage(opcode);
            case 0x13:
                registers.synchronizing = true;
                return cycles;
            case 0x14:
            case 0x15:
                registers.stopped = true;
                return cycles;
            case 0x16:
                longBranch(true);
                return cycles;
            case 0x17:
            {
                auto offset = fetch16();
                push16(registers.s, registers.pc);
                registers.pc = static_cast<std::uint16_t>(registers.pc + offset);
                return cycles;
            }
            case 0x18:
            {
                // Undocumented: CC ANDed with the byte after the opcode (read,
                // not consumed) and shifted left once, with Z moving into V.
                auto masked = registers.cc & read8(registers.pc);
                auto zeroIntoOverflow = (registers.cc & M6809Flags::zero) >> 1;
                registers.cc =
                    static_cast<std::uint8_t>((masked << 1) | zeroIntoOverflow);
                return cycles;
            }
            case 0x19:
                decimalAdjust();
                return cycles;
            case 0x1A:
                registers.cc |= fetch8();
                return cycles;
            case 0x1C:
            case 0x38:
                registers.cc &= fetch8();
                return cycles;
            case 0x1D:
                signExtend();
                return cycles;
            case 0x1E:
                exchange(fetch8());
                return cycles;
            case 0x1F:
                transfer(fetch8());
                return cycles;
            case 0x30:
            case 0x31:
            case 0x32:
            case 0x33:
                return loadEffectiveAddress(opcode, cycles);
            case 0x34:
                return cycles + pushRegisters(registers.s, registers.u, fetch8());
            case 0x35:
                return cycles + pullRegisters(registers.s, false, fetch8());
            case 0x36:
                return cycles + pushRegisters(registers.u, registers.s, fetch8());
            case 0x37:
                return cycles + pullRegisters(registers.u, true, fetch8());
            case 0x39:
                registers.pc = pull16(registers.s);
                return cycles;
            case 0x3A:
                registers.x = static_cast<std::uint16_t>(registers.x + registers.b);
                return cycles;
            case 0x3B:
                return returnFromInterrupt(cycles);
            case 0x3C:
                registers.cc &= fetch8();
                registers.cc |= M6809Flags::entire;
                pushEntireState();
                registers.waitingForInterrupt = true;
                return cycles;
            case 0x3D:
                multiply();
                return cycles;
            case 0x3E:
                // Undocumented: stacks everything as it stands and jumps
                // through the reset vector, flags untouched.
                trap(M6809Vectors::reset, false, 0);
                return cycles;
            case 0x3F:
                trap(M6809Vectors::swi,
                     true,
                     M6809Flags::irqMask | M6809Flags::firqMask);
                return cycles;
            default:
                // 12 NOP, and the undocumented 1B.
                return cycles;
        }
    }

    // ------------------------------------------------------ pages 2 and 3

    // A page-2 or page-3 opcode. Further prefix bytes are skipped at a cycle
    // each, the first prefix deciding the page. Opcodes not on the page run
    // as their page-1 namesakes with the prefix's cycle added.
    int executePage(std::uint8_t prefix)
    {
        auto cycles = static_cast<int>(M6809Tables::cycles[prefix]);
        auto opcode = fetch8();

        while (opcode == 0x10 || opcode == 0x11)
        {
            cycles += M6809Tables::cycles[opcode];
            opcode = fetch8();
        }

        auto isPage2 = prefix == 0x10;

        if (isPage2 && opcode >= 0x20 && opcode <= 0x2F)
        {
            auto taken = condition(opcode);
            longBranch(taken);
            return cycles + M6809Tables::longBranchCycles - 1 + (taken ? 1 : 0);
        }

        cycles += M6809Tables::cycles[opcode];
        auto mode = (opcode >> 4) & 3;
        auto column = opcode & 0x0F;

        if (opcode == 0x3F)
        {
            trap(isPage2 ? M6809Vectors::swi2 : M6809Vectors::swi3, true, 0);
            return cycles;
        }

        if (opcode == 0x3E)
        {
            // Undocumented: like 3E, through the SWI2 or FIRQ vector.
            trap(isPage2 ? M6809Vectors::swi2 : M6809Vectors::firq, false, 0);
            return cycles;
        }

        if (opcode >= 0x80 && column == 0x3)
        {
            // 83-B3 CMPD (page 2) and CMPU (page 3). C3-F3 are undocumented:
            // the flags of adding to D or U, with the sum thrown away.
            auto value = readOperand16(mode, cycles);
            auto left = isPage2 ? registers.d() : registers.u;

            if (opcode >= 0xC0)
                add16(left, value);
            else
                subtract16(left, value);

            return cycles;
        }

        if (opcode >= 0x80 && opcode < 0xC0 && column == 0xC)
        {
            auto value = readOperand16(mode, cycles);
            subtract16(isPage2 ? registers.y : registers.s, value);
            return cycles;
        }

        if (isPage2 && opcode >= 0x80 && column == 0xE)
        {
            auto value = readOperand16(mode, cycles);

            if (opcode >= 0xC0)
                loadS(value);
            else
                registers.y = value;

            setLogical16(value);
            return cycles;
        }

        if (isPage2 && opcode >= 0x80 && column == 0xF)
        {
            store16(mode, cycles, opcode >= 0xC0 ? registers.s : registers.y);
            return cycles;
        }

        return execute(opcode, cycles);
    }

    // ------------------------------------------------------------ decode

    int execute(std::uint8_t opcode)
    {
        return execute(opcode, M6809Tables::cycles[opcode]);
    }

    int execute(std::uint8_t opcode, int cycles)
    {
        if (opcode >= 0x80)
            return executeAlu(opcode, cycles);

        if (opcode < 0x10 || opcode >= 0x40)
            return executeModify(opcode, cycles);

        return executeMisc(opcode, cycles);
    }

    Bus& bus;
};
} // namespace Emulate::CPU
