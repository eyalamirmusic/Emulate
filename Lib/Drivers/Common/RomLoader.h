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
struct RomFile
{
    MIRO_REFLECT(name, offset, size, crc32, sha256)

    std::string name;
    int offset = 0;
    int size = 0;
    std::optional<std::uint32_t> crc32 {};

    // Lowercase hex; empty when not checked.
    std::string sha256 {};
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

// A loaded region, or why it could not be loaded (the first missing or
// wrongly sized file).
struct RomImage
{
    bool isValid() const noexcept { return error.empty(); }

    Bytes bytes;
    std::string error;
};

// Reads every file in the layout from the source, checking each one's size.
RomImage loadRoms(const RomSource& source, const RomLayout& layout);

} // namespace Emulate
