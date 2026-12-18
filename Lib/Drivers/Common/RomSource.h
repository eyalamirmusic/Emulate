#pragma once

#include <eacp/Core/Utils/Containers.h>
#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Core/Utils/Zip.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Emulate
{
using Bytes = eacp::Vector<std::uint8_t>;

// A file a source holds: its name without any folder, and its size.
struct RomSourceFile
{
    std::string name;
    std::int64_t size = 0;
};

// Where a machine's ROM and sample files come from: a folder or a zip archive.
// Files are found by name, ignoring case and any folder inside the archive,
// since ROM sets are zipped every way.
class RomSource
{
public:
    // A path ending in .zip is read as an archive, anything else as a folder.
    // An archive holding nothing but one .zip is read as that inner archive.
    explicit RomSource(const eacp::FilePath& folderOrZip);

    bool isValid() const;
    const eacp::FilePath& getPath() const noexcept { return path; }

    // The whole file, or nullopt when there is none by that name.
    std::optional<Bytes> read(std::string_view name) const;

    // Every file in the folder (not its subfolders) or the archive, with its
    // size, without reading any. Empty when the source is not valid.
    eacp::Vector<RomSourceFile> listFiles() const;

private:
    std::optional<Bytes> readFromZip(std::string_view name) const;
    std::optional<Bytes> readFromFolder(std::string_view name) const;

    eacp::FilePath path;
    std::optional<eacp::Zip::Reader> zip;
};

} // namespace Emulate
