#pragma once

#include "../Core/Device.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>

namespace Emulate
{
// A block of read/write memory owned by the machine, saved with it. Map it into
// an AddressSpace with mapRam(range, ram.getBytes()). A save state carries the
// contents as base64 text.
class Ram : public Device
{
public:
    Ram(std::string_view name, int size, std::uint8_t fillValue = 0);

    eacp::Span<std::uint8_t> getBytes() noexcept { return {bytes.data(), size()}; }
    eacp::Span<const std::uint8_t> getBytes() const noexcept
    {
        return {bytes.data(), size()};
    }

    std::uint8_t* data() noexcept { return bytes.data(); }
    int size() const noexcept { return bytes.size(); }

    std::uint8_t& operator[](int index) noexcept { return bytes[index]; }
    std::uint8_t operator[](int index) const noexcept { return bytes[index]; }

    void fill(std::uint8_t value) noexcept;

    void reflect(Miro::Reflector& ref) override;

private:
    eacp::Vector<std::uint8_t> bytes;
};

// Reads or writes a byte block as one base64 string under `key`, the compact
// form for memory in a save state. Loading keeps the block's size: a string
// of the wrong length or not valid base64 leaves the bytes as they are.
void reflectBytes(Miro::Reflector& ref,
                  std::string_view key,
                  eacp::Span<std::uint8_t> bytes);

} // namespace Emulate
