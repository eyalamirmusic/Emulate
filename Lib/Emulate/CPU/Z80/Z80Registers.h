#pragma once

#include <cstdint>

namespace Emulate::CPU
{
namespace Z80Flags
{
constexpr std::uint8_t carry = 0x01;
constexpr std::uint8_t subtract = 0x02;
constexpr std::uint8_t parityOverflow = 0x04;
constexpr std::uint8_t x = 0x08;
constexpr std::uint8_t halfCarry = 0x10;
constexpr std::uint8_t y = 0x20;
constexpr std::uint8_t zero = 0x40;
constexpr std::uint8_t sign = 0x80;

// Bits 3 and 5, undocumented, but set by almost every flag-changing
// instruction from some internal value.
constexpr std::uint8_t undocumented = x | y;
} // namespace Z80Flags

// The whole programmer-visible and interrupt state of a Z80, as plain fields
// so it can be copied, compared and reflected for save states. Besides the
// documented registers it keeps the two hidden ones whose effects leak into
// the flags: MEMPTR (also called WZ) and Q, the flags the last instruction
// wrote (0 when it wrote none).
struct Z80Registers
{
    std::uint8_t a = 0xFF;
    std::uint8_t f = 0xFF;
    std::uint8_t b = 0;
    std::uint8_t c = 0;
    std::uint8_t d = 0;
    std::uint8_t e = 0;
    std::uint8_t h = 0;
    std::uint8_t l = 0;

    std::uint16_t afAlternate = 0xFFFF;
    std::uint16_t bcAlternate = 0;
    std::uint16_t deAlternate = 0;
    std::uint16_t hlAlternate = 0;

    std::uint16_t ix = 0xFFFF;
    std::uint16_t iy = 0xFFFF;
    std::uint16_t sp = 0xFFFF;
    std::uint16_t pc = 0;

    std::uint8_t i = 0;
    std::uint8_t r = 0;

    std::uint16_t memptr = 0;
    std::uint8_t q = 0;

    bool iff1 = false;
    bool iff2 = false;
    std::uint8_t interruptMode = 0;

    // Set by EI: no maskable interrupt is taken after it, only after the
    // instruction that follows.
    bool interruptEnableDelay = false;

    // Set by LD A,I and LD A,R: an interrupt taken straight after one clears
    // the P/V flag it just copied from IFF2 (an NMOS Z80 quirk).
    bool interruptClearsParity = false;

    bool halted = false;

    bool interruptRequested = false;
    std::uint8_t interruptVector = 0xFF;
    bool nmiPending = false;

    std::uint16_t af() const { return makePair(a, f); }
    std::uint16_t bc() const { return makePair(b, c); }
    std::uint16_t de() const { return makePair(d, e); }
    std::uint16_t hl() const { return makePair(h, l); }

    void setAF(std::uint16_t value) { splitPair(value, a, f); }
    void setBC(std::uint16_t value) { splitPair(value, b, c); }
    void setDE(std::uint16_t value) { splitPair(value, d, e); }
    void setHL(std::uint16_t value) { splitPair(value, h, l); }

    bool flag(std::uint8_t mask) const { return (f & mask) != 0; }

    bool operator==(const Z80Registers&) const = default;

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
