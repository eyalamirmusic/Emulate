#pragma once

#include <Emulate/Debug/Disassembler.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// How the debugger's windows show and read addresses, apart from the windows
// so it can be tested without a GPU: the hex digits for an address space's
// width, the go-to boxes' parsing, and where a disassembly listing starts.
namespace Emulate::DebugAddresses
{
// The listing's length, and how many lines of it come before the address it
// is centred on.
constexpr int listingLines = 40;
constexpr int linesBefore = 6;

// The bytes the listing can reach around its address: back as far as
// findListingStart() tries, forward for listingLines of the longest
// instruction.
constexpr int listingBytesBefore = 64;
constexpr int listingBytesAfter = listingLines * Instruction::maxLength + 16;

// Every address in a space of `addressBits` (1 to 32).
std::uint32_t maskFor(int addressBits) noexcept;

// Hex digits for an address in a space that wide: 4 up to 16 bits, so the
// 8-bit CPUs read as they always have, then one per 4 bits (6 for the 68000's
// 24).
int digitsFor(int addressBits) noexcept;

// An address as uppercase hex at the space's digit count: 1234, FF0000.
std::string format(std::uint32_t address, int addressBits);

// What was typed in a go-to box: hex digits with an optional $ or 0x prefix
// or h suffix, and spaces around. Nothing for anything else, or an address
// past the top of the space.
std::optional<std::uint32_t> parse(std::string_view text, int addressBits);

// Where a listing around `address` starts so that linesBefore lines come
// before it. Decoding can only run forwards, so it tries start points before
// the address, furthest first, until one lands on it exactly; the address
// itself (aligned down) when none does.
std::uint32_t findListingStart(Disassembler disassembler,
                               const PeekFunction& peek,
                               std::uint32_t address,
                               std::uint32_t addressMask,
                               int alignment);
} // namespace Emulate::DebugAddresses
