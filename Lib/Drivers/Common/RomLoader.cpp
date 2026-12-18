#include "RomLoader.h"
#include "Crc32.h"

#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Sha256.h>

#include <algorithm>

namespace Emulate
{
namespace
{
std::string sha256Of(eacp::Span<const std::uint8_t> bytes)
{
    auto hash = eacp::Sha256 {};
    hash.update(bytes);

    auto text = std::string {};

    for (auto byte: hash.finish())
        text += eacp::Strings::format("{:02x}", byte);

    return text;
}

std::string checkLayout(const RomFile& file, const RomLayout& layout)
{
    if (file.offset < 0 || file.size <= 0
        || file.offset + file.size > layout.regionSize)
        return eacp::Strings::format("{}: does not fit in the ROM region",
                                     file.name);

    return {};
}
} // namespace

std::string checkRomFile(const RomFile& file, eacp::Span<const std::uint8_t> bytes)
{
    if (bytes.size() != file.size)
        return eacp::Strings::format(
            "{}: {} bytes, expected {}", file.name, bytes.size(), file.size);

    if (file.crc32)
    {
        auto crc = crc32(bytes);

        if (crc != *file.crc32)
            return eacp::Strings::format("{}: CRC32 {}, expected {}",
                                         file.name,
                                         toHex(crc),
                                         toHex(*file.crc32));
    }

    if (!file.sha256.empty())
    {
        auto sha = sha256Of(bytes);

        if (sha != eacp::Strings::toLower(file.sha256))
            return eacp::Strings::format(
                "{}: SHA-256 {}, expected {}", file.name, sha, file.sha256);
    }

    return {};
}

RomImage loadRoms(const RomSource& source, const RomLayout& layout)
{
    auto image = RomImage {};

    if (!source.isValid())
    {
        image.error = eacp::Strings::format("{}: not a folder or a zip file",
                                            source.getPath().str());
        return image;
    }

    image.bytes.resize(layout.regionSize, layout.fill);

    for (auto& file: layout.files)
    {
        image.error = checkLayout(file, layout);

        if (!image.isValid())
            return image;

        auto bytes = source.read(file.name);

        if (!bytes)
        {
            image.error = eacp::Strings::format("{}: not found", file.name);
            return image;
        }

        image.error = checkRomFile(file, eacp::Span<const std::uint8_t> {*bytes});

        if (!image.isValid())
            return image;

        std::copy(bytes->begin(), bytes->end(), image.bytes.begin() + file.offset);
    }

    return image;
}

} // namespace Emulate
