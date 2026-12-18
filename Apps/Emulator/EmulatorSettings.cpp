#include "EmulatorSettings.h"

namespace Emulate
{
eacp::Settings::Store makeSettingsStore(const std::optional<std::string>& file)
{
    auto path = file ? eacp::FilePath::fromNative(*file)
                     : eacp::Settings::Store::getDefaultFile();

    return eacp::Settings::Store {path, EmulatorSettings::version};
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
} // namespace Emulate
