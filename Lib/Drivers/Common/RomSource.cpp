#include "RomSource.h"

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Strings.h>

#include <string>

namespace Emulate
{
namespace
{
std::string baseNameOf(std::string_view name)
{
    auto slash = name.find_last_of("/\\");
    auto base = slash == std::string_view::npos ? name : name.substr(slash + 1);
    return eacp::Strings::toLower(base);
}

bool isNamed(std::string_view candidate, std::string_view name)
{
    return baseNameOf(candidate) == baseNameOf(name);
}

// A download often wraps the ROM set in a second zip. When an archive holds
// nothing but one .zip, that inner archive is the set. One level only.
std::optional<Bytes> innerZipOf(const eacp::Zip::Reader& zip)
{
    auto inner = std::optional<std::string> {};

    for (auto& entry: zip.entries())
    {
        if (entry.isDirectory)
            continue;

        if (inner || !baseNameOf(entry.name).ends_with(".zip"))
            return std::nullopt;

        inner = entry.name;
    }

    return inner ? zip.read(*inner) : std::nullopt;
}
} // namespace

RomSource::RomSource(const eacp::FilePath& folderOrZip)
    : path(folderOrZip)
{
    if (!path.hasExtension("zip"))
        return;

    zip.emplace(path);

    if (!zip->isValid())
        return;

    if (auto inner = innerZipOf(*zip))
        zip.emplace(std::move(*inner));
}

bool RomSource::isValid() const
{
    if (zip)
        return zip->isValid();

    return eacp::Files::isDirectory(path);
}

std::optional<Bytes> RomSource::read(std::string_view name) const
{
    if (!isValid())
        return std::nullopt;

    return zip ? readFromZip(name) : readFromFolder(name);
}

eacp::Vector<RomSourceFile> RomSource::listFiles() const
{
    auto files = eacp::Vector<RomSourceFile> {};

    if (!isValid())
        return files;

    if (zip)
    {
        for (auto& entry: zip->entries())
            if (!entry.isDirectory)
                files.add(
                    {baseNameOf(entry.name), static_cast<std::int64_t>(entry.size)});

        return files;
    }

    for (auto& file: eacp::Files::listFiles(path))
        files.add({eacp::Strings::toLower(file.fileName()),
                   static_cast<std::int64_t>(eacp::File {file}.size())});

    return files;
}

std::optional<Bytes> RomSource::readFromZip(std::string_view name) const
{
    if (auto bytes = zip->read(name))
        return bytes;

    for (auto& entry: zip->entries())
        if (!entry.isDirectory && isNamed(entry.name, name))
            return zip->read(entry.name);

    return std::nullopt;
}

std::optional<Bytes> RomSource::readFromFolder(std::string_view name) const
{
    for (auto& file: eacp::Files::listFiles(path))
    {
        if (!isNamed(file.fileName(), name))
            continue;

        auto text = eacp::Files::readFile(file);
        auto bytes = Bytes {};
        bytes.reserve(static_cast<int>(text.size()));

        for (auto character: text)
            bytes.add(static_cast<std::uint8_t>(character));

        return bytes;
    }

    return std::nullopt;
}

} // namespace Emulate
