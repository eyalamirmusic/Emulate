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
} // namespace

RomSource::RomSource(const eacp::FilePath& folderOrZip)
    : path(folderOrZip)
{
    if (path.hasExtension("zip"))
        zip.emplace(path);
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
