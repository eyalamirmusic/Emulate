#pragma once

#include "RomSource.h"

#include <Miro/Reflect.h>

#include <cstdint>
#include <optional>
#include <string>

namespace Emulate
{
// One ROM chip's file and where its bytes sit in the region. The hashes are
// optional: when given, a file must match them as well as the size.
//
// Chips that share a wide data bus are interleaved: with a stride of N, the
// region from the offset on is read as groups of N bytes, and the file fills
// byte `lane` of each group. A 16-bit board's program is a pair, the even
// chip at lane 0 and the odd chip at lane 1, both with a stride of 2:
//
//     {"prog.even", 0, 0x20000, 0x12345678, {}, 2, 0}
//     {"prog.odd",  0, 0x20000, 0x9abcdef0, {}, 2, 1}
//
// The default stride of 1 places the file's bytes one after another.
struct RomFile
{
    MIRO_REFLECT(name, offset, size, crc32, sha256, stride, lane)

    std::string name;
    int offset = 0;
    int size = 0;
    std::optional<std::uint32_t> crc32 {};

    // Lowercase hex; empty when not checked.
    std::string sha256 {};

    int stride = 1;
    int lane = 0;
};

// How a board's ROM region is assembled from files: its size, what fills the
// bytes no file covers, and the files.
struct RomLayout
{
    MIRO_REFLECT(regionSize, fill, files)

    int regionSize = 0;
    std::uint8_t fill = 0xFF;
    eacp::Vector<RomFile> files;
};

// Why the bytes are not the file's (the size, then the CRC32, then the
// SHA-256, as far as the layout gives them), or empty when they are.
std::string checkRomFile(const RomFile& file, eacp::Span<const std::uint8_t> bytes);

// A loaded region, or why it could not be loaded (the first misplaced,
// missing or wrongly sized file).
struct RomImage
{
    bool isValid() const noexcept { return error.empty(); }

    Bytes bytes;
    std::string error;
};

// Reads every file in the layout from the source, checking each one's size.
RomImage loadRoms(const RomSource& source, const RomLayout& layout);

} // namespace Emulate
