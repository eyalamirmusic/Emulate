#pragma once

#include <concepts>
#include <cstdint>

namespace Emulate::CPU
{
// What the 8080 needs from the machine it sits in: a 64 KB memory space and a
// 256-port I/O space. Any type with these four members works; the CPU calls
// them directly, so a concrete bus type inlines fully.
template <typename T>
concept I8080Bus =
    requires(T& bus, std::uint16_t address, std::uint8_t port, std::uint8_t value) {
        { bus.read8(address) } -> std::convertible_to<std::uint8_t>;
        bus.write8(address, value);
        { bus.in(port) } -> std::convertible_to<std::uint8_t>;
        bus.out(port, value);
    };

// A run-time polymorphic bus, for callers that want one CPU type for any
// machine. I8080<I8080VirtualBus> accepts any subclass.
struct I8080VirtualBus
{
    virtual ~I8080VirtualBus() = default;

    virtual std::uint8_t read8(std::uint16_t address) = 0;
    virtual void write8(std::uint16_t address, std::uint8_t value) = 0;
    virtual std::uint8_t in(std::uint8_t port) = 0;
    virtual void out(std::uint8_t port, std::uint8_t value) = 0;
};
} // namespace Emulate::CPU
