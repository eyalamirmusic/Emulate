#pragma once

#include <concepts>
#include <cstdint>

namespace Emulate::CPU
{
// What the 6809 needs from the machine it sits in: one 64 KB memory space.
// I/O is memory mapped, so these two members are the whole interface; the CPU
// calls them directly, so a concrete bus type inlines fully.
template <typename T>
concept M6809Bus = requires(T& bus, std::uint16_t address, std::uint8_t value) {
    { bus.read8(address) } -> std::convertible_to<std::uint8_t>;
    bus.write8(address, value);
};

// A run-time polymorphic bus, for callers that want one CPU type for any
// machine. M6809<M6809VirtualBus> accepts any subclass.
struct M6809VirtualBus
{
    virtual ~M6809VirtualBus() = default;

    virtual std::uint8_t read8(std::uint16_t address) = 0;
    virtual void write8(std::uint16_t address, std::uint8_t value) = 0;
};
} // namespace Emulate::CPU
