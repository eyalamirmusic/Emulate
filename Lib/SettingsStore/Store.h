#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <Miro/Reflect.h>

#include <functional>
#include <string_view>

namespace eacp::Settings
{

// What Store::load found.
enum class LoadResult
{
    // The file was read; every key it had that the settings know was taken.
    loaded,

    // There was no file yet (a first run): the settings were left alone.
    missing,

    // The file was there but could not be read, was not JSON, or not shaped
    // as a settings file: the settings were left alone.
    unreadable
};

// One reflected struct (MIRO_REFLECT) kept between runs as a human-readable
// JSON file:
//
//   {
//       "version": 1,
//       "settings": { ...the struct's fields... }
//   }
//
// Loading is forgiving, so a file a user edited by hand, or one an older or
// newer build wrote, never stops the app: the struct starts at its defaults,
// and only the keys the file has, with values of the right type, replace
// them. Unknown keys are ignored; a missing or broken file leaves the defaults
// as they are. A file written with an older version than the store's goes
// through `upgrade` first, which can rename or convert keys; one written by a
// newer build is read the same forgiving way. An `upgrade` that throws makes
// the file unreadable.
//
// Saving writes the whole struct atomically (to a temporary sibling, then
// renamed over the file), creating the folder first, so a crash mid-save
// leaves the previous file intact.
//
// Nothing here knows what the settings are. Use one Store per file, on one
// thread at a time.
class Store
{
public:
    // Called with the "settings" object of a file whose version is older than
    // the store's, and that version, before it is read into the struct.
    using Upgrade = std::function<void(Miro::JSON& settings, int fileVersion)>;

    // `file` is the whole path; getDefaultFile() is the usual one. `version`
    // is the settings format's: raise it when a key changes meaning.
    explicit Store(FilePath fileToUse, int versionToUse = 1);

    // `fileName` in this app's per-user folder (FilePath::appSupportDirectory:
    // Application Support on Apple platforms, Roaming AppData on Windows, the
    // XDG data home on Linux).
    static FilePath getDefaultFile(std::string_view fileName = "Settings.json");

    const FilePath& getFile() const noexcept;
    int getVersion() const noexcept;

    // The version the last load() found in the file; 0 when none was read.
    int getLoadedVersion() const noexcept;

    // Reads the file into `settings`, which should hold the defaults.
    //
    // The file is laid over the defaults' own JSON first (withDefaults), so
    // what it leaves out or has the wrong type for keeps its default. Lists
    // are then emptied before the result is read in, so a list from the file
    // is read into fresh elements rather than over the defaults' ones.
    template <typename T>
    LoadResult load(T& settings)
    {
        auto json = Miro::JSON {};
        auto result = read(json);

        if (result == LoadResult::loaded)
        {
            auto merged = withDefaults(Miro::toJSON(settings), json);
            Miro::fromJSON(settings, withEmptyArrays(merged));
            Miro::fromJSON(settings, merged);
        }

        return result;
    }

    // `defaults` with `file` laid over it: objects merge key by key (keys
    // only the file has are kept, for maps; a struct ignores them), and any
    // other value of the file's replaces the default when it is of the same
    // kind (a list for a list, a number for a number), or the default is
    // null. Lists are replaced whole.
    static Miro::JSON withDefaults(Miro::JSON defaults, const Miro::JSON& file);

    // `json` with every list in it emptied.
    static Miro::JSON withEmptyArrays(Miro::JSON json);

    // Writes `settings` as the whole file. False when it could not be written;
    // the old file, if any, is then left as it was.
    template <typename T>
    bool save(const T& settings) const
    {
        return write(Miro::toJSON(settings));
    }

    Upgrade upgrade;

private:
    LoadResult read(Miro::JSON& settings);
    bool write(const Miro::JSON& settings) const;

    FilePath file;
    int version;
    int loadedVersion = 0;
};

} // namespace eacp::Settings
