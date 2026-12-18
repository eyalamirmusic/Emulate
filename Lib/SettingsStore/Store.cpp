#include "Store.h"

#include <eacp/Core/Utils/Files.h>

#include <Miro/Json.h>

#include <exception>
#include <utility>

namespace eacp::Settings
{
namespace
{
constexpr auto versionKey = "version";
constexpr auto settingsKey = "settings";

// The file's version, or 0 when it has none a number can be read from.
int readVersion(const Miro::Json::Object& file)
{
    auto* version = Miro::Json::find(file, versionKey);

    if (version == nullptr || !version->isInteger())
        return 0;

    return static_cast<int>(version->asInteger());
}

bool isSameKind(const Miro::JSON& a, const Miro::JSON& b)
{
    return (a.isNull() && b.isNull()) || (a.isBool() && b.isBool())
           || (a.isNumber() && b.isNumber()) || (a.isString() && b.isString())
           || (a.isArray() && b.isArray()) || (a.isObject() && b.isObject());
}

void layOver(Miro::JSON& defaults, const Miro::JSON& file)
{
    if (defaults.isObject() && file.isObject())
    {
        auto& merged = defaults.asObject();

        for (auto& [key, value]: file.asObject())
        {
            if (auto* existing = Miro::Json::find(merged, key))
                layOver(*existing, value);
            else
                merged.emplace(key, value);
        }
    }
    else if (defaults.isNull() || isSameKind(defaults, file))
    {
        defaults = file;
    }
}

void emptyArrays(Miro::JSON& json)
{
    if (json.isArray())
        json = Miro::Json::Array {};
    else if (json.isObject())
        for (auto& entry: json.asObject())
            emptyArrays(entry.second);
}
} // namespace

Store::Store(FilePath fileToUse, int versionToUse)
    : file(std::move(fileToUse))
    , version(versionToUse)
{
}

FilePath Store::getDefaultFile(std::string_view fileName)
{
    return FilePath::appSupportDirectory() / fileName;
}

const FilePath& Store::getFile() const noexcept
{
    return file;
}

int Store::getVersion() const noexcept
{
    return version;
}

int Store::getLoadedVersion() const noexcept
{
    return loadedVersion;
}

Miro::JSON Store::withDefaults(Miro::JSON defaults, const Miro::JSON& file)
{
    layOver(defaults, file);
    return defaults;
}

Miro::JSON Store::withEmptyArrays(Miro::JSON json)
{
    emptyArrays(json);
    return json;
}

LoadResult Store::read(Miro::JSON& settings)
{
    loadedVersion = 0;

    if (!Files::isFile(file))
        return Files::exists(file) ? LoadResult::unreadable : LoadResult::missing;

    try
    {
        auto parsed = Miro::Json::parse(Files::readFile(file));

        if (!parsed.isObject())
            return LoadResult::unreadable;

        auto& object = parsed.asObject();
        auto* found = Miro::Json::find(object, settingsKey);

        if (found == nullptr || !found->isObject())
            return LoadResult::unreadable;

        auto fileVersion = readVersion(object);
        settings = std::move(*found);

        if (fileVersion < version && upgrade)
            upgrade(settings, fileVersion);

        loadedVersion = fileVersion;
        return LoadResult::loaded;
    }
    catch (const std::exception&)
    {
        return LoadResult::unreadable;
    }
}

bool Store::write(const Miro::JSON& settings) const
{
    auto object = Miro::Json::Object {};
    object[versionKey] = version;
    object[settingsKey] = settings;

    try
    {
        Files::createDirectories(file.parentDirectory());
        Files::writeFileAtomically(file, Miro::Json::print(object, 4) + "\n");
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}

} // namespace eacp::Settings
