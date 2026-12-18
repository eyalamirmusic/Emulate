#pragma once

#include <array>
#include <cstdint>
#include <utility>

namespace Emulate::CPU
{
// Status register bits: the condition codes in the low byte (CCR), the
// system byte above them.
namespace M68000Flags
{
constexpr std::uint16_t carry = 0x0001;
constexpr std::uint16_t overflow = 0x0002;
constexpr std::uint16_t zero = 0x0004;
constexpr std::uint16_t negative = 0x0008;
constexpr std::uint16_t extend = 0x0010;
constexpr std::uint16_t interruptMask = 0x0700;
constexpr std::uint16_t supervisor = 0x2000;
constexpr std::uint16_t trace = 0x8000;

constexpr std::uint16_t conditionCodes = 0x001F;

// The bits a 68000 implements: the rest read as zero.
constexpr std::uint16_t implemented = 0xA71F;
} // namespace M68000Flags

// Exception vector numbers; the vector's address is four times its number.
namespace M68000Vectors
{
constexpr int resetStackPointer = 0;
constexpr int resetProgramCounter = 1;
constexpr int busError = 2;
constexpr int addressError = 3;
constexpr int illegalInstruction = 4;
constexpr int zeroDivide = 5;
constexpr int chk = 6;
constexpr int trapv = 7;
constexpr int privilegeViolation = 8;
constexpr int trace = 9;
constexpr int lineA = 10;
constexpr int lineF = 11;
constexpr int spuriousInterrupt = 24;
constexpr int firstAutovector = 25;
constexpr int firstTrap = 32;
} // namespace M68000Vectors

// The programmer-visible state of a 68000, as plain fields so it can be
// copied, compared and reflected for save states.
//
// a[7] is always the active stack pointer; the inactive one waits in
// otherStackPointer and the two change places when S changes. usp() and
// ssp() read either one whatever the mode.
struct M68000Registers
{
    std::array<std::uint32_t, 8> d {};
    std::array<std::uint32_t, 8> a {};
    std::uint32_t otherStackPointer = 0;
    std::uint32_t pc = 0;
    std::uint16_t sr = M68000Flags::supervisor | M68000Flags::interruptMask;

    bool isSupervisor() const { return (sr & M68000Flags::supervisor) != 0; }

    bool flag(std::uint16_t mask) const { return (sr & mask) != 0; }

    std::uint32_t usp() const { return isSupervisor() ? otherStackPointer : a[7]; }
    std::uint32_t ssp() const { return isSupervisor() ? a[7] : otherStackPointer; }

    void setUsp(std::uint32_t value)
    {
        if (isSupervisor())
            otherStackPointer = value;
        else
            a[7] = value;
    }

    void setSsp(std::uint32_t value)
    {
        if (isSupervisor())
            a[7] = value;
        else
            otherStackPointer = value;
    }

    // Writes the whole SR, swapping the stack pointers when S changes.
    void setSR(std::uint16_t value)
    {
        value &= M68000Flags::implemented;

        if (((value ^ sr) & M68000Flags::supervisor) != 0)
            std::swap(a[7], otherStackPointer);

        sr = value;
    }

    void setCCR(std::uint8_t value)
    {
        sr = static_cast<std::uint16_t>((sr & ~M68000Flags::conditionCodes)
                                        | (value & M68000Flags::conditionCodes));
    }

    bool operator==(const M68000Registers&) const = default;
};
} // namespace Emulate::CPU
