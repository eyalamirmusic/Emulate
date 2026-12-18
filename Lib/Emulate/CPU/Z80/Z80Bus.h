#pragma once

#include <concepts>
#include <cstdint>

namespace Emulate::CPU
{
// What the Z80 needs from the machine it sits in: a 64 KB memory space and an
// I/O space. The Z80 drives all 16 address lines during I/O (the upper byte is
// A or B, depending on the instruction), so ports are 16-bit; a machine that
// decodes only A0-A7 masks them. Any type with these four members works; the
// CPU calls them directly, so a concrete bus type inlines fully.
template <typename T>
concept Z80Bus =
    requires(T& bus, std::uint16_t address, std::uint16_t port, std::uint8_t value) {
        { bus.read8(address) } -> std::convertible_to<std::uint8_t>;
        bus.write8(address, value);
        { bus.in(port) } -> std::convertible_to<std::uint8_t>;
        bus.out(port, value);
    };

// A run-time polymorphic bus, for callers that want one CPU type for any
// machine. Z80<Z80VirtualBus> accepts any subclass.
struct Z80VirtualBus
{
    virtual ~Z80VirtualBus() = default;

    virtual std::uint8_t read8(std::uint16_t address) = 0;
    virtual void write8(std::uint16_t address, std::uint8_t value) = 0;
    virtual std::uint8_t in(std::uint16_t port) = 0;
    virtual void out(std::uint16_t port, std::uint8_t value) = 0;
};
} // namespace Emulate::CPU
