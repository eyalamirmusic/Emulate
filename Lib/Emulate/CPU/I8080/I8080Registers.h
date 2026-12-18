#pragma once

#include <cstdint>

namespace Emulate::CPU
{
namespace I8080Flags
{
constexpr std::uint8_t carry = 0x01;
constexpr std::uint8_t alwaysOne = 0x02;
constexpr std::uint8_t parity = 0x04;
constexpr std::uint8_t auxCarry = 0x10;
constexpr std::uint8_t zero = 0x40;
constexpr std::uint8_t sign = 0x80;

// Bits 3 and 5 of the PSW always read as 0, bit 1 always as 1.
constexpr std::uint8_t writable = carry | parity | auxCarry | zero | sign;
} // namespace I8080Flags

// The whole programmer-visible and interrupt state of an 8080, as plain fields
// so it can be copied, compared and reflected for save states.
struct I8080Registers
{
    std::uint8_t a = 0;
    std::uint8_t f = I8080Flags::alwaysOne;
    std::uint8_t b = 0;
    std::uint8_t c = 0;
    std::uint8_t d = 0;
    std::uint8_t e = 0;
    std::uint8_t h = 0;
    std::uint8_t l = 0;
    std::uint16_t sp = 0;
    std::uint16_t pc = 0;

    bool interruptsEnabled = false;
    bool interruptEnableDelay = false;
    bool halted = false;

    bool interruptRequested = false;
    std::uint8_t interruptOpcode = 0xFF;

    std::uint16_t bc() const { return makePair(b, c); }
    std::uint16_t de() const { return makePair(d, e); }
    std::uint16_t hl() const { return makePair(h, l); }
    std::uint16_t psw() const { return makePair(a, f); }

    void setBC(std::uint16_t value) { splitPair(value, b, c); }
    void setDE(std::uint16_t value) { splitPair(value, d, e); }
    void setHL(std::uint16_t value) { splitPair(value, h, l); }

    void setPSW(std::uint16_t value)
    {
        a = static_cast<std::uint8_t>(value >> 8);
        f = static_cast<std::uint8_t>((value & I8080Flags::writable)
                                      | I8080Flags::alwaysOne);
    }

    bool flag(std::uint8_t mask) const { return (f & mask) != 0; }

    bool operator==(const I8080Registers&) const = default;

private:
    static std::uint16_t makePair(std::uint8_t high, std::uint8_t low)
    {
        return static_cast<std::uint16_t>((high << 8) | low);
    }

    static void splitPair(std::uint16_t value, std::uint8_t& high, std::uint8_t& low)
    {
        high = static_cast<std::uint8_t>(value >> 8);
        low = static_cast<std::uint8_t>(value);
    }
};
} // namespace Emulate::CPU
