#pragma once

#include <cstdint>

namespace Emulate::CPU
{
namespace M6502Flags
{
constexpr std::uint8_t carry = 0x01;
constexpr std::uint8_t zero = 0x02;
constexpr std::uint8_t interruptDisable = 0x04;
constexpr std::uint8_t decimal = 0x08;

// B and bit 5 are not latches in the chip: they only exist in the byte
// pushed by PHP and BRK (both set) or by an interrupt (B clear). P keeps
// bit 5 set and B clear after PLP and RTI.
constexpr std::uint8_t breakCommand = 0x10;
constexpr std::uint8_t unused = 0x20;

constexpr std::uint8_t overflow = 0x40;
constexpr std::uint8_t negative = 0x80;
} // namespace M6502Flags

// The whole programmer-visible state of a 6502 and the state of its input
// pins and interrupt latches, as plain fields so it can be copied, compared
// and reflected for save states.
struct M6502Registers
{
    std::uint8_t a = 0;
    std::uint8_t x = 0;
    std::uint8_t y = 0;
    std::uint8_t s = 0xFD;
    std::uint8_t p = M6502Flags::unused | M6502Flags::interruptDisable;
    std::uint16_t pc = 0;

    // Pin levels, true meaning asserted (pulled low on the chip).
    bool irqLine = false;
    bool nmiLine = false;
    bool overflowLine = false;

    // An NMI edge seen and not yet serviced.
    bool nmiPending = false;

    // The result of the last interrupt poll: the next step() runs the
    // interrupt sequence instead of fetching an opcode.
    bool interruptPending = false;

    // RESET was pulsed: the next step() runs the reset sequence.
    bool resetPending = false;

    // A JAM (KIL) opcode stopped the CPU; only RESET restarts it.
    bool jammed = false;

    bool flag(std::uint8_t mask) const { return (p & mask) != 0; }

    void setFlag(std::uint8_t mask, bool set)
    {
        p = static_cast<std::uint8_t>(set ? (p | mask) : (p & ~mask));
    }

    bool operator==(const M6502Registers&) const = default;
};
} // namespace Emulate::CPU
