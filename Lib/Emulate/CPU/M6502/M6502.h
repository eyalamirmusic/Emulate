#pragma once

#include "M6502Bus.h"
#include "M6502Registers.h"

#include <cstdint>

namespace Emulate::CPU
{
// The addressing modes that take an operand from memory. Outside the class
// template so the opcode table can name them with `using enum`.
enum class M6502AddressMode
{
    zeroPage,
    zeroPageX,
    zeroPageY,
    absolute,
    absoluteX,
    absoluteY,
    indirectX,
    indirectY
};

// A MOS 6502 (NMOS), cycle-exact at the bus: every clock cycle is one read8
// or write8 call, in the order the chip makes them, dummy accesses included
// (the re-read of the next opcode by one-byte instructions, the read of the
// unfixed address by indexed modes, the write-back of the old value by
// read-modify-write instructions, the stack reads of RTS, PLA and the
// rest). The documented instructions, the stable undocumented ones exactly,
// and the unstable ones as the chip most often behaves:
//
// - ANE (8B) and LXA (AB) use the magic constant EE.
// - SHA, SHX, SHY and TAS store the register value ANDed with the high byte
//   of the base address plus one, and when indexing crosses a page that
//   value also replaces the high byte of the target address.
// - The JAM opcodes stop the CPU, which then keeps reading FFFF until RESET.
//
// Decimal mode follows the NMOS chip: ADC sets Z from the binary sum and N
// and V from the intermediate result, SBC sets every flag from the binary
// difference, and ARR has its own decimal fix-up.
//
// Interrupts are polled where the chip polls them: before the last cycle of
// each instruction, so a line changed by a bus access is seen if that access
// is not the instruction's last. A taken branch that stays in its page does
// not poll before its last cycle, delaying an interrupt by one instruction,
// and the I flag change of CLI, SEI and PLP lands after the poll, while
// RTI's lands before it. NMI is edge triggered and latched. An NMI that
// arrives before BRK or an IRQ pushes the status byte takes over the
// sequence's vector (a BRK keeps B set in the pushed byte). The interrupt
// sequence itself does not poll, so the handler's first instruction always
// runs.
template <M6502Bus Bus>
class M6502
{
public:
    static constexpr std::uint16_t nmiVector = 0xFFFA;
    static constexpr std::uint16_t resetVector = 0xFFFC;
    static constexpr std::uint16_t irqVector = 0xFFFE;

    explicit M6502(Bus& busToUse)
        : bus(busToUse)
    {
    }

    // Pulses RESET: the next step() runs the seven-cycle reset sequence,
    // which reads the stack three times without writing (S drops by 3), sets
    // I and loads PC from FFFC. A, X, Y and the other flags keep their values,
    // as on the NMOS chip.
    void reset()
    {
        registers.resetPending = true;
        registers.jammed = false;
        registers.interruptPending = false;
        registers.nmiPending = false;
    }

    // IRQ is level triggered: it is taken while asserted and I is clear.
    void setIrqLine(bool asserted) { registers.irqLine = asserted; }

    // NMI is edge triggered: asserting it latches one interrupt.
    void setNmiLine(bool asserted)
    {
        if (asserted && !registers.nmiLine)
            registers.nmiPending = true;

        registers.nmiLine = asserted;
    }

    // SO (set overflow): asserting it sets V.
    void setOverflowLine(bool asserted)
    {
        if (asserted && !registers.overflowLine)
            registers.p |= M6502Flags::overflow;

        registers.overflowLine = asserted;
    }

    bool isJammed() const { return registers.jammed; }

    // Runs one instruction, or the reset or interrupt sequence when one is
    // due, and returns the cycles (bus accesses) it took. A jammed CPU reads
    // FFFF for one cycle.
    int step()
    {
        cycles = 0;

        if (registers.resetPending)
            resetSequence();
        else if (registers.jammed)
            readWithoutPoll(0xFFFF);
        else if (registers.interruptPending)
            interruptSequence(false);
        else
            execute(fetch());

        return cycles;
    }

    // Runs whole instructions until at least cycleBudget cycles are used and
    // returns the count, which can overshoot by part of one instruction. A
    // jammed CPU uses up the rest of the budget.
    int run(int cycleBudget)
    {
        auto used = 0;

        while (used < cycleBudget)
        {
            if (registers.jammed && !registers.resetPending)
                return cycleBudget;

            used += step();
        }

        return used;
    }

    M6502Registers registers;

private:
    using Mode = M6502AddressMode;

    // Reads add the dummy read of the unfixed address only when indexing
    // crosses a page; writes and read-modify-writes always make it.
    enum class Access
    {
        read,
        write
    };

    using ReadOperation = void (M6502::*)(std::uint8_t);
    using ModifyOperation = std::uint8_t (M6502::*)(std::uint8_t);

    // The chip polls its interrupt inputs during every cycle and acts on the
    // poll made before an instruction's last cycle. Polling before each
    // access leaves exactly that result when the instruction ends.
    void poll()
    {
        registers.interruptPending =
            registers.nmiPending
            || (registers.irqLine && !registers.flag(M6502Flags::interruptDisable));
    }

    std::uint8_t read(std::uint16_t address)
    {
        poll();
        return readWithoutPoll(address);
    }

    std::uint8_t readWithoutPoll(std::uint16_t address)
    {
        ++cycles;
        return static_cast<std::uint8_t>(bus.read8(address));
    }

    void write(std::uint16_t address, std::uint8_t value)
    {
        poll();
        ++cycles;
        bus.write8(address, value);
    }

    std::uint8_t fetch() { return read(registers.pc++); }

    std::uint16_t fetch16()
    {
        auto low = fetch();
        auto high = fetch();
        return makeAddress(low, high);
    }

    static std::uint16_t makeAddress(int low, int high)
    {
        return static_cast<std::uint16_t>(((high & 0xFF) << 8) | (low & 0xFF));
    }

    std::uint16_t stackAddress() const
    {
        return static_cast<std::uint16_t>(0x0100 | registers.s);
    }

    void push(std::uint8_t value)
    {
        write(stackAddress(), value);
        --registers.s;
    }

    // The cycle before a pull reads the stack at S, then S steps up.
    void skipStackRead()
    {
        read(stackAddress());
        ++registers.s;
    }

    // Base plus an 8-bit index, with the dummy read of the address before
    // the high byte is fixed.
    std::uint16_t indexed(std::uint16_t base, std::uint8_t index, Access access)
    {
        auto low = (base & 0xFF) + index;
        auto crossed = low > 0xFF;

        if (crossed || access == Access::write)
            read(makeAddress(low, base >> 8));

        return static_cast<std::uint16_t>(base + index);
    }

    std::uint16_t zeroPagePointer(std::uint8_t pointer)
    {
        auto low = read(pointer);
        auto high = read(static_cast<std::uint8_t>(pointer + 1));
        return makeAddress(low, high);
    }

    // Runs the cycles before the operand access and returns its address.
    template <Mode mode>
    std::uint16_t addressFor(Access access)
    {
        auto& r = registers;

        if constexpr (mode == Mode::zeroPage)
        {
            return fetch();
        }
        else if constexpr (mode == Mode::zeroPageX || mode == Mode::zeroPageY)
        {
            auto base = fetch();
            read(base);
            auto index = mode == Mode::zeroPageX ? r.x : r.y;
            return static_cast<std::uint8_t>(base + index);
        }
        else if constexpr (mode == Mode::absolute)
        {
            return fetch16();
        }
        else if constexpr (mode == Mode::absoluteX)
        {
            return indexed(fetch16(), r.x, access);
        }
        else if constexpr (mode == Mode::absoluteY)
        {
            return indexed(fetch16(), r.y, access);
        }
        else if constexpr (mode == Mode::indirectX)
        {
            auto pointer = fetch();
            read(pointer);
            return zeroPagePointer(static_cast<std::uint8_t>(pointer + r.x));
        }
        else
        {
            return indexed(zeroPagePointer(fetch()), r.y, access);
        }
    }

    template <ReadOperation operation>
    void immediate()
    {
        (this->*operation)(fetch());
    }

    template <Mode mode, ReadOperation operation>
    void readFrom()
    {
        (this->*operation)(read(addressFor<mode>(Access::read)));
    }

    template <Mode mode>
    void storeTo(std::uint8_t value)
    {
        write(addressFor<mode>(Access::write), value);
    }

    // Read, write the old value back (a dummy write the NMOS chip makes),
    // then write the result.
    template <Mode mode, ModifyOperation operation>
    void modify()
    {
        auto address = addressFor<mode>(Access::write);
        auto value = read(address);
        write(address, value);
        write(address, (this->*operation)(value));
    }

    template <ModifyOperation operation>
    void modifyAccumulator()
    {
        read(registers.pc);
        registers.a = (this->*operation)(registers.a);
    }

    // Every one-byte instruction re-reads the next opcode without using it.
    void implied() { read(registers.pc); }

    void setZeroNegative(std::uint8_t value)
    {
        registers.setFlag(M6502Flags::zero, value == 0);
        registers.setFlag(M6502Flags::negative, (value & 0x80) != 0);
    }

    std::uint8_t carryIn() const { return registers.p & M6502Flags::carry; }

    void lda(std::uint8_t value)
    {
        registers.a = value;
        setZeroNegative(value);
    }

    void ldx(std::uint8_t value)
    {
        registers.x = value;
        setZeroNegative(value);
    }

    void ldy(std::uint8_t value)
    {
        registers.y = value;
        setZeroNegative(value);
    }

    void lax(std::uint8_t value)
    {
        registers.a = value;
        registers.x = value;
        setZeroNegative(value);
    }

    void ora(std::uint8_t value)
    {
        lda(static_cast<std::uint8_t>(registers.a | value));
    }

    void andWithA(std::uint8_t value)
    {
        lda(static_cast<std::uint8_t>(registers.a & value));
    }

    void eor(std::uint8_t value)
    {
        lda(static_cast<std::uint8_t>(registers.a ^ value));
    }

    void bit(std::uint8_t value)
    {
        registers.setFlag(M6502Flags::zero, (registers.a & value) == 0);
        registers.setFlag(M6502Flags::negative, (value & 0x80) != 0);
        registers.setFlag(M6502Flags::overflow, (value & 0x40) != 0);
    }

    void compare(std::uint8_t reg, std::uint8_t value)
    {
        registers.setFlag(M6502Flags::carry, reg >= value);
        setZeroNegative(static_cast<std::uint8_t>(reg - value));
    }

    void cmp(std::uint8_t value) { compare(registers.a, value); }
    void cpx(std::uint8_t value) { compare(registers.x, value); }
    void cpy(std::uint8_t value) { compare(registers.y, value); }

    void addBinary(std::uint8_t value)
    {
        auto& r = registers;
        auto sum = r.a + value + carryIn();
        auto result = static_cast<std::uint8_t>(sum);

        r.setFlag(M6502Flags::carry, sum > 0xFF);
        r.setFlag(M6502Flags::overflow,
                  ((r.a ^ result) & (value ^ result) & 0x80) != 0);
        lda(result);
    }

    // NMOS decimal addition: the low digit is adjusted first, N and V come
    // from the sum before the high digit is adjusted, Z from the binary sum.
    void addDecimal(std::uint8_t value)
    {
        auto& r = registers;
        auto binary = static_cast<std::uint8_t>(r.a + value + carryIn());
        auto low = (r.a & 0x0F) + (value & 0x0F) + carryIn();

        if (low >= 0x0A)
            low = ((low + 0x06) & 0x0F) + 0x10;

        auto sum = (r.a & 0xF0) + (value & 0xF0) + low;

        r.setFlag(M6502Flags::negative, (sum & 0x80) != 0);
        r.setFlag(M6502Flags::overflow, ((r.a ^ sum) & (value ^ sum) & 0x80) != 0);

        if (sum >= 0xA0)
            sum += 0x60;

        r.setFlag(M6502Flags::carry, sum > 0xFF);
        r.setFlag(M6502Flags::zero, binary == 0);
        r.a = static_cast<std::uint8_t>(sum);
    }

    // NMOS decimal subtraction: every flag is the binary difference's, only
    // the accumulator is adjusted.
    void subtractDecimal(std::uint8_t value)
    {
        auto& r = registers;
        auto borrow = 1 - carryIn();
        auto low = (r.a & 0x0F) - (value & 0x0F) - borrow;

        if (low < 0)
            low = ((low - 0x06) & 0x0F) - 0x10;

        auto difference = (r.a & 0xF0) - (value & 0xF0) + low;

        if (difference < 0)
            difference -= 0x60;

        addBinary(static_cast<std::uint8_t>(~value));
        r.a = static_cast<std::uint8_t>(difference);
    }

    void adc(std::uint8_t value)
    {
        if (registers.flag(M6502Flags::decimal))
            addDecimal(value);
        else
            addBinary(value);
    }

    void sbc(std::uint8_t value)
    {
        if (registers.flag(M6502Flags::decimal))
            subtractDecimal(value);
        else
            addBinary(static_cast<std::uint8_t>(~value));
    }

    std::uint8_t asl(std::uint8_t value)
    {
        registers.setFlag(M6502Flags::carry, (value & 0x80) != 0);
        auto result = static_cast<std::uint8_t>(value << 1);
        setZeroNegative(result);
        return result;
    }

    std::uint8_t lsr(std::uint8_t value)
    {
        registers.setFlag(M6502Flags::carry, (value & 0x01) != 0);
        auto result = static_cast<std::uint8_t>(value >> 1);
        setZeroNegative(result);
        return result;
    }

    std::uint8_t rol(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>((value << 1) | carryIn());
        registers.setFlag(M6502Flags::carry, (value & 0x80) != 0);
        setZeroNegative(result);
        return result;
    }

    std::uint8_t ror(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>((value >> 1) | (carryIn() << 7));
        registers.setFlag(M6502Flags::carry, (value & 0x01) != 0);
        setZeroNegative(result);
        return result;
    }

    std::uint8_t inc(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value + 1);
        setZeroNegative(result);
        return result;
    }

    std::uint8_t dec(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value - 1);
        setZeroNegative(result);
        return result;
    }

    // The undocumented read-modify-write instructions: a shift or step on
    // memory followed by an ALU operation with the result.
    std::uint8_t slo(std::uint8_t value)
    {
        auto result = asl(value);
        ora(result);
        return result;
    }

    std::uint8_t rla(std::uint8_t value)
    {
        auto result = rol(value);
        andWithA(result);
        return result;
    }

    std::uint8_t sre(std::uint8_t value)
    {
        auto result = lsr(value);
        eor(result);
        return result;
    }

    std::uint8_t rra(std::uint8_t value)
    {
        auto result = ror(value);
        adc(result);
        return result;
    }

    std::uint8_t dcp(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value - 1);
        cmp(result);
        return result;
    }

    std::uint8_t isc(std::uint8_t value)
    {
        auto result = static_cast<std::uint8_t>(value + 1);
        sbc(result);
        return result;
    }

    // The undocumented immediate instructions.
    void anc(std::uint8_t value)
    {
        andWithA(value);
        registers.setFlag(M6502Flags::carry, (registers.a & 0x80) != 0);
    }

    void alr(std::uint8_t value)
    {
        registers.a = lsr(static_cast<std::uint8_t>(registers.a & value));
    }

    // AND, then rotate right; C and V come from bits 6 and 5 of the result.
    // In decimal mode N and Z are those of the plain rotate, V is bit 6
    // changing, and each digit gets a BCD fix-up, the high one setting C.
    void arr(std::uint8_t value)
    {
        auto& r = registers;
        auto anded = static_cast<std::uint8_t>(r.a & value);
        auto result = static_cast<std::uint8_t>((anded >> 1) | (carryIn() << 7));

        setZeroNegative(result);

        if (!r.flag(M6502Flags::decimal))
        {
            r.setFlag(M6502Flags::carry, (result & 0x40) != 0);
            r.setFlag(M6502Flags::overflow, ((result ^ (result << 1)) & 0x40) != 0);
            r.a = result;
            return;
        }

        r.setFlag(M6502Flags::overflow, ((anded ^ result) & 0x40) != 0);

        auto low = anded & 0x0F;
        auto high = anded >> 4;

        if (low + (low & 1) > 5)
            result =
                static_cast<std::uint8_t>((result & 0xF0) | ((result + 6) & 0x0F));

        auto highCarry = high + (high & 1) > 5;
        r.setFlag(M6502Flags::carry, highCarry);

        if (highCarry)
            result = static_cast<std::uint8_t>(result + 0x60);

        r.a = result;
    }

    // X = (A AND X) - operand, flags as CMP, no borrow in, no decimal mode.
    void sbx(std::uint8_t value)
    {
        auto anded = static_cast<std::uint8_t>(registers.a & registers.x);
        compare(anded, value);
        registers.x = static_cast<std::uint8_t>(anded - value);
    }

    static constexpr std::uint8_t aneMagic = 0xEE;

    void ane(std::uint8_t value)
    {
        lda(static_cast<std::uint8_t>((registers.a | aneMagic) & registers.x
                                      & value));
    }

    void lxa(std::uint8_t value)
    {
        lax(static_cast<std::uint8_t>((registers.a | aneMagic) & value));
    }

    void las(std::uint8_t value)
    {
        registers.s &= value;
        lax(registers.s);
    }

    // SHA, SHX, SHY and TAS: store value AND (base high byte + 1). When the
    // index crosses a page, that value is also the target's high byte.
    void storeAndHigh(std::uint16_t base, std::uint8_t index, std::uint8_t value)
    {
        auto high = base >> 8;
        auto low = (base & 0xFF) + index;
        read(makeAddress(low, high));

        auto stored = static_cast<std::uint8_t>(value & (high + 1));
        write(makeAddress(low, low > 0xFF ? stored : high), stored);
    }

    void branch(bool condition)
    {
        auto& r = registers;
        auto offset = static_cast<std::int8_t>(fetch());

        if (!condition)
            return;

        // No interrupt poll here: a taken branch within its page acts on
        // the poll made before its second cycle.
        readWithoutPoll(r.pc);
        auto target = static_cast<std::uint16_t>(r.pc + offset);

        if ((target & 0xFF00) != (r.pc & 0xFF00))
            read(makeAddress(target, r.pc >> 8));

        r.pc = target;
    }

    void setFlagImplied(std::uint8_t mask, bool set)
    {
        implied();
        registers.setFlag(mask, set);
    }

    void transfer(std::uint8_t value, std::uint8_t& destination)
    {
        implied();
        destination = value;
        setZeroNegative(value);
    }

    void pullStatus(std::uint8_t value)
    {
        registers.p = static_cast<std::uint8_t>((value & ~M6502Flags::breakCommand)
                                                | M6502Flags::unused);
    }

    std::uint8_t pushedStatus(bool breakFlag) const
    {
        auto status = (registers.p & ~M6502Flags::breakCommand) | M6502Flags::unused;
        return static_cast<std::uint8_t>(
            breakFlag ? status | M6502Flags::breakCommand : status);
    }

    void jsr()
    {
        auto& r = registers;
        auto low = fetch();
        read(stackAddress());
        push(static_cast<std::uint8_t>(r.pc >> 8));
        push(static_cast<std::uint8_t>(r.pc));
        auto high = read(r.pc);
        r.pc = makeAddress(low, high);
    }

    void rts()
    {
        auto& r = registers;
        implied();
        skipStackRead();
        auto low = read(stackAddress());
        ++r.s;
        auto high = read(stackAddress());
        r.pc = makeAddress(low, high);
        read(r.pc++);
    }

    void rti()
    {
        auto& r = registers;
        implied();
        skipStackRead();
        pullStatus(read(stackAddress()));
        ++r.s;
        auto low = read(stackAddress());
        ++r.s;
        auto high = read(stackAddress());
        r.pc = makeAddress(low, high);
    }

    void pha()
    {
        implied();
        push(registers.a);
    }

    void php()
    {
        implied();
        push(pushedStatus(true));
    }

    void pla()
    {
        implied();
        skipStackRead();
        lda(read(stackAddress()));
    }

    void plp()
    {
        implied();
        skipStackRead();
        pullStatus(read(stackAddress()));
    }

    void jmpAbsolute() { registers.pc = fetch16(); }

    // The pointer's high byte is read from the same page as its low byte, so
    // JMP ($xxFF) takes the high byte from $xx00.
    void jmpIndirect()
    {
        auto pointer = fetch16();
        auto low = read(pointer);
        auto high = read(makeAddress(pointer + 1, pointer >> 8));
        registers.pc = makeAddress(low, high);
    }

    // BRK and the IRQ/NMI sequence share their last five cycles. Whichever
    // started it, an NMI latched before the status push takes the vector.
    void interruptSequence(bool isBreak)
    {
        auto& r = registers;

        if (isBreak)
        {
            fetch();
        }
        else
        {
            read(r.pc);
            read(r.pc);
        }

        push(static_cast<std::uint8_t>(r.pc >> 8));
        push(static_cast<std::uint8_t>(r.pc));

        auto vector = irqVector;

        if (r.nmiPending)
        {
            r.nmiPending = false;
            vector = nmiVector;
        }

        push(pushedStatus(isBreak));
        r.p |= M6502Flags::interruptDisable;

        auto low = read(vector);
        auto high = read(static_cast<std::uint16_t>(vector + 1));
        r.pc = makeAddress(low, high);
        r.interruptPending = false;
    }

    void resetSequence()
    {
        auto& r = registers;
        r.resetPending = false;
        r.jammed = false;

        readWithoutPoll(r.pc);
        readWithoutPoll(r.pc);

        for (auto i = 0; i < 3; ++i)
        {
            readWithoutPoll(stackAddress());
            --r.s;
        }

        r.p |= M6502Flags::interruptDisable;

        auto low = readWithoutPoll(resetVector);
        auto high = readWithoutPoll(resetVector + 1);
        r.pc = makeAddress(low, high);
        r.interruptPending = false;
    }

    // The bus pattern a JAM opcode leaves behind before the CPU locks up.
    void jam()
    {
        auto& r = registers;
        readWithoutPoll(r.pc);
        readWithoutPoll(0xFFFF);
        readWithoutPoll(0xFFFE);
        readWithoutPoll(0xFFFE);
        r.jammed = true;
        r.interruptPending = false;
    }

    std::uint8_t aAndX() const
    {
        return static_cast<std::uint8_t>(registers.a & registers.x);
    }

    // The opcode table, one instruction per line.
    // clang-format off
    void execute(std::uint8_t opcode)
    {
        using enum M6502AddressMode;
        using Self = M6502;
        auto& r = registers;

        switch (opcode)
        {
            // Loads
            case 0xA9: immediate<&Self::lda>(); break;
            case 0xA5: readFrom<zeroPage, &Self::lda>(); break;
            case 0xB5: readFrom<zeroPageX, &Self::lda>(); break;
            case 0xAD: readFrom<absolute, &Self::lda>(); break;
            case 0xBD: readFrom<absoluteX, &Self::lda>(); break;
            case 0xB9: readFrom<absoluteY, &Self::lda>(); break;
            case 0xA1: readFrom<indirectX, &Self::lda>(); break;
            case 0xB1: readFrom<indirectY, &Self::lda>(); break;

            case 0xA2: immediate<&Self::ldx>(); break;
            case 0xA6: readFrom<zeroPage, &Self::ldx>(); break;
            case 0xB6: readFrom<zeroPageY, &Self::ldx>(); break;
            case 0xAE: readFrom<absolute, &Self::ldx>(); break;
            case 0xBE: readFrom<absoluteY, &Self::ldx>(); break;

            case 0xA0: immediate<&Self::ldy>(); break;
            case 0xA4: readFrom<zeroPage, &Self::ldy>(); break;
            case 0xB4: readFrom<zeroPageX, &Self::ldy>(); break;
            case 0xAC: readFrom<absolute, &Self::ldy>(); break;
            case 0xBC: readFrom<absoluteX, &Self::ldy>(); break;

            // Stores
            case 0x85: storeTo<zeroPage>(r.a); break;
            case 0x95: storeTo<zeroPageX>(r.a); break;
            case 0x8D: storeTo<absolute>(r.a); break;
            case 0x9D: storeTo<absoluteX>(r.a); break;
            case 0x99: storeTo<absoluteY>(r.a); break;
            case 0x81: storeTo<indirectX>(r.a); break;
            case 0x91: storeTo<indirectY>(r.a); break;

            case 0x86: storeTo<zeroPage>(r.x); break;
            case 0x96: storeTo<zeroPageY>(r.x); break;
            case 0x8E: storeTo<absolute>(r.x); break;

            case 0x84: storeTo<zeroPage>(r.y); break;
            case 0x94: storeTo<zeroPageX>(r.y); break;
            case 0x8C: storeTo<absolute>(r.y); break;

            // ALU
            case 0x09: immediate<&Self::ora>(); break;
            case 0x05: readFrom<zeroPage, &Self::ora>(); break;
            case 0x15: readFrom<zeroPageX, &Self::ora>(); break;
            case 0x0D: readFrom<absolute, &Self::ora>(); break;
            case 0x1D: readFrom<absoluteX, &Self::ora>(); break;
            case 0x19: readFrom<absoluteY, &Self::ora>(); break;
            case 0x01: readFrom<indirectX, &Self::ora>(); break;
            case 0x11: readFrom<indirectY, &Self::ora>(); break;

            case 0x29: immediate<&Self::andWithA>(); break;
            case 0x25: readFrom<zeroPage, &Self::andWithA>(); break;
            case 0x35: readFrom<zeroPageX, &Self::andWithA>(); break;
            case 0x2D: readFrom<absolute, &Self::andWithA>(); break;
            case 0x3D: readFrom<absoluteX, &Self::andWithA>(); break;
            case 0x39: readFrom<absoluteY, &Self::andWithA>(); break;
            case 0x21: readFrom<indirectX, &Self::andWithA>(); break;
            case 0x31: readFrom<indirectY, &Self::andWithA>(); break;

            case 0x49: immediate<&Self::eor>(); break;
            case 0x45: readFrom<zeroPage, &Self::eor>(); break;
            case 0x55: readFrom<zeroPageX, &Self::eor>(); break;
            case 0x4D: readFrom<absolute, &Self::eor>(); break;
            case 0x5D: readFrom<absoluteX, &Self::eor>(); break;
            case 0x59: readFrom<absoluteY, &Self::eor>(); break;
            case 0x41: readFrom<indirectX, &Self::eor>(); break;
            case 0x51: readFrom<indirectY, &Self::eor>(); break;

            case 0x69: immediate<&Self::adc>(); break;
            case 0x65: readFrom<zeroPage, &Self::adc>(); break;
            case 0x75: readFrom<zeroPageX, &Self::adc>(); break;
            case 0x6D: readFrom<absolute, &Self::adc>(); break;
            case 0x7D: readFrom<absoluteX, &Self::adc>(); break;
            case 0x79: readFrom<absoluteY, &Self::adc>(); break;
            case 0x61: readFrom<indirectX, &Self::adc>(); break;
            case 0x71: readFrom<indirectY, &Self::adc>(); break;

            case 0xE9:
            case 0xEB: immediate<&Self::sbc>(); break;
            case 0xE5: readFrom<zeroPage, &Self::sbc>(); break;
            case 0xF5: readFrom<zeroPageX, &Self::sbc>(); break;
            case 0xED: readFrom<absolute, &Self::sbc>(); break;
            case 0xFD: readFrom<absoluteX, &Self::sbc>(); break;
            case 0xF9: readFrom<absoluteY, &Self::sbc>(); break;
            case 0xE1: readFrom<indirectX, &Self::sbc>(); break;
            case 0xF1: readFrom<indirectY, &Self::sbc>(); break;

            case 0xC9: immediate<&Self::cmp>(); break;
            case 0xC5: readFrom<zeroPage, &Self::cmp>(); break;
            case 0xD5: readFrom<zeroPageX, &Self::cmp>(); break;
            case 0xCD: readFrom<absolute, &Self::cmp>(); break;
            case 0xDD: readFrom<absoluteX, &Self::cmp>(); break;
            case 0xD9: readFrom<absoluteY, &Self::cmp>(); break;
            case 0xC1: readFrom<indirectX, &Self::cmp>(); break;
            case 0xD1: readFrom<indirectY, &Self::cmp>(); break;

            case 0xE0: immediate<&Self::cpx>(); break;
            case 0xE4: readFrom<zeroPage, &Self::cpx>(); break;
            case 0xEC: readFrom<absolute, &Self::cpx>(); break;

            case 0xC0: immediate<&Self::cpy>(); break;
            case 0xC4: readFrom<zeroPage, &Self::cpy>(); break;
            case 0xCC: readFrom<absolute, &Self::cpy>(); break;

            case 0x24: readFrom<zeroPage, &Self::bit>(); break;
            case 0x2C: readFrom<absolute, &Self::bit>(); break;

            // Shifts, rotates, increments and decrements
            case 0x0A: modifyAccumulator<&Self::asl>(); break;
            case 0x06: modify<zeroPage, &Self::asl>(); break;
            case 0x16: modify<zeroPageX, &Self::asl>(); break;
            case 0x0E: modify<absolute, &Self::asl>(); break;
            case 0x1E: modify<absoluteX, &Self::asl>(); break;

            case 0x4A: modifyAccumulator<&Self::lsr>(); break;
            case 0x46: modify<zeroPage, &Self::lsr>(); break;
            case 0x56: modify<zeroPageX, &Self::lsr>(); break;
            case 0x4E: modify<absolute, &Self::lsr>(); break;
            case 0x5E: modify<absoluteX, &Self::lsr>(); break;

            case 0x2A: modifyAccumulator<&Self::rol>(); break;
            case 0x26: modify<zeroPage, &Self::rol>(); break;
            case 0x36: modify<zeroPageX, &Self::rol>(); break;
            case 0x2E: modify<absolute, &Self::rol>(); break;
            case 0x3E: modify<absoluteX, &Self::rol>(); break;

            case 0x6A: modifyAccumulator<&Self::ror>(); break;
            case 0x66: modify<zeroPage, &Self::ror>(); break;
            case 0x76: modify<zeroPageX, &Self::ror>(); break;
            case 0x6E: modify<absolute, &Self::ror>(); break;
            case 0x7E: modify<absoluteX, &Self::ror>(); break;

            case 0xE6: modify<zeroPage, &Self::inc>(); break;
            case 0xF6: modify<zeroPageX, &Self::inc>(); break;
            case 0xEE: modify<absolute, &Self::inc>(); break;
            case 0xFE: modify<absoluteX, &Self::inc>(); break;

            case 0xC6: modify<zeroPage, &Self::dec>(); break;
            case 0xD6: modify<zeroPageX, &Self::dec>(); break;
            case 0xCE: modify<absolute, &Self::dec>(); break;
            case 0xDE: modify<absoluteX, &Self::dec>(); break;

            // Register transfers, steps and flags
            case 0xAA: transfer(r.a, r.x); break;
            case 0xA8: transfer(r.a, r.y); break;
            case 0x8A: transfer(r.x, r.a); break;
            case 0x98: transfer(r.y, r.a); break;
            case 0xBA: transfer(r.s, r.x); break;
            case 0x9A:
                implied();
                r.s = r.x;
                break;

            case 0xE8: transfer(static_cast<std::uint8_t>(r.x + 1), r.x); break;
            case 0xCA: transfer(static_cast<std::uint8_t>(r.x - 1), r.x); break;
            case 0xC8: transfer(static_cast<std::uint8_t>(r.y + 1), r.y); break;
            case 0x88: transfer(static_cast<std::uint8_t>(r.y - 1), r.y); break;

            case 0x18: setFlagImplied(M6502Flags::carry, false); break;
            case 0x38: setFlagImplied(M6502Flags::carry, true); break;
            case 0x58: setFlagImplied(M6502Flags::interruptDisable, false); break;
            case 0x78: setFlagImplied(M6502Flags::interruptDisable, true); break;
            case 0xB8: setFlagImplied(M6502Flags::overflow, false); break;
            case 0xD8: setFlagImplied(M6502Flags::decimal, false); break;
            case 0xF8: setFlagImplied(M6502Flags::decimal, true); break;

            // Stack and flow
            case 0x48: pha(); break;
            case 0x08: php(); break;
            case 0x68: pla(); break;
            case 0x28: plp(); break;
            case 0x20: jsr(); break;
            case 0x60: rts(); break;
            case 0x40: rti(); break;
            case 0x00: interruptSequence(true); break;
            case 0x4C: jmpAbsolute(); break;
            case 0x6C: jmpIndirect(); break;

            case 0x10: branch(!r.flag(M6502Flags::negative)); break;
            case 0x30: branch(r.flag(M6502Flags::negative)); break;
            case 0x50: branch(!r.flag(M6502Flags::overflow)); break;
            case 0x70: branch(r.flag(M6502Flags::overflow)); break;
            case 0x90: branch(!r.flag(M6502Flags::carry)); break;
            case 0xB0: branch(r.flag(M6502Flags::carry)); break;
            case 0xD0: branch(!r.flag(M6502Flags::zero)); break;
            case 0xF0: branch(r.flag(M6502Flags::zero)); break;

            // NOPs, documented and not: each makes the reads of its mode.
            case 0xEA:
            case 0x1A:
            case 0x3A:
            case 0x5A:
            case 0x7A:
            case 0xDA:
            case 0xFA: implied(); break;

            case 0x80:
            case 0x82:
            case 0x89:
            case 0xC2:
            case 0xE2: fetch(); break;

            case 0x04:
            case 0x44:
            case 0x64: read(addressFor<zeroPage>(Access::read)); break;

            case 0x14:
            case 0x34:
            case 0x54:
            case 0x74:
            case 0xD4:
            case 0xF4: read(addressFor<zeroPageX>(Access::read)); break;

            case 0x0C: read(addressFor<absolute>(Access::read)); break;

            case 0x1C:
            case 0x3C:
            case 0x5C:
            case 0x7C:
            case 0xDC:
            case 0xFC: read(addressFor<absoluteX>(Access::read)); break;

            // Undocumented read-modify-write combinations
            case 0x07: modify<zeroPage, &Self::slo>(); break;
            case 0x17: modify<zeroPageX, &Self::slo>(); break;
            case 0x0F: modify<absolute, &Self::slo>(); break;
            case 0x1F: modify<absoluteX, &Self::slo>(); break;
            case 0x1B: modify<absoluteY, &Self::slo>(); break;
            case 0x03: modify<indirectX, &Self::slo>(); break;
            case 0x13: modify<indirectY, &Self::slo>(); break;

            case 0x27: modify<zeroPage, &Self::rla>(); break;
            case 0x37: modify<zeroPageX, &Self::rla>(); break;
            case 0x2F: modify<absolute, &Self::rla>(); break;
            case 0x3F: modify<absoluteX, &Self::rla>(); break;
            case 0x3B: modify<absoluteY, &Self::rla>(); break;
            case 0x23: modify<indirectX, &Self::rla>(); break;
            case 0x33: modify<indirectY, &Self::rla>(); break;

            case 0x47: modify<zeroPage, &Self::sre>(); break;
            case 0x57: modify<zeroPageX, &Self::sre>(); break;
            case 0x4F: modify<absolute, &Self::sre>(); break;
            case 0x5F: modify<absoluteX, &Self::sre>(); break;
            case 0x5B: modify<absoluteY, &Self::sre>(); break;
            case 0x43: modify<indirectX, &Self::sre>(); break;
            case 0x53: modify<indirectY, &Self::sre>(); break;

            case 0x67: modify<zeroPage, &Self::rra>(); break;
            case 0x77: modify<zeroPageX, &Self::rra>(); break;
            case 0x6F: modify<absolute, &Self::rra>(); break;
            case 0x7F: modify<absoluteX, &Self::rra>(); break;
            case 0x7B: modify<absoluteY, &Self::rra>(); break;
            case 0x63: modify<indirectX, &Self::rra>(); break;
            case 0x73: modify<indirectY, &Self::rra>(); break;

            case 0xC7: modify<zeroPage, &Self::dcp>(); break;
            case 0xD7: modify<zeroPageX, &Self::dcp>(); break;
            case 0xCF: modify<absolute, &Self::dcp>(); break;
            case 0xDF: modify<absoluteX, &Self::dcp>(); break;
            case 0xDB: modify<absoluteY, &Self::dcp>(); break;
            case 0xC3: modify<indirectX, &Self::dcp>(); break;
            case 0xD3: modify<indirectY, &Self::dcp>(); break;

            case 0xE7: modify<zeroPage, &Self::isc>(); break;
            case 0xF7: modify<zeroPageX, &Self::isc>(); break;
            case 0xEF: modify<absolute, &Self::isc>(); break;
            case 0xFF: modify<absoluteX, &Self::isc>(); break;
            case 0xFB: modify<absoluteY, &Self::isc>(); break;
            case 0xE3: modify<indirectX, &Self::isc>(); break;
            case 0xF3: modify<indirectY, &Self::isc>(); break;

            // Undocumented loads and stores
            case 0xA7: readFrom<zeroPage, &Self::lax>(); break;
            case 0xB7: readFrom<zeroPageY, &Self::lax>(); break;
            case 0xAF: readFrom<absolute, &Self::lax>(); break;
            case 0xBF: readFrom<absoluteY, &Self::lax>(); break;
            case 0xA3: readFrom<indirectX, &Self::lax>(); break;
            case 0xB3: readFrom<indirectY, &Self::lax>(); break;

            case 0x87: storeTo<zeroPage>(aAndX()); break;
            case 0x97: storeTo<zeroPageY>(aAndX()); break;
            case 0x8F: storeTo<absolute>(aAndX()); break;
            case 0x83: storeTo<indirectX>(aAndX()); break;

            case 0xBB: readFrom<absoluteY, &Self::las>(); break;

            case 0x93: storeAndHigh(zeroPagePointer(fetch()), r.y, aAndX()); break;
            case 0x9F: storeAndHigh(fetch16(), r.y, aAndX()); break;
            case 0x9E: storeAndHigh(fetch16(), r.y, r.x); break;
            case 0x9C: storeAndHigh(fetch16(), r.x, r.y); break;

            case 0x9B:
            {
                auto base = fetch16();
                r.s = aAndX();
                storeAndHigh(base, r.y, r.s);
                break;
            }

            // Undocumented immediates
            case 0x0B:
            case 0x2B: immediate<&Self::anc>(); break;
            case 0x4B: immediate<&Self::alr>(); break;
            case 0x6B: immediate<&Self::arr>(); break;
            case 0xCB: immediate<&Self::sbx>(); break;
            case 0x8B: immediate<&Self::ane>(); break;
            case 0xAB: immediate<&Self::lxa>(); break;

            // JAM: 02 12 22 32 42 52 62 72 92 B2 D2 F2
            default: jam(); break;
        }
    }
    // clang-format on

    Bus& bus;
    int cycles = 0;
};
} // namespace Emulate::CPU
