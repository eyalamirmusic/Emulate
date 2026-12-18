#pragma once

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>
#include <string>

namespace Emulate
{
// The CRC-32 that zip files and ROM catalogues quote (ISO-HDLC: polynomial
// 0x04C11DB7 reflected, initial and final value 0xFFFFFFFF). eacp has no CRC,
// and its zip reader keeps miniz's to itself.
std::uint32_t crc32(eacp::Span<const std::uint8_t> bytes);

// Eight lowercase hex digits, as catalogues print it.
std::string toHex(std::uint32_t crc);

} // namespace Emulate
