// SettingsStore: a reflected struct saved as a versioned JSON file and loaded
// back forgivingly, in a temporary folder of its own.

#include <SettingsStore/Store.h>

#include <eacp/Core/Utils/Files.h>

#include <NanoTest/NanoTest.h>

#include <string>

namespace SettingsStoreTests
{
using namespace nano;
using eacp::FilePath;
using eacp::Settings::LoadResult;
using eacp::Settings::Store;

enum class Look
{
    plain,
    fancy
};

struct Inner
{
    int count = 3;
    std::string name = "inner";

    MIRO_REFLECT(count, name)
};

struct Example
{
    Look look = Look::plain;
    float volume = 0.5f;
    std::string path;
    eacp::Vector<std::string> keys {"A", "B"};
    Inner inner;

    MIRO_REFLECT(look, volume, path, keys, inner)
};

// A folder under the system's temporary one, removed with everything in it.
struct TempFolder
{
    TempFolder()
        : path(eacp::Files::nonexistentChild(
              FilePath::tempDirectory(), "SettingsStoreTests", ""))
    {
    }

    ~TempFolder() { eacp::Files::removeAll(path); }

    FilePath file(std::string_view name = "Settings.json") const
    {
        return path / name;
    }

    FilePath path;
};

void writeText(const FilePath& file, std::string_view text)
{
    eacp::Files::writeFile(file, text);
}

auto tRoundTrip = test("SettingsStore/roundTrip") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file("Nested/Folder/Settings.json"), 2};

    auto saved = Example {};
    saved.look = Look::fancy;
    saved.volume = 0.25f;
    saved.path = "C:/Games/roms";
    saved.keys = {"Space"};
    saved.inner.count = 7;
    check(store.save(saved));

    auto loaded = Example {};
    check(store.load(loaded) == LoadResult::loaded);
    check(store.getLoadedVersion() == 2);
    check(loaded.look == Look::fancy);
    check(loaded.volume == 0.25f);
    check(loaded.path == "C:/Games/roms");
    check(loaded.keys.size() == 1 && loaded.keys[0] == "Space");
    check(loaded.inner.count == 7);
    check(loaded.inner.name == "inner");
};

auto tReadable = test("SettingsStore/fileIsReadableJson") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file(), 4};
    check(store.save(Example {}));

    auto text = eacp::Files::readFile(store.getFile());
    check(text.find("\"version\": 4") != std::string::npos);
    check(text.find("\"look\": \"plain\"") != std::string::npos);
    check(text.find('\n') != std::string::npos);
};

auto tMissing = test("SettingsStore/missingFileKeepsDefaults") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file()};

    auto loaded = Example {};
    loaded.volume = 0.75f;
    check(store.load(loaded) == LoadResult::missing);
    check(store.getLoadedVersion() == 0);
    check(loaded.volume == 0.75f);
    check(loaded.look == Look::plain);
};

auto tCorrupt = test("SettingsStore/corruptFileKeepsDefaults") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file()};

    for (auto text: {"", "{ not json", "[1, 2, 3]", "{\"version\": 1}",
                     "{\"version\": 1, \"settings\": 5}", "\x01\x02\xff"})
    {
        writeText(store.getFile(), text);

        auto loaded = Example {};
        check(store.load(loaded) == LoadResult::unreadable);
        check(loaded.volume == 0.5f);
        check(loaded.keys.size() == 2);
    }
};

auto tFolder = test("SettingsStore/folderInPlaceOfFileIsUnreadable") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file()};
    check(eacp::Files::createDirectories(store.getFile()));

    auto loaded = Example {};
    check(store.load(loaded) == LoadResult::unreadable);
    check(!store.save(loaded));
};

auto tUnknownKeys = test("SettingsStore/unknownKeysAndBadValuesAreIgnored") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file()};
    writeText(store.getFile(),
              R"({
                  "version": 1,
                  "extra": true,
                  "settings": {
                      "look": "fancy",
                      "volume": "loud",
                      "someday": [1, 2],
                      "inner": {"count": 9, "colour": "red"}
                  }
              })");

    auto loaded = Example {};
    check(store.load(loaded) == LoadResult::loaded);
    check(loaded.look == Look::fancy);
    check(loaded.volume == 0.5f);
    check(loaded.inner.count == 9);
    check(loaded.inner.name == "inner");
    check(loaded.keys.size() == 2);
};

Inner makeInner(int count, std::string name)
{
    auto inner = Inner {};
    inner.count = count;
    inner.name = std::move(name);
    return inner;
}

struct WithList
{
    eacp::Vector<Inner> items {makeInner(1, "first"), makeInner(2, "second")};

    MIRO_REFLECT(items)
};

auto tFreshElements = test("SettingsStore/listsAreReadIntoFreshElements") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file()};
    writeText(store.getFile(),
              R"({"version": 1, "settings": {"items": [{"count": 5}]}})");

    auto loaded = WithList {};
    check(store.load(loaded) == LoadResult::loaded);
    check(loaded.items.size() == 1);
    check(loaded.items[0].count == 5);
    check(loaded.items[0].name == "inner");
};

auto tWrongList = test("SettingsStore/listOfTheWrongKindKeepsDefault") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file()};
    writeText(store.getFile(),
              R"({"version": 1, "settings": {"items": "none", "keys": 3}})");

    auto loaded = WithList {};
    check(store.load(loaded) == LoadResult::loaded);
    check(loaded.items.size() == 2);
    check(loaded.items[1].name == "second");

    auto example = Example {};
    check(store.load(example) == LoadResult::loaded);
    check(example.keys.size() == 2);
};

auto tUnknownEnum = test("SettingsStore/unknownEnumNameKeepsDefault") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file()};
    writeText(store.getFile(),
              R"({"version": 1, "settings": {"look": "sparkly", "volume": 1}})");

    auto loaded = Example {};
    check(store.load(loaded) == LoadResult::loaded);
    check(loaded.look == Look::plain);
    check(loaded.volume == 1.f);
};

auto tUpgrade = test("SettingsStore/olderVersionIsUpgraded") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file(), 2};
    writeText(store.getFile(), R"({"version": 1, "settings": {"gain": 0.125}})");

    auto upgradedFrom = -1;
    store.upgrade = [&](Miro::JSON& settings, int fileVersion)
    {
        upgradedFrom = fileVersion;
        auto& object = settings.asObject();
        object["volume"] = object["gain"];
    };

    auto loaded = Example {};
    check(store.load(loaded) == LoadResult::loaded);
    check(upgradedFrom == 1);
    check(store.getLoadedVersion() == 1);
    check(loaded.volume == 0.125f);
};

auto tNoVersion = test("SettingsStore/fileWithoutVersionIsVersionZero") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file()};
    writeText(store.getFile(), R"({"settings": {"volume": 0.5}})");

    auto upgradedFrom = -1;
    store.upgrade = [&](Miro::JSON&, int fileVersion) { upgradedFrom = fileVersion; };

    auto loaded = Example {};
    check(store.load(loaded) == LoadResult::loaded);
    check(upgradedFrom == 0);
};

auto tNewer = test("SettingsStore/newerVersionIsReadAsItIs") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file(), 1};
    writeText(store.getFile(),
              R"({"version": 5, "settings": {"look": "fancy", "laterKey": 1}})");

    auto upgraded = false;
    store.upgrade = [&](Miro::JSON&, int) { upgraded = true; };

    auto loaded = Example {};
    check(store.load(loaded) == LoadResult::loaded);
    check(!upgraded);
    check(store.getLoadedVersion() == 5);
    check(loaded.look == Look::fancy);
};

auto tOverwrite = test("SettingsStore/saveReplacesTheWholeFile") = []
{
    auto folder = TempFolder {};
    auto store = Store {folder.file()};
    writeText(store.getFile(), "garbage");

    auto saved = Example {};
    saved.path = "second";
    check(store.save(saved));

    auto loaded = Example {};
    check(store.load(loaded) == LoadResult::loaded);
    check(loaded.path == "second");
};

auto tDefaultFile = test("SettingsStore/defaultFileIsInTheAppFolder") = []
{
    auto file = Store::getDefaultFile("Prefs.json");
    check(file.fileName() == "Prefs.json");
    check(file.parentDirectory() == FilePath::appSupportDirectory());
};
} // namespace SettingsStoreTests
