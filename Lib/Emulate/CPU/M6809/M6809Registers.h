#pragma once

#include <cstdint>

namespace Emulate::CPU
{
namespace M6809Flags
{
constexpr std::uint8_t carry = 0x01;
constexpr std::uint8_t overflow = 0x02;
constexpr std::uint8_t zero = 0x04;
constexpr std::uint8_t negative = 0x08;
constexpr std::uint8_t irqMask = 0x10;
constexpr std::uint8_t halfCarry = 0x20;
constexpr std::uint8_t firqMask = 0x40;

// Set when the whole register set was stacked, so RTI knows to pull it back.
constexpr std::uint8_t entire = 0x80;
} // namespace M6809Flags

// The interrupt and reset vectors, at the top of the address space.
namespace M6809Vectors
{
constexpr std::uint16_t swi3 = 0xFFF2;
constexpr std::uint16_t swi2 = 0xFFF4;
constexpr std::uint16_t firq = 0xFFF6;
constexpr std::uint16_t irq = 0xFFF8;
constexpr std::uint16_t swi = 0xFFFA;
constexpr std::uint16_t nmi = 0xFFFC;
constexpr std::uint16_t reset = 0xFFFE;
} // namespace M6809Vectors

// The whole programmer-visible and interrupt state of a 6809, as plain fields
// so it can be copied, compared and reflected for save states.
struct M6809Registers
{
    std::uint8_t a = 0;
    std::uint8_t b = 0;
    std::uint8_t dp = 0;
    std::uint8_t cc = M6809Flags::irqMask | M6809Flags::firqMask;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint16_t u = 0;
    std::uint16_t s = 0;
    std::uint16_t pc = 0;

    // NMI is ignored after reset until the program first loads S.
    bool nmiArmed = false;

    // Input line levels, and an NMI edge seen but not yet taken.
    bool nmiLine = false;
    bool nmiPending = false;
    bool firqLine = false;
    bool irqLine = false;

    // CWAI has stacked everything and waits for an interrupt.
    bool waitingForInterrupt = false;

    // SYNC waits for any interrupt line, masked or not.
    bool synchronizing = false;

    // An undocumented "halt and catch fire" opcode ran: only reset leaves it.
    bool stopped = false;

    std::uint16_t d() const { return static_cast<std::uint16_t>((a << 8) | b); }

    void setD(std::uint16_t value)
    {
        a = static_cast<std::uint8_t>(value >> 8);
        b = static_cast<std::uint8_t>(value);
    }

    bool flag(std::uint8_t mask) const { return (cc & mask) != 0; }

    bool operator==(const M6809Registers&) const = default;
};
} // namespace Emulate::CPU
