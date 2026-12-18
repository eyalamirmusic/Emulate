#include "EmulatorSettings.h"

#include <eacp/Core/Utils/Files.h>

namespace Emulate
{
eacp::Settings::Store makeSettingsStore(const std::optional<std::string>& file)
{
    auto path = file ? eacp::FilePath::fromNative(*file)
                     : eacp::Settings::Store::getDefaultFile();

    auto store = eacp::Settings::Store {path, EmulatorSettings::version};

    store.upgrade = [](Miro::JSON& settings, int fileVersion)
    {
        if (fileVersion < 2)
            upgradeControlsFromVersion1(settings);
    };

    return store;
}

EmulatorSettings applyCommandLine(EmulatorSettings settings,
                                  const CommandLine& commandLine)
{
    if (commandLine.crt)
        settings.crt = *commandLine.crt;

    if (commandLine.pacing)
        settings.pacing = *commandLine.pacing;

    return settings;
}

namespace
{
// --games as a full path, or empty without it.
std::string getFullGameListPath(const CommandLine& commandLine)
{
    if (!commandLine.games)
        return {};

    auto path = eacp::FilePath::fromNative(*commandLine.games);
    return eacp::Files::absolute(path).lexicallyNormal().str();
}
} // namespace

EmulatorSettings rememberGameList(EmulatorSettings settings,
                                  const CommandLine& commandLine)
{
    if (auto path = getFullGameListPath(commandLine); !path.empty())
        settings.gameLists.addIfNotThere(path);

    return settings;
}

eacp::Vector<std::string> addStoredGameLists(const EmulatorSettings& settings,
                                             const CommandLine& commandLine)
{
    auto given = getFullGameListPath(commandLine);
    auto errors = eacp::Vector<std::string> {};

    for (auto& path: settings.gameLists)
        if (path != given)
            if (auto error = addGameList(path); !error.empty())
                errors.add(error);

    return errors;
}
} // namespace Emulate
