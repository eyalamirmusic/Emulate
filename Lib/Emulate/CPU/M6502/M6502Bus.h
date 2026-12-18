#pragma once

#include <concepts>
#include <cstdint>

namespace Emulate::CPU
{
// What the 6502 needs from the machine it sits in: a 64 KB address space. The
// chip has no I/O space; devices are memory mapped. Every clock cycle is
// exactly one call here, dummy reads and writes included, so a bus that counts
// its calls counts cycles.
template <typename T>
concept M6502Bus = requires(T& bus, std::uint16_t address, std::uint8_t value) {
    { bus.read8(address) } -> std::convertible_to<std::uint8_t>;
    bus.write8(address, value);
};

// A run-time polymorphic bus, for callers that want one CPU type for any
// machine. M6502<M6502VirtualBus> accepts any subclass.
struct M6502VirtualBus
{
    virtual ~M6502VirtualBus() = default;

    virtual std::uint8_t read8(std::uint16_t address) = 0;
    virtual void write8(std::uint16_t address, std::uint8_t value) = 0;
};
} // namespace Emulate::CPU
