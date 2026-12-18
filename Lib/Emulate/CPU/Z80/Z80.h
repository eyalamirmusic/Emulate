#pragma once

#include "Z80Bus.h"
#include "Z80Registers.h"
#include "Z80Tables.h"

#include <cstdint>

namespace Emulate::CPU
{
// A Zilog Z80 (NMOS), instruction-accurate with the manual's T-state counts.
// It runs every documented and undocumented opcode, including the IXH/IXL/
// IYH/IYL forms, SLL, the DDCB/FDCB forms that also store to a register and
// the ED mirrors, and sets the undocumented flag bits 3 and 5 the way the
// silicon does, through MEMPTR for BIT n,(HL) and through Q for SCF and CCF.
//
// The step is one whole instruction: prefixes, and each iteration of a
// repeating block instruction, are not split further. A DD or FD prefix
// before an opcode that does not use HL acts as a 4-state no-op, as on the
// chip.
//
// Interrupts: requestInterrupt() holds INT with the byte the interrupting
// device puts on the data bus at acknowledge, until the CPU accepts it (at an
// instruction boundary, with IFF1 set and not straight after EI); accepting
// clears the request. What the byte means depends on the interrupt mode: in
// IM 0 it is executed as an instruction (normally an RST; only single-byte
// instructions are supported), in IM 1 it is ignored for RST 38h, and in IM 2
// it is the low byte of the vector table entry, with I as the high byte.
// requestNonMaskableInterrupt() is an edge on NMI: it is taken at the next
// instruction boundary whatever IFF1 says, and goes to 0066h.
template <Z80Bus Bus>
class Z80
{
public:
    explicit Z80(Bus& busToUse)
        : bus(busToUse)
    {
    }

    static constexpr std::uint8_t rstOpcode(int vector)
    {
        return static_cast<std::uint8_t>(0xC7 | ((vector & 7) << 3));
    }

    // RESET clears PC, I, R, both interrupt flip-flops and the interrupt
    // mode, and leaves HALT. The other registers keep whatever they held, as
    // on the chip (which powers up with AF and SP at FFFF, as the defaults in
    // Z80Registers do).
    void reset()
    {
        registers.pc = 0;
        registers.i = 0;
        registers.r = 0;
        registers.iff1 = false;
        registers.iff2 = false;
        registers.interruptMode = 0;
        registers.interruptEnableDelay = false;
        registers.interruptClearsParity = false;
        registers.halted = false;
        registers.interruptRequested = false;
        registers.nmiPending = false;
    }

    void requestInterrupt(std::uint8_t dataBus = 0xFF)
    {
        registers.interruptRequested = true;
        registers.interruptVector = dataBus;
    }

    void clearInterruptRequest() { registers.interruptRequested = false; }

    void requestNonMaskableInterrupt() { registers.nmiPending = true; }

    bool isHalted() const { return registers.halted; }

    // True while halted with nothing that could wake the CPU at the next
    // step: the time until then can be skipped with idle().
    bool isIdle() const
    {
        return registers.halted && !registers.nmiPending
               && !(registers.interruptRequested && registers.iff1);
    }

    // Runs one instruction, or accepts a pending interrupt, and returns the
    // T-states it took. While halted with no interrupt to take, the CPU runs
    // internal no-ops: four states each, each one counting up R.
    int step()
    {
        previousQ = registers.q;
        registers.q = 0;

        if (registers.nmiPending)
            return acceptNonMaskableInterrupt();

        if (canAcceptInterrupt())
            return acceptInterrupt();

        registers.interruptEnableDelay = false;
        registers.interruptClearsParity = false;

        if (registers.halted)
        {
            incrementRefresh();
            return haltedCycles;
        }

        return executeInstruction();
    }

    // Spends at least `cycles` states halted, in whole internal no-ops, and
    // returns the states used. Only meaningful while isIdle().
    int idle(int cycles)
    {
        auto steps = (cycles + haltedCycles - 1) / haltedCycles;

        if (steps <= 0)
            return 0;

        registers.r = static_cast<std::uint8_t>((registers.r & 0x80)
                                                | ((registers.r + steps) & 0x7F));
        registers.q = 0;
        registers.interruptEnableDelay = false;
        registers.interruptClearsParity = false;
        return steps * haltedCycles;
    }

    // Runs whole instructions until at least cycleBudget states are used and
    // returns the count, which can overshoot by part of one instruction. A
    // CPU halted with no interrupt it can take idles through the rest.
    int run(int cycleBudget)
    {
        auto used = 0;

        while (used < cycleBudget)
        {
            if (isIdle())
                return used + idle(cycleBudget - used);

            used += step();
        }

        return used;
    }

    Z80Registers registers;

private:
    static constexpr int haltedCycles = 4;
    static constexpr std::uint16_t nmiAddress = 0x0066;
    static constexpr std::uint16_t im1Address = 0x0038;

    enum class Index
    {
        hl,
        ix,
        iy
    };

    // ---- Interrupts ------------------------------------------------------

    bool canAcceptInterrupt() const
    {
        return registers.interruptRequested && registers.iff1
               && !registers.interruptEnableDelay;
    }

    void leaveHaltForInterrupt()
    {
        if (registers.interruptClearsParity)
            registers.f &= static_cast<std::uint8_t>(~Z80Flags::parityOverflow);

        registers.interruptClearsParity = false;
        registers.halted = false;
        incrementRefresh();
    }

    int acceptNonMaskableInterrupt()
    {
        registers.nmiPending = false;
        registers.interruptEnableDelay = false;
        leaveHaltForInterrupt();
        registers.iff1 = false;
        push(registers.pc);
        jumpTo(nmiAddress);
        return 11;
    }

    int acceptInterrupt()
    {
        registers.interruptRequested = false;
        leaveHaltForInterrupt();
        registers.iff1 = false;
        registers.iff2 = false;

        switch (registers.interruptMode)
        {
            case 0:
            {
                // The acknowledge cycle is two states longer than a fetch.
                index = Index::hl;
                extraCycles = 0;
                return 2 + executeMain(registers.interruptVector);
            }
            case 1:
                push(registers.pc);
                jumpTo(im1Address);
                return 13;
            default:
            {
                auto entry = static_cast<std::uint16_t>((registers.i << 8)
                                                        | registers.interruptVector);
                push(registers.pc);
                jumpTo(read16(entry));
                return 19;
            }
        }
    }

    // ---- Bus access ------------------------------------------------------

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
        auto low = read8(address);
        auto high = read8(static_cast<std::uint16_t>(address + 1));
        return static_cast<std::uint16_t>(low | (high << 8));
    }

    void write16(std::uint16_t address, std::uint16_t value)
    {
        write8(address, static_cast<std::uint8_t>(value));
        write8(static_cast<std::uint16_t>(address + 1),
               static_cast<std::uint8_t>(value >> 8));
    }

    std::uint8_t input(std::uint16_t port)
    {
        return static_cast<std::uint8_t>(bus.in(port));
    }

    void output(std::uint16_t port, std::uint8_t value) { bus.out(port, value); }

    void incrementRefresh()
    {
        registers.r = static_cast<std::uint8_t>((registers.r & 0x80)
                                                | ((registers.r + 1) & 0x7F));
    }

    // An M1 cycle: reads an opcode or prefix byte and refreshes, counting R.
    std::uint8_t fetchOpcode()
    {
        incrementRefresh();
        return read8(registers.pc++);
    }

    std::uint8_t fetch8() { return read8(registers.pc++); }

    std::uint16_t fetch16()
    {
        auto value = read16(registers.pc);
        registers.pc = static_cast<std::uint16_t>(registers.pc + 2);
        return value;
    }

    void push(std::uint16_t value)
    {
        registers.sp = static_cast<std::uint16_t>(registers.sp - 2);
        write16(registers.sp, value);
    }

    std::uint16_t pop()
    {
        auto value = read16(registers.sp);
        registers.sp = static_cast<std::uint16_t>(registers.sp + 2);
        return value;
    }

    void jumpTo(std::uint16_t target)
    {
        registers.pc = target;
        registers.memptr = target;
    }

    // ---- Registers, with DD/FD substitution ------------------------------

    std::uint16_t indexValue() const
    {
        switch (index)
        {
            case Index::ix:
                return registers.ix;
            case Index::iy:
                return registers.iy;
            default:
                return registers.hl();
        }
    }

    void setIndexValue(std::uint16_t value)
    {
        switch (index)
        {
            case Index::ix:
                registers.ix = value;
                break;
            case Index::iy:
                registers.iy = value;
                break;
            default:
                registers.setHL(value);
                break;
        }
    }

    // The address of the (HL) operand: HL itself, or IX/IY plus a displacement
    // fetched now, which also lands in MEMPTR and costs the extra states.
    std::uint16_t memoryOperandAddress()
    {
        if (index == Index::hl)
            return registers.hl();

        auto displacement = static_cast<std::int8_t>(fetch8());
        auto address = static_cast<std::uint16_t>(indexValue() + displacement);
        registers.memptr = address;
        extraCycles += Z80Tables::extraCyclesForDisplacement;
        return address;
    }

    // Register fields in opcodes: 0 B, 1 C, 2 D, 3 E, 4 H, 5 L, (6 is (HL)),
    // 7 A. These read the plain registers, never IXH/IXL.
    std::uint8_t getRegister(int field) const
    {
        switch (field)
        {
            case 0:
                return registers.b;
            case 1:
                return registers.c;
            case 2:
                return registers.d;
            case 3:
                return registers.e;
            case 4:
                return registers.h;
            case 5:
                return registers.l;
            default:
                return registers.a;
        }
    }

    void setRegister(int field, std::uint8_t value)
    {
        switch (field)
        {
            case 0:
                registers.b = value;
                break;
            case 1:
                registers.c = value;
                break;
            case 2:
                registers.d = value;
                break;
            case 3:
                registers.e = value;
                break;
            case 4:
                registers.h = value;
                break;
            case 5:
                registers.l = value;
                break;
            default:
                registers.a = value;
                break;
        }
    }

    // As above, but H and L become IXH/IXL or IYH/IYL under a prefix: the
    // forms used when the instruction has no (HL) operand.
    std::uint8_t getSubstituted(int field) const
    {
        if (index == Index::hl || (field != 4 && field != 5))
            return getRegister(field);

        auto value = indexValue();
        return static_cast<std::uint8_t>(field == 4 ? value >> 8 : value);
    }

    void setSubstituted(int field, std::uint8_t value)
    {
        if (index == Index::hl || (field != 4 && field != 5))
        {
            setRegister(field, value);
            return;
        }

        auto current = indexValue();

        if (field == 4)
            setIndexValue(
                static_cast<std::uint16_t>((value << 8) | (current & 0xFF)));
        else
            setIndexValue(static_cast<std::uint16_t>((current & 0xFF00) | value));
    }

    // Register pair fields: 0 BC, 1 DE, 2 HL (or IX/IY), 3 SP.
    std::uint16_t getPair(int field) const
    {
        switch (field)
        {
            case 0:
                return registers.bc();
            case 1:
                return registers.de();
            case 2:
                return indexValue();
            default:
                return registers.sp;
        }
    }

    void setPair(int field, std::uint16_t value)
    {
        switch (field)
        {
            case 0:
                registers.setBC(value);
                break;
            case 1:
                registers.setDE(value);
                break;
            case 2:
                setIndexValue(value);
                break;
            default:
                registers.sp = value;
                break;
        }
    }

    // As getPair, with AF in place of SP: the PUSH and POP forms.
    std::uint16_t getStackPair(int field) const
    {
        return field == 3 ? registers.af() : getPair(field);
    }

    void setStackPair(int field, std::uint16_t value)
    {
        if (field == 3)
            registers.setAF(value);
        else
            setPair(field, value);
    }

    // Condition fields: NZ Z NC C PO PE P M.
    bool conditionHolds(int condition) const
    {
        switch (condition)
        {
            case 0:
                return !registers.flag(Z80Flags::zero);
            case 1:
                return registers.flag(Z80Flags::zero);
            case 2:
                return !registers.flag(Z80Flags::carry);
            case 3:
                return registers.flag(Z80Flags::carry);
            case 4:
                return !registers.flag(Z80Flags::parityOverflow);
            case 5:
                return registers.flag(Z80Flags::parityOverflow);
            case 6:
                return !registers.flag(Z80Flags::sign);
            default:
                return registers.flag(Z80Flags::sign);
        }
    }

    // ---- Flags and the ALU -----------------------------------------------

    static std::uint8_t flagIf(bool condition, std::uint8_t mask)
    {
        return condition ? mask : std::uint8_t {0};
    }

    static std::uint8_t signZeroXY(std::uint8_t value)
    {
        return Z80Tables::signZeroXY[value];
    }

    static std::uint8_t signZeroXYParity(std::uint8_t value)
    {
        return Z80Tables::signZeroXYParity[value];
    }

    static std::uint8_t xyOf(int value)
    {
        return static_cast<std::uint8_t>(value & Z80Flags::undocumented);
    }

    // Every instruction that computes flags writes them here, which also
    // records them in Q for the next SCF or CCF.
    void setFlags(int flags)
    {
        registers.f = static_cast<std::uint8_t>(flags);
        registers.q = registers.f;
    }

    std::uint8_t keptFlags(std::uint8_t mask) const
    {
        return static_cast<std::uint8_t>(registers.f & mask);
    }

    int carryBit() const { return registers.f & Z80Flags::carry; }

    std::uint8_t add8(std::uint8_t lhs, std::uint8_t rhs, int carryIn)
    {
        auto sum = lhs + rhs + carryIn;
        auto result = static_cast<std::uint8_t>(sum);

        setFlags(signZeroXY(result) | ((lhs ^ rhs ^ sum) & Z80Flags::halfCarry)
                 | flagIf(((lhs ^ ~rhs) & (lhs ^ sum) & 0x80) != 0,
                          Z80Flags::parityOverflow)
                 | flagIf(sum > 0xFF, Z80Flags::carry));

        return result;
    }

    // SUB, SBC and CP. CP takes bits 3 and 5 from the operand, not the result.
    std::uint8_t subtract8(std::uint8_t lhs,
                           std::uint8_t rhs,
                           int borrowIn,
                           bool isCompare = false)
    {
        auto difference = lhs - rhs - borrowIn;
        auto result = static_cast<std::uint8_t>(difference);
        auto xySource = isCompare ? rhs : result;

        setFlags((signZeroXY(result) & ~Z80Flags::undocumented) | xyOf(xySource)
                 | ((lhs ^ rhs ^ difference) & Z80Flags::halfCarry)
                 | flagIf(((lhs ^ rhs) & (lhs ^ difference) & 0x80) != 0,
                          Z80Flags::parityOverflow)
                 | Z80Flags::subtract | flagIf(difference < 0, Z80Flags::carry));

        return result;
    }

    // ALU operation fields: ADD ADC SUB SBC AND XOR OR CP.
    void aluOperation(int operation, std::uint8_t value)
    {
        switch (operation)
        {
            case 0:
                registers.a = add8(registers.a, value, 0);
                break;
            case 1:
                registers.a = add8(registers.a, value, carryBit());
                break;
            case 2:
                registers.a = subtract8(registers.a, value, 0);
                break;
            case 3:
                registers.a = subtract8(registers.a, value, carryBit());
                break;
            case 4:
                registers.a &= value;
                setFlags(signZeroXYParity(registers.a) | Z80Flags::halfCarry);
                break;
            case 5:
                registers.a ^= value;
                setFlags(signZeroXYParity(registers.a));
                break;
            case 6:
                registers.a |= value;
                setFlags(signZeroXYParity(registers.a));
                break;
            default:
                subtract8(registers.a, value, 0, true);
                break;
        }
    }

    std::uint8_t increment8(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value + 1);
        setFlags(keptFlags(Z80Flags::carry) | signZeroXY(result)
                 | flagIf((result & 0x0F) == 0, Z80Flags::halfCarry)
                 | flagIf(result == 0x80, Z80Flags::parityOverflow));
        return result;
    }

    std::uint8_t decrement8(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value - 1);
        setFlags(keptFlags(Z80Flags::carry) | signZeroXY(result) | Z80Flags::subtract
                 | flagIf((value & 0x0F) == 0, Z80Flags::halfCarry)
                 | flagIf(value == 0x80, Z80Flags::parityOverflow));
        return result;
    }

    // ADD HL,rp (and IX/IY): half carry from bit 11, carry from bit 15, bits 3
    // and 5 from the high byte; S, Z and P/V stay.
    std::uint16_t add16(std::uint16_t lhs, std::uint16_t rhs)
    {
        auto sum = lhs + rhs;
        registers.memptr = static_cast<std::uint16_t>(lhs + 1);

        setFlags(
            keptFlags(Z80Flags::sign | Z80Flags::zero | Z80Flags::parityOverflow)
            | xyOf(sum >> 8) | (((lhs ^ rhs ^ sum) >> 8) & Z80Flags::halfCarry)
            | flagIf(sum > 0xFFFF, Z80Flags::carry));

        return static_cast<std::uint16_t>(sum);
    }

    std::uint16_t addWithCarry16(std::uint16_t lhs, std::uint16_t rhs)
    {
        auto sum = lhs + rhs + carryBit();
        auto result = static_cast<std::uint16_t>(sum);
        registers.memptr = static_cast<std::uint16_t>(lhs + 1);

        setFlags(flagIf((result & 0x8000) != 0, Z80Flags::sign)
                 | flagIf(result == 0, Z80Flags::zero) | xyOf(result >> 8)
                 | (((lhs ^ rhs ^ sum) >> 8) & Z80Flags::halfCarry)
                 | flagIf(((lhs ^ ~rhs) & (lhs ^ sum) & 0x8000) != 0,
                          Z80Flags::parityOverflow)
                 | flagIf(sum > 0xFFFF, Z80Flags::carry));

        return result;
    }

    std::uint16_t subtractWithCarry16(std::uint16_t lhs, std::uint16_t rhs)
    {
        auto difference = lhs - rhs - carryBit();
        auto result = static_cast<std::uint16_t>(difference);
        registers.memptr = static_cast<std::uint16_t>(lhs + 1);

        setFlags(flagIf((result & 0x8000) != 0, Z80Flags::sign)
                 | flagIf(result == 0, Z80Flags::zero) | xyOf(result >> 8)
                 | (((lhs ^ rhs ^ difference) >> 8) & Z80Flags::halfCarry)
                 | flagIf(((lhs ^ rhs) & (lhs ^ difference) & 0x8000) != 0,
                          Z80Flags::parityOverflow)
                 | Z80Flags::subtract | flagIf(difference < 0, Z80Flags::carry));

        return result;
    }

    // CB rotate and shift fields: RLC RRC RL RR SLA SRA SLL SRL. SLL is the
    // undocumented one, shifting a 1 into bit 0.
    std::uint8_t rotateOrShift(int operation, std::uint8_t value)
    {
        auto result = std::uint8_t {0};
        auto carryOut = false;

        switch (operation)
        {
            case 0:
                carryOut = (value & 0x80) != 0;
                result = static_cast<std::uint8_t>((value << 1) | (value >> 7));
                break;
            case 1:
                carryOut = (value & 0x01) != 0;
                result = static_cast<std::uint8_t>((value >> 1) | (value << 7));
                break;
            case 2:
                carryOut = (value & 0x80) != 0;
                result = static_cast<std::uint8_t>((value << 1) | carryBit());
                break;
            case 3:
                carryOut = (value & 0x01) != 0;
                result = static_cast<std::uint8_t>((value >> 1) | (carryBit() << 7));
                break;
            case 4:
                carryOut = (value & 0x80) != 0;
                result = static_cast<std::uint8_t>(value << 1);
                break;
            case 5:
                carryOut = (value & 0x01) != 0;
                result = static_cast<std::uint8_t>((value >> 1) | (value & 0x80));
                break;
            case 6:
                carryOut = (value & 0x80) != 0;
                result = static_cast<std::uint8_t>((value << 1) | 1);
                break;
            default:
                carryOut = (value & 0x01) != 0;
                result = static_cast<std::uint8_t>(value >> 1);
                break;
        }

        setFlags(signZeroXYParity(result) | flagIf(carryOut, Z80Flags::carry));
        return result;
    }

    // BIT n: Z and P/V set when the bit is clear, S only for a set bit 7, H
    // always set. Bits 3 and 5 come from `xySource`, which is the tested
    // register, or for a memory operand the high byte of MEMPTR.
    void testBit(int bit, std::uint8_t value, std::uint8_t xySource)
    {
        auto isSet = (value & (1 << bit)) != 0;

        setFlags(keptFlags(Z80Flags::carry) | Z80Flags::halfCarry | xyOf(xySource)
                 | flagIf(!isSet, Z80Flags::zero | Z80Flags::parityOverflow)
                 | flagIf(isSet && bit == 7, Z80Flags::sign));
    }

    // RLCA RRCA RLA RRA: the CB rotates on A, but S, Z and P/V stay.
    void rotateAccumulator(int operation)
    {
        auto kept =
            keptFlags(Z80Flags::sign | Z80Flags::zero | Z80Flags::parityOverflow);
        registers.a = rotateOrShift(operation, registers.a);
        setFlags(kept | xyOf(registers.a) | keptFlags(Z80Flags::carry));
    }

    // From the BCD rules: the correction depends on N, H, C and A, and the
    // new half carry on which way it went.
    void decimalAdjust()
    {
        auto value = registers.a;
        auto lowNibble = value & 0x0F;
        auto correction = 0;
        auto carryOut = registers.flag(Z80Flags::carry) || value > 0x99;
        auto halfIn = registers.flag(Z80Flags::halfCarry);
        auto isSubtract = registers.flag(Z80Flags::subtract);

        if (halfIn || lowNibble > 9)
            correction |= 0x06;

        if (carryOut)
            correction |= 0x60;

        auto halfOut = isSubtract ? (halfIn && lowNibble < 6) : lowNibble > 9;
        registers.a = static_cast<std::uint8_t>(isSubtract ? value - correction
                                                           : value + correction);

        setFlags(signZeroXYParity(registers.a) | keptFlags(Z80Flags::subtract)
                 | flagIf(halfOut, Z80Flags::halfCarry)
                 | flagIf(carryOut, Z80Flags::carry));
    }

    // SCF and CCF take bits 3 and 5 from A ORed with the flags, unless the
    // previous instruction wrote the flags, when they come from A alone: the
    // (Q xor F) | A rule.
    std::uint8_t carryInstructionXY() const
    {
        return xyOf((previousQ ^ registers.f) | registers.a);
    }

    void setCarryFlag()
    {
        setFlags(
            keptFlags(Z80Flags::sign | Z80Flags::zero | Z80Flags::parityOverflow)
            | carryInstructionXY() | Z80Flags::carry);
    }

    void complementCarryFlag()
    {
        auto carryIn = registers.flag(Z80Flags::carry);
        setFlags(
            keptFlags(Z80Flags::sign | Z80Flags::zero | Z80Flags::parityOverflow)
            | carryInstructionXY() | flagIf(carryIn, Z80Flags::halfCarry)
            | flagIf(!carryIn, Z80Flags::carry));
    }

    void complementAccumulator()
    {
        registers.a = static_cast<std::uint8_t>(~registers.a);
        setFlags(keptFlags(Z80Flags::sign | Z80Flags::zero | Z80Flags::parityOverflow
                           | Z80Flags::carry)
                 | xyOf(registers.a) | Z80Flags::halfCarry | Z80Flags::subtract);
    }

    // ---- Instruction dispatch --------------------------------------------

    // Fetches prefixes and the opcode, and runs the instruction. A run of DD
    // and FD prefixes counts 4 states each and only the last one applies. A
    // prefix counts as an instruction that wrote no flags, which loses Q for
    // a following SCF or CCF.
    int executeInstruction()
    {
        extraCycles = 0;
        index = Index::hl;

        auto opcode = fetchOpcode();
        auto prefixCycles = 0;

        while (opcode == 0xDD || opcode == 0xFD)
        {
            index = opcode == 0xDD ? Index::ix : Index::iy;
            prefixCycles += Z80Tables::prefixCycles;
            previousQ = 0;
            opcode = fetchOpcode();
        }

        auto cycles = 0;

        if (opcode == 0xCB)
            cycles = index == Index::hl ? executeBitPage() : executeIndexedBitPage();
        else if (opcode == 0xED)
        {
            index = Index::hl;
            cycles = executeExtendedPage();
        }
        else
            cycles = executeMain(opcode);

        return prefixCycles + cycles + extraCycles;
    }

    int executeMain(std::uint8_t opcode)
    {
        auto cycles = static_cast<int>(Z80Tables::cycles[opcode]);
        auto y = (opcode >> 3) & 7;
        auto z = opcode & 7;

        switch (opcode >> 6)
        {
            case 0:
                return executeFirstQuarter(y, z, cycles);
            case 1:
                executeLoad(y, z);
                return cycles;
            case 2:
                aluOperation(y, readOperand(z));
                return cycles;
            default:
                return executeLastQuarter(opcode, y, z, cycles);
        }
    }

    // A register operand, or for field 6 the (HL)/(IX+d) memory operand.
    std::uint8_t readOperand(int field)
    {
        if (field == 6)
            return read8(memoryOperandAddress());

        return getSubstituted(field);
    }

    // LD r,r' and HALT. With a memory operand, the other side is a plain
    // register: LD H,(IX+d) loads H, not IXH.
    void executeLoad(int destination, int source)
    {
        if (destination == 6 && source == 6)
        {
            registers.halted = true;
            return;
        }

        if (source == 6)
            setRegister(destination, read8(memoryOperandAddress()));
        else if (destination == 6)
            write8(memoryOperandAddress(), getRegister(source));
        else
            setSubstituted(destination, getSubstituted(source));
    }

    int executeFirstQuarter(int y, int z, int cycles)
    {
        auto pairField = y >> 1;
        auto isSecondHalf = (y & 1) != 0;

        switch (z)
        {
            case 0:
                return executeRelativeAndExchange(y, cycles);
            case 1:
                if (isSecondHalf)
                    setIndexValue(add16(indexValue(), getPair(pairField)));
                else
                    setPair(pairField, fetch16());
                return cycles;
            case 2:
                executeIndirectTransfer(pairField, isSecondHalf);
                return cycles;
            case 3:
            {
                auto delta = isSecondHalf ? -1 : 1;
                setPair(pairField,
                        static_cast<std::uint16_t>(getPair(pairField) + delta));
                return cycles;
            }
            case 4:
            case 5:
            {
                auto isIncrement = z == 4;

                if (y == 6)
                {
                    auto address = memoryOperandAddress();
                    auto value = read8(address);
                    write8(address,
                           isIncrement ? increment8(value) : decrement8(value));
                }
                else
                {
                    auto value = getSubstituted(y);
                    setSubstituted(
                        y, isIncrement ? increment8(value) : decrement8(value));
                }
                return cycles;
            }
            case 6:
                if (y == 6)
                {
                    auto address = memoryOperandAddress();

                    if (index != Index::hl)
                        extraCycles +=
                            Z80Tables::extraCyclesForDisplacementWithImmediate
                            - Z80Tables::extraCyclesForDisplacement;

                    write8(address, fetch8());
                }
                else
                    setSubstituted(y, fetch8());
                return cycles;
            default:
                executeAccumulatorOperation(y);
                return cycles;
        }
    }

    // NOP, EX AF,AF', DJNZ, JR, JR cc.
    int executeRelativeAndExchange(int y, int cycles)
    {
        switch (y)
        {
            case 0:
                return cycles;
            case 1:
            {
                auto af = registers.af();
                registers.setAF(registers.afAlternate);
                registers.afAlternate = af;
                return cycles;
            }
            case 2:
            {
                auto displacement = static_cast<std::int8_t>(fetch8());
                registers.b = static_cast<std::uint8_t>(registers.b - 1);

                if (registers.b == 0)
                    return cycles;

                jumpRelative(displacement);
                return cycles + Z80Tables::extraCyclesForRelativeJump;
            }
            case 3:
                jumpRelative(static_cast<std::int8_t>(fetch8()));
                return cycles;
            default:
            {
                auto displacement = static_cast<std::int8_t>(fetch8());

                if (!conditionHolds(y - 4))
                    return cycles;

                jumpRelative(displacement);
                return cycles + Z80Tables::extraCyclesForRelativeJump;
            }
        }
    }

    void jumpRelative(std::int8_t displacement)
    {
        jumpTo(static_cast<std::uint16_t>(registers.pc + displacement));
    }

    // 02 LD (BC),A  0A LD A,(BC)  12 LD (DE),A  1A LD A,(DE)
    // 22 LD (nn),HL 2A LD HL,(nn) 32 LD (nn),A  3A LD A,(nn)
    void executeIndirectTransfer(int pairField, bool isLoad)
    {
        switch (pairField)
        {
            case 0:
            case 1:
            {
                auto address = getPair(pairField);
                loadOrStoreAccumulator(address, isLoad);
                break;
            }
            case 2:
            {
                auto address = fetch16();
                registers.memptr = static_cast<std::uint16_t>(address + 1);

                if (isLoad)
                    setIndexValue(read16(address));
                else
                    write16(address, indexValue());
                break;
            }
            default:
                loadOrStoreAccumulator(fetch16(), isLoad);
                break;
        }
    }

    // A load sets MEMPTR to the address after; a store puts A in its high
    // byte instead.
    void loadOrStoreAccumulator(std::uint16_t address, bool isLoad)
    {
        auto next = static_cast<std::uint16_t>(address + 1);

        if (isLoad)
        {
            registers.a = read8(address);
            registers.memptr = next;
            return;
        }

        write8(address, registers.a);
        registers.memptr =
            static_cast<std::uint16_t>((registers.a << 8) | (next & 0xFF));
    }

    // RLCA RRCA RLA RRA DAA CPL SCF CCF.
    void executeAccumulatorOperation(int operation)
    {
        switch (operation)
        {
            case 0:
            case 1:
            case 2:
            case 3:
                rotateAccumulator(operation);
                break;
            case 4:
                decimalAdjust();
                break;
            case 5:
                complementAccumulator();
                break;
            case 6:
                setCarryFlag();
                break;
            default:
                complementCarryFlag();
                break;
        }
    }

    int executeLastQuarter(std::uint8_t opcode, int y, int z, int cycles)
    {
        auto pairField = y >> 1;
        auto isSecondHalf = (y & 1) != 0;

        switch (z)
        {
            case 0:
                if (!conditionHolds(y))
                    return cycles;

                jumpTo(pop());
                return cycles + Z80Tables::extraCyclesForReturn;
            case 1:
                if (isSecondHalf)
                    executeStackAndJump(pairField);
                else
                    setStackPair(pairField, pop());
                return cycles;
            case 2:
            {
                // MEMPTR takes the target whether or not the jump is taken.
                auto target = fetch16();
                registers.memptr = target;

                if (conditionHolds(y))
                    registers.pc = target;
                return cycles;
            }
            case 3:
                executeMiscellaneous(y);
                return cycles;
            case 4:
            {
                auto target = fetch16();
                registers.memptr = target;

                if (!conditionHolds(y))
                    return cycles;

                call(target);
                return cycles + Z80Tables::extraCyclesForCall;
            }
            case 5:
                if (isSecondHalf)
                    call(fetch16());
                else
                    push(getStackPair(pairField));
                return cycles;
            case 6:
                aluOperation(y, fetch8());
                return cycles;
            default:
                call(static_cast<std::uint16_t>(opcode & 0x38));
                return cycles;
        }
    }

    void call(std::uint16_t target)
    {
        push(registers.pc);
        jumpTo(target);
    }

    // C9 RET, D9 EXX, E9 JP (HL), F9 LD SP,HL.
    void executeStackAndJump(int pairField)
    {
        switch (pairField)
        {
            case 0:
                jumpTo(pop());
                break;
            case 1:
                exchangeAll();
                break;
            case 2:
                registers.pc = indexValue();
                break;
            default:
                registers.sp = indexValue();
                break;
        }
    }

    void exchangeAll()
    {
        auto bc = registers.bc();
        auto de = registers.de();
        auto hl = registers.hl();
        registers.setBC(registers.bcAlternate);
        registers.setDE(registers.deAlternate);
        registers.setHL(registers.hlAlternate);
        registers.bcAlternate = bc;
        registers.deAlternate = de;
        registers.hlAlternate = hl;
    }

    // C3 JP nn, D3 OUT (n),A, DB IN A,(n), E3 EX (SP),HL, EB EX DE,HL, F3 DI,
    // FB EI. CB is a prefix, dispatched before this.
    void executeMiscellaneous(int operation)
    {
        switch (operation)
        {
            case 0:
                jumpTo(fetch16());
                break;
            case 1:
                break;
            case 2:
            {
                auto low = fetch8();
                auto port = static_cast<std::uint16_t>((registers.a << 8) | low);
                output(port, registers.a);
                registers.memptr = static_cast<std::uint16_t>((registers.a << 8)
                                                              | ((low + 1) & 0xFF));
                break;
            }
            case 3:
            {
                auto port =
                    static_cast<std::uint16_t>((registers.a << 8) | fetch8());
                registers.a = input(port);
                registers.memptr = static_cast<std::uint16_t>(port + 1);
                break;
            }
            case 4:
            {
                auto top = read16(registers.sp);
                write16(registers.sp, indexValue());
                setIndexValue(top);
                registers.memptr = top;
                break;
            }
            case 5:
            {
                auto de = registers.de();
                registers.setDE(registers.hl());
                registers.setHL(de);
                break;
            }
            case 6:
                registers.iff1 = false;
                registers.iff2 = false;
                break;
            default:
                registers.iff1 = true;
                registers.iff2 = true;
                registers.interruptEnableDelay = true;
                break;
        }
    }

    // ---- CB page ---------------------------------------------------------

    // Rotates and shifts, BIT, RES and SET on a register or (HL).
    int executeBitPage()
    {
        auto opcode = fetchOpcode();
        auto operation = opcode >> 6;
        auto bit = (opcode >> 3) & 7;
        auto field = opcode & 7;
        auto isMemory = field == 6;
        auto address = registers.hl();
        auto value = isMemory ? read8(address) : getRegister(field);

        if (operation == 1)
        {
            auto xySource =
                isMemory ? static_cast<std::uint8_t>(registers.memptr >> 8) : value;
            testBit(bit, value, xySource);
            return isMemory ? 12 : 8;
        }

        auto result = modifyBits(operation, bit, value);

        if (isMemory)
            write8(address, result);
        else
            setRegister(field, result);

        return isMemory ? 15 : 8;
    }

    std::uint8_t modifyBits(int operation, int bit, std::uint8_t value)
    {
        switch (operation)
        {
            case 0:
                return rotateOrShift(bit, value);
            case 2:
                return static_cast<std::uint8_t>(value & ~(1 << bit));
            default:
                return static_cast<std::uint8_t>(value | (1 << bit));
        }
    }

    // DDCB d op and FDCB d op: the displacement comes before the opcode, and
    // neither is an M1 fetch. Every form works on (IX+d); the undocumented
    // ones with a register field other than 6 also copy the result there,
    // and BIT ignores the field. Bits 3 and 5 of BIT come from the address.
    int executeIndexedBitPage()
    {
        auto displacement = static_cast<std::int8_t>(fetch8());
        auto opcode = fetch8();
        auto address = static_cast<std::uint16_t>(indexValue() + displacement);
        registers.memptr = address;

        auto operation = opcode >> 6;
        auto bit = (opcode >> 3) & 7;
        auto field = opcode & 7;
        auto value = read8(address);

        if (operation == 1)
        {
            testBit(bit, value, static_cast<std::uint8_t>(address >> 8));
            return 16;
        }

        auto result = modifyBits(operation, bit, value);
        write8(address, result);

        if (field != 6)
            setRegister(field, result);

        return 19;
    }

    // ---- ED page ---------------------------------------------------------

    int executeExtendedPage()
    {
        auto opcode = fetchOpcode();
        auto y = (opcode >> 3) & 7;
        auto z = opcode & 7;

        if ((opcode & 0xC0) == 0x40)
            return executeExtendedMiscellaneous(y, z);

        if ((opcode & 0xE4) == 0xA0)
            return executeBlock(y, z);

        // Every other ED opcode is an 8-state no-op.
        return 8;
    }

    int executeExtendedMiscellaneous(int y, int z)
    {
        auto pairField = y >> 1;
        auto isSecondHalf = (y & 1) != 0;

        switch (z)
        {
            case 0:
            {
                // IN r,(C); ED 70 only sets the flags.
                auto port = registers.bc();
                auto value = input(port);
                registers.memptr = static_cast<std::uint16_t>(port + 1);

                if (y != 6)
                    setRegister(y, value);

                setFlags(signZeroXYParity(value) | keptFlags(Z80Flags::carry));
                return 12;
            }
            case 1:
            {
                // OUT (C),r; ED 71 puts 0 on the NMOS data bus.
                auto port = registers.bc();
                output(port, y == 6 ? std::uint8_t {0} : getRegister(y));
                registers.memptr = static_cast<std::uint16_t>(port + 1);
                return 12;
            }
            case 2:
            {
                auto hl = registers.hl();
                auto operand = getPair(pairField);
                registers.setHL(isSecondHalf ? addWithCarry16(hl, operand)
                                             : subtractWithCarry16(hl, operand));
                return 15;
            }
            case 3:
            {
                auto address = fetch16();
                registers.memptr = static_cast<std::uint16_t>(address + 1);

                if (isSecondHalf)
                    setPair(pairField, read16(address));
                else
                    write16(address, getPair(pairField));
                return 20;
            }
            case 4:
            {
                registers.a = subtract8(0, registers.a, 0);
                return 8;
            }
            case 5:
                // RETN, and RETI (ED 4D), both copy IFF2 back to IFF1.
                registers.iff1 = registers.iff2;
                jumpTo(pop());
                return 14;
            case 6:
                registers.interruptMode = interruptModeFor(y);
                return 8;
            default:
                return executeSpecialRegisters(y);
        }
    }

    // IM fields: 0 and 1 give mode 0, 2 mode 1, 3 mode 2, mirrored at 4-7.
    static std::uint8_t interruptModeFor(int y)
    {
        switch (y & 3)
        {
            case 2:
                return 1;
            case 3:
                return 2;
            default:
                return 0;
        }
    }

    // LD I,A  LD R,A  LD A,I  LD A,R  RRD  RLD, then two no-ops.
    int executeSpecialRegisters(int y)
    {
        switch (y)
        {
            case 0:
                registers.i = registers.a;
                return 9;
            case 1:
                registers.r = registers.a;
                return 9;
            case 2:
            case 3:
                registers.a = y == 2 ? registers.i : registers.r;
                setFlags(signZeroXY(registers.a) | keptFlags(Z80Flags::carry)
                         | flagIf(registers.iff2, Z80Flags::parityOverflow));
                registers.interruptClearsParity = true;
                return 9;
            case 4:
            case 5:
            {
                auto address = registers.hl();
                auto value = read8(address);
                auto accumulator = registers.a;

                if (y == 4)
                {
                    write8(address,
                           static_cast<std::uint8_t>((accumulator << 4)
                                                     | (value >> 4)));
                    registers.a = static_cast<std::uint8_t>((accumulator & 0xF0)
                                                            | (value & 0x0F));
                }
                else
                {
                    write8(address,
                           static_cast<std::uint8_t>((value << 4)
                                                     | (accumulator & 0x0F)));
                    registers.a = static_cast<std::uint8_t>((accumulator & 0xF0)
                                                            | (value >> 4));
                }

                registers.memptr = static_cast<std::uint16_t>(address + 1);
                setFlags(signZeroXYParity(registers.a) | keptFlags(Z80Flags::carry));
                return 18;
            }
            default:
                return 8;
        }
    }

    // LDI CPI INI OUTI (y 4), the D forms (y 5) and the repeating forms (y 6
    // and 7). One call is one iteration: a repeating instruction that has
    // more to do moves PC back onto itself, so interrupts can come between
    // iterations, and costs five more states.
    int executeBlock(int y, int z)
    {
        auto step = (y & 1) == 0 ? 1 : -1;
        auto repeats = y >= 6;

        switch (z)
        {
            case 0:
                return blockLoad(step, repeats);
            case 1:
                return blockCompare(step, repeats);
            case 2:
                return blockInput(step, repeats);
            default:
                return blockOutput(step, repeats);
        }
    }

    // While a block instruction repeats, bits 3 and 5 come from the high byte
    // of its own address, and MEMPTR points one past its first byte.
    void repeatBlockInstruction()
    {
        registers.pc = static_cast<std::uint16_t>(registers.pc - 2);
        registers.memptr = static_cast<std::uint16_t>(registers.pc + 1);
        setFlags((registers.f & ~Z80Flags::undocumented) | xyOf(registers.pc >> 8));
    }

    int blockLoad(int step, bool repeats)
    {
        auto value = read8(registers.hl());
        write8(registers.de(), value);
        registers.setHL(static_cast<std::uint16_t>(registers.hl() + step));
        registers.setDE(static_cast<std::uint16_t>(registers.de() + step));
        registers.setBC(static_cast<std::uint16_t>(registers.bc() - 1));

        auto sum = value + registers.a;
        auto moreToDo = registers.bc() != 0;
        setFlags(keptFlags(Z80Flags::sign | Z80Flags::zero | Z80Flags::carry)
                 | (sum & Z80Flags::x) | ((sum & 0x02) << 4)
                 | flagIf(moreToDo, Z80Flags::parityOverflow));

        if (!repeats || !moreToDo)
            return 16;

        repeatBlockInstruction();
        return 16 + Z80Tables::extraCyclesForBlockRepeat;
    }

    int blockCompare(int step, bool repeats)
    {
        auto value = read8(registers.hl());
        auto difference = static_cast<std::uint8_t>(registers.a - value);
        auto halfCarry = (registers.a ^ value ^ difference) & Z80Flags::halfCarry;
        registers.setHL(static_cast<std::uint16_t>(registers.hl() + step));
        registers.setBC(static_cast<std::uint16_t>(registers.bc() - 1));
        registers.memptr = static_cast<std::uint16_t>(registers.memptr + step);

        auto adjusted = difference - (halfCarry != 0 ? 1 : 0);
        auto moreToDo = registers.bc() != 0;
        setFlags(keptFlags(Z80Flags::carry)
                 | (signZeroXY(difference) & ~Z80Flags::undocumented) | halfCarry
                 | Z80Flags::subtract | (adjusted & Z80Flags::x)
                 | ((adjusted & 0x02) << 4)
                 | flagIf(moreToDo, Z80Flags::parityOverflow));

        if (!repeats || !moreToDo || difference == 0)
            return 16;

        repeatBlockInstruction();
        return 16 + Z80Tables::extraCyclesForBlockRepeat;
    }

    // The block I/O flags: S, Z, 3 and 5 from the decremented B, N from bit 7
    // of the byte moved, H and C from the carry out of `byte + k` (k is C
    // stepped for input, L after the step for output), and P/V the parity of
    // ((byte + k) & 7) xor B.
    void setBlockIOFlags(std::uint8_t value, int k)
    {
        auto total = value + k;

        setFlags(
            signZeroXY(registers.b) | flagIf((value & 0x80) != 0, Z80Flags::subtract)
            | flagIf(total > 0xFF, Z80Flags::halfCarry | Z80Flags::carry)
            | (signZeroXYParity(static_cast<std::uint8_t>((total & 7) ^ registers.b))
               & Z80Flags::parityOverflow));
    }

    // A repeating block I/O instruction also changes P/V and H as it moves
    // PC back, by rules found from the silicon.
    void repeatBlockIO(std::uint8_t value)
    {
        repeatBlockInstruction();

        auto flags = static_cast<int>(registers.f);
        auto b = static_cast<int>(registers.b);
        auto oddParity = [](int bits)
        { return !Z80Tables::hasEvenParity(static_cast<std::uint8_t>(bits & 7)); };

        if ((flags & Z80Flags::carry) != 0)
        {
            auto adjusted = (value & 0x80) != 0 ? b - 1 : b + 1;
            auto halfCarry =
                (value & 0x80) != 0 ? (b & 0x0F) == 0x00 : (b & 0x0F) == 0x0F;

            if (oddParity(adjusted))
                flags ^= Z80Flags::parityOverflow;

            flags = (flags & ~Z80Flags::halfCarry)
                    | flagIf(halfCarry, Z80Flags::halfCarry);
        }
        else if (oddParity(b))
            flags ^= Z80Flags::parityOverflow;

        setFlags(flags);
    }

    int blockInput(int step, bool repeats)
    {
        auto port = registers.bc();
        auto value = input(port);
        registers.memptr = static_cast<std::uint16_t>(port + step);
        write8(registers.hl(), value);
        registers.b = static_cast<std::uint8_t>(registers.b - 1);
        registers.setHL(static_cast<std::uint16_t>(registers.hl() + step));

        setBlockIOFlags(value, (registers.c + step) & 0xFF);

        if (!repeats || registers.b == 0)
            return 16;

        repeatBlockIO(value);
        return 16 + Z80Tables::extraCyclesForBlockRepeat;
    }

    int blockOutput(int step, bool repeats)
    {
        auto value = read8(registers.hl());
        registers.b = static_cast<std::uint8_t>(registers.b - 1);
        auto port = registers.bc();
        output(port, value);
        registers.memptr = static_cast<std::uint16_t>(port + step);
        registers.setHL(static_cast<std::uint16_t>(registers.hl() + step));

        setBlockIOFlags(value, registers.l);

        if (!repeats || registers.b == 0)
            return 16;

        repeatBlockIO(value);
        return 16 + Z80Tables::extraCyclesForBlockRepeat;
    }

    Bus& bus;
    Index index = Index::hl;
    int extraCycles = 0;
    std::uint8_t previousQ = 0;
};
} // namespace Emulate::CPU
