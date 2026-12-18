#pragma once

#include "I8080Bus.h"
#include "I8080Registers.h"
#include "I8080Tables.h"

#include <cstdint>

namespace Emulate::CPU
{
// An Intel 8080, instruction-accurate with datasheet clock-state counts.
//
// Interrupts follow the INT/INTA protocol: requestInterrupt() holds the line
// with the single-byte instruction the interrupting device puts on the data
// bus (normally an RST). The request is acknowledged, and cleared, when the
// CPU accepts it: at an instruction boundary, with interrupts enabled, and
// not straight after EI. Accepting it disables interrupts and leaves HLT.
template <I8080Bus Bus>
class I8080
{
public:
    explicit I8080(Bus& busToUse)
        : bus(busToUse)
    {
    }

    static constexpr std::uint8_t rstOpcode(int vector)
    {
        return static_cast<std::uint8_t>(0xC7 | ((vector & 7) << 3));
    }

    // RESET clears the program counter, INTE and HLT; the other registers
    // keep whatever they held, as on the chip.
    void reset()
    {
        registers.pc = 0;
        registers.interruptsEnabled = false;
        registers.interruptEnableDelay = false;
        registers.halted = false;
        registers.interruptRequested = false;
    }

    void requestInterrupt(std::uint8_t opcode = rstOpcode(7))
    {
        registers.interruptRequested = true;
        registers.interruptOpcode = opcode;
    }

    void clearInterruptRequest() { registers.interruptRequested = false; }

    bool isHalted() const { return registers.halted; }

    // Runs one instruction, or accepts a pending interrupt, and returns the
    // clock states it took. While halted with no interrupt to take, it idles
    // for four states.
    int step()
    {
        if (canAcceptInterrupt())
            return acceptInterrupt();

        registers.interruptEnableDelay = false;

        if (registers.halted)
            return haltedIdleCycles;

        return execute(fetch8());
    }

    // Runs whole instructions until at least cycleBudget states are used and
    // returns the count, which can overshoot by part of one instruction. A
    // CPU halted with no interrupt it can take uses up the rest of the budget.
    int run(int cycleBudget)
    {
        auto used = 0;

        while (used < cycleBudget)
        {
            if (registers.halted && !canAcceptInterrupt())
                return cycleBudget;

            used += step();
        }

        return used;
    }

    I8080Registers registers;

private:
    static constexpr int haltedIdleCycles = 4;

    enum Condition
    {
        notZero,
        isZero,
        noCarry,
        isCarry,
        parityOdd,
        parityEven,
        plus,
        minus
    };

    bool canAcceptInterrupt() const
    {
        return registers.interruptRequested && registers.interruptsEnabled
               && !registers.interruptEnableDelay;
    }

    int acceptInterrupt()
    {
        registers.interruptRequested = false;
        registers.interruptsEnabled = false;
        registers.halted = false;
        return execute(registers.interruptOpcode);
    }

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

    // Register fields in opcodes: 0 B, 1 C, 2 D, 3 E, 4 H, 5 L, 6 M, 7 A.
    std::uint8_t getRegister(int index)
    {
        switch (index)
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
            case 6:
                return read8(registers.hl());
            default:
                return registers.a;
        }
    }

    void setRegister(int index, std::uint8_t value)
    {
        switch (index)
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
            case 6:
                write8(registers.hl(), value);
                break;
            default:
                registers.a = value;
                break;
        }
    }

    // Register pair fields: 0 BC, 1 DE, 2 HL, 3 SP.
    std::uint16_t getPair(int index) const
    {
        switch (index)
        {
            case 0:
                return registers.bc();
            case 1:
                return registers.de();
            case 2:
                return registers.hl();
            default:
                return registers.sp;
        }
    }

    void setPair(int index, std::uint16_t value)
    {
        switch (index)
        {
            case 0:
                registers.setBC(value);
                break;
            case 1:
                registers.setDE(value);
                break;
            case 2:
                registers.setHL(value);
                break;
            default:
                registers.sp = value;
                break;
        }
    }

    bool conditionHolds(int condition) const
    {
        switch (condition)
        {
            case notZero:
                return !registers.flag(I8080Flags::zero);
            case isZero:
                return registers.flag(I8080Flags::zero);
            case noCarry:
                return !registers.flag(I8080Flags::carry);
            case isCarry:
                return registers.flag(I8080Flags::carry);
            case parityOdd:
                return !registers.flag(I8080Flags::parity);
            case parityEven:
                return registers.flag(I8080Flags::parity);
            case plus:
                return !registers.flag(I8080Flags::sign);
            default:
                return registers.flag(I8080Flags::sign);
        }
    }

    static std::uint8_t flagIf(bool condition, std::uint8_t mask)
    {
        return condition ? mask : std::uint8_t {0};
    }

    static std::uint8_t signZeroParity(std::uint8_t value)
    {
        return I8080Tables::signZeroParity[value];
    }

    void setFlags(std::uint8_t flags)
    {
        registers.f = static_cast<std::uint8_t>(flags | I8080Flags::alwaysOne);
    }

    bool carry() const { return registers.flag(I8080Flags::carry); }
    int carryBit() const { return registers.f & I8080Flags::carry; }

    // Subtraction on the 8080 is addition of the complement with the carry
    // inverted, which also defines its auxiliary carry.
    std::uint8_t add(std::uint8_t lhs, std::uint8_t rhs, int carryIn)
    {
        auto sum = lhs + rhs + carryIn;
        auto result = static_cast<std::uint8_t>(sum);

        setFlags(signZeroParity(result)
                 | flagIf(((lhs ^ rhs ^ sum) & 0x10) != 0, I8080Flags::auxCarry)
                 | flagIf(sum > 0xFF, I8080Flags::carry));

        return result;
    }

    std::uint8_t subtract(std::uint8_t lhs, std::uint8_t rhs, int borrowIn)
    {
        auto result = add(lhs, static_cast<std::uint8_t>(~rhs), borrowIn == 0);
        registers.f ^= I8080Flags::carry;
        return result;
    }

    void andWithA(std::uint8_t value)
    {
        auto auxCarry = ((registers.a | value) & 0x08) != 0;
        registers.a &= value;
        setFlags(signZeroParity(registers.a)
                 | flagIf(auxCarry, I8080Flags::auxCarry));
    }

    void xorWithA(std::uint8_t value)
    {
        registers.a ^= value;
        setFlags(signZeroParity(registers.a));
    }

    void orWithA(std::uint8_t value)
    {
        registers.a |= value;
        setFlags(signZeroParity(registers.a));
    }

    // ALU operation fields: ADD ADC SUB SBB ANA XRA ORA CMP.
    void aluOperation(int operation, std::uint8_t value)
    {
        switch (operation)
        {
            case 0:
                registers.a = add(registers.a, value, 0);
                break;
            case 1:
                registers.a = add(registers.a, value, carryBit());
                break;
            case 2:
                registers.a = subtract(registers.a, value, 0);
                break;
            case 3:
                registers.a = subtract(registers.a, value, carryBit());
                break;
            case 4:
                andWithA(value);
                break;
            case 5:
                xorWithA(value);
                break;
            case 6:
                orWithA(value);
                break;
            default:
                subtract(registers.a, value, 0);
                break;
        }
    }

    std::uint8_t increment(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value + 1);
        setFlags((registers.f & I8080Flags::carry) | signZeroParity(result)
                 | flagIf((result & 0x0F) == 0, I8080Flags::auxCarry));
        return result;
    }

    std::uint8_t decrement(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value - 1);
        setFlags((registers.f & I8080Flags::carry) | signZeroParity(result)
                 | flagIf((result & 0x0F) != 0x0F, I8080Flags::auxCarry));
        return result;
    }

    void decimalAdjust()
    {
        auto low = registers.a & 0x0F;
        auto high = registers.a >> 4;
        auto correction = 0;
        auto carryOut = carry();

        if (registers.flag(I8080Flags::auxCarry) || low > 9)
            correction |= 0x06;

        if (carryOut || high > 9 || (high >= 9 && low > 9))
        {
            correction |= 0x60;
            carryOut = true;
        }

        registers.a = add(registers.a, static_cast<std::uint8_t>(correction), 0);
        setCarry(carryOut);
    }

    void setCarry(bool value)
    {
        registers.f = static_cast<std::uint8_t>((registers.f & ~I8080Flags::carry)
                                                | flagIf(value, I8080Flags::carry));
    }

    void rotateLeft()
    {
        auto bit7 = registers.a >> 7;
        registers.a = static_cast<std::uint8_t>((registers.a << 1) | bit7);
        setCarry(bit7 != 0);
    }

    void rotateRight()
    {
        auto bit0 = registers.a & 1;
        registers.a = static_cast<std::uint8_t>((registers.a >> 1) | (bit0 << 7));
        setCarry(bit0 != 0);
    }

    void rotateLeftThroughCarry()
    {
        auto bit7 = registers.a >> 7;
        registers.a = static_cast<std::uint8_t>((registers.a << 1) | carryBit());
        setCarry(bit7 != 0);
    }

    void rotateRightThroughCarry()
    {
        auto bit0 = registers.a & 1;
        registers.a =
            static_cast<std::uint8_t>((registers.a >> 1) | (carryBit() << 7));
        setCarry(bit0 != 0);
    }

    void addToHL(std::uint16_t value)
    {
        auto sum = registers.hl() + value;
        registers.setHL(static_cast<std::uint16_t>(sum));
        setCarry(sum > 0xFFFF);
    }

    void exchangeTopOfStackWithHL()
    {
        auto top = read16(registers.sp);
        write16(registers.sp, registers.hl());
        registers.setHL(top);
    }

    void exchangeDEWithHL()
    {
        auto de = registers.de();
        registers.setDE(registers.hl());
        registers.setHL(de);
    }

    void call(std::uint16_t target)
    {
        push(registers.pc);
        registers.pc = target;
    }

    int conditionalJump(int condition, int cycles)
    {
        auto target = fetch16();

        if (conditionHolds(condition))
            registers.pc = target;

        return cycles;
    }

    int conditionalCall(int condition, int cycles)
    {
        auto target = fetch16();

        if (!conditionHolds(condition))
            return cycles;

        call(target);
        return cycles + I8080Tables::extraCyclesWhenTaken;
    }

    int conditionalReturn(int condition, int cycles)
    {
        if (!conditionHolds(condition))
            return cycles;

        registers.pc = pop();
        return cycles + I8080Tables::extraCyclesWhenTaken;
    }

    int execute(std::uint8_t opcode)
    {
        auto cycles = static_cast<int>(I8080Tables::cycles[opcode]);
        auto destination = (opcode >> 3) & 7;
        auto source = opcode & 7;
        auto pair = (opcode >> 4) & 3;

        if (opcode == 0x76)
        {
            registers.halted = true;
            return cycles;
        }

        if ((opcode & 0xC0) == 0x40)
        {
            setRegister(destination, getRegister(source));
            return cycles;
        }

        if ((opcode & 0xC0) == 0x80)
        {
            aluOperation(destination, getRegister(source));
            return cycles;
        }

        if ((opcode & 0xC0) == 0x00)
            return executeLowQuarter(opcode, destination, pair, cycles);

        return executeHighQuarter(opcode, destination, pair, cycles);
    }

    int executeLowQuarter(std::uint8_t opcode, int destination, int pair, int cycles)
    {
        switch (opcode & 7)
        {
            case 0:
                return cycles;
            case 1:
                if ((opcode & 0x08) == 0)
                    setPair(pair, fetch16());
                else
                    addToHL(getPair(pair));
                return cycles;
            case 2:
                executeIndirectTransfer(opcode, pair);
                return cycles;
            case 3:
                if ((opcode & 0x08) == 0)
                    setPair(pair, static_cast<std::uint16_t>(getPair(pair) + 1));
                else
                    setPair(pair, static_cast<std::uint16_t>(getPair(pair) - 1));
                return cycles;
            case 4:
                setRegister(destination, increment(getRegister(destination)));
                return cycles;
            case 5:
                setRegister(destination, decrement(getRegister(destination)));
                return cycles;
            case 6:
                setRegister(destination, fetch8());
                return cycles;
            default:
                executeAccumulatorOperation(destination);
                return cycles;
        }
    }

    // 02 STAX B, 0A LDAX B, 12 STAX D, 1A LDAX D, 22 SHLD, 2A LHLD, 32 STA, 3A LDA.
    void executeIndirectTransfer(std::uint8_t opcode, int pair)
    {
        auto isLoad = (opcode & 0x08) != 0;

        switch (pair)
        {
            case 0:
            case 1:
            {
                auto address = getPair(pair);

                if (isLoad)
                    registers.a = read8(address);
                else
                    write8(address, registers.a);
                break;
            }
            case 2:
            {
                auto address = fetch16();

                if (isLoad)
                    registers.setHL(read16(address));
                else
                    write16(address, registers.hl());
                break;
            }
            default:
            {
                auto address = fetch16();

                if (isLoad)
                    registers.a = read8(address);
                else
                    write8(address, registers.a);
                break;
            }
        }
    }

    // RLC RRC RAL RAR DAA CMA STC CMC.
    void executeAccumulatorOperation(int operation)
    {
        switch (operation)
        {
            case 0:
                rotateLeft();
                break;
            case 1:
                rotateRight();
                break;
            case 2:
                rotateLeftThroughCarry();
                break;
            case 3:
                rotateRightThroughCarry();
                break;
            case 4:
                decimalAdjust();
                break;
            case 5:
                registers.a = static_cast<std::uint8_t>(~registers.a);
                break;
            case 6:
                setCarry(true);
                break;
            default:
                setCarry(!carry());
                break;
        }
    }

    int executeHighQuarter(std::uint8_t opcode,
                           int destination,
                           int pair,
                           int cycles)
    {
        switch (opcode & 7)
        {
            case 0:
                return conditionalReturn(destination, cycles);
            case 1:
                executeStackAndReturn(opcode, pair);
                return cycles;
            case 2:
                return conditionalJump(destination, cycles);
            case 3:
                executeMiscellaneous(destination);
                return cycles;
            case 4:
                return conditionalCall(destination, cycles);
            case 5:
                if ((opcode & 0x08) == 0)
                    push(pair == 3 ? registers.psw() : getPair(pair));
                else
                    call(fetch16());
                return cycles;
            case 6:
                aluOperation(destination, fetch8());
                return cycles;
            default:
                call(static_cast<std::uint16_t>(opcode & 0x38));
                return cycles;
        }
    }

    // C1 POP B, C9 RET, D1 POP D, D9 RET*, E1 POP H, E9 PCHL, F1 POP PSW, F9 SPHL.
    void executeStackAndReturn(std::uint8_t opcode, int pair)
    {
        if ((opcode & 0x08) == 0)
        {
            if (pair == 3)
                registers.setPSW(pop());
            else
                setPair(pair, pop());

            return;
        }

        switch (pair)
        {
            case 0:
            case 1:
                registers.pc = pop();
                break;
            case 2:
                registers.pc = registers.hl();
                break;
            default:
                registers.sp = registers.hl();
                break;
        }
    }

    // C3 JMP, CB JMP*, D3 OUT, DB IN, E3 XTHL, EB XCHG, F3 DI, FB EI.
    void executeMiscellaneous(int operation)
    {
        switch (operation)
        {
            case 0:
            case 1:
                registers.pc = fetch16();
                break;
            case 2:
                bus.out(fetch8(), registers.a);
                break;
            case 3:
                registers.a = static_cast<std::uint8_t>(bus.in(fetch8()));
                break;
            case 4:
                exchangeTopOfStackWithHL();
                break;
            case 5:
                exchangeDEWithHL();
                break;
            case 6:
                registers.interruptsEnabled = false;
                break;
            default:
                registers.interruptsEnabled = true;
                registers.interruptEnableDelay = true;
                break;
        }
    }

    Bus& bus;
};
} // namespace Emulate::CPU
