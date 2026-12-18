#pragma once

#include <concepts>
#include <cstdint>

namespace Emulate::CPU
{
// What the 68000 needs from the machine it sits in: a 16 MB space on a 16-bit
// data bus. Addresses arrive already cut to 24 bits. Word accesses are always
// at even addresses (the CPU raises an address error rather than issue an odd
// one); a long access is two word accesses, the high word first. Byte
// accesses select one half of the bus, so a device on only the upper or lower
// byte lanes sees only the addresses that reach it.
template <typename T>
concept M68000Bus =
    requires(T& bus, std::uint32_t address, std::uint8_t byte, std::uint16_t word) {
        { bus.read8(address) } -> std::convertible_to<std::uint8_t>;
        { bus.read16(address) } -> std::convertible_to<std::uint16_t>;
        bus.write8(address, byte);
        bus.write16(address, word);
    };

// What an interrupt acknowledge cycle can answer, besides a vector number
// (0-255) put on the data bus by the interrupting device.
namespace M68000Acknowledge
{
// VPA asserted: the CPU uses the autovector for the level (25-31).
constexpr int autovector = -1;

// BERR asserted: no device answered, so the CPU takes the spurious
// interrupt vector (24).
constexpr int spurious = -2;
} // namespace M68000Acknowledge

// A bus may also answer interrupt acknowledge cycles, with
// int acknowledgeInterrupt(int level) returning a vector number or one of
// M68000Acknowledge. A bus without it autovectors every interrupt, as a board
// that ties VPA low during acknowledge does.
template <typename T>
concept M68000AcknowledgingBus = requires(T& bus, int level) {
    { bus.acknowledgeInterrupt(level) } -> std::convertible_to<int>;
};

// A bus may also take the RESET instruction, with void resetDevices(): the
// instruction drives the reset line to reset the board's other devices, and
// leaves the CPU itself running. A bus without it ignores the instruction.
template <typename T>
concept M68000ResettingBus = requires(T& bus) { bus.resetDevices(); };

// A run-time polymorphic bus, for callers that want one CPU type for any
// machine. M68000<M68000VirtualBus> accepts any subclass.
struct M68000VirtualBus
{
    virtual ~M68000VirtualBus() = default;

    virtual std::uint8_t read8(std::uint32_t address) = 0;
    virtual std::uint16_t read16(std::uint32_t address) = 0;
    virtual void write8(std::uint32_t address, std::uint8_t value) = 0;
    virtual void write16(std::uint32_t address, std::uint16_t value) = 0;

    virtual int acknowledgeInterrupt(int /*level*/)
    {
        return M68000Acknowledge::autovector;
    }

    virtual void resetDevices() {}
};
} // namespace Emulate::CPU
