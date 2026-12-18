#include "CommandLine.h"

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>

namespace Emulate
{
std::optional<int>
    parseCommandLine(int argc, const char* const* argv, CommandLine& commandLine)
{
    auto crt = std::optional<std::string> {};
    auto pacing = std::optional<std::string> {};

    auto cli = eacp::Args::Parser {
        "Emulator",
        "Runs a machine in a window, with its sound on the default output."};
    cli.option("--machine", "-m", commandLine.machine, "the machine to run");
    cli.option("--roms", commandLine.settings.roms, "a ROM folder, zip or image");
    cli.option("--rom-file",
               commandLine.settings.romFiles,
               "a ROM file name in the folder or zip, repeated in socket order");
    cli.option("--games", commandLine.games, "a JSON game list to add, and keep for later runs");
    cli.option("--crt", crt, "the screen's look")
        .choices({"off", "clean", "arcade"});
    cli.option("--pacing", pacing, "what paces the frames")
        .choices({"auto", "display", "audio"});
    cli.option("--settings",
               commandLine.settingsFile,
               "the settings file to use instead of the usual one");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
    {
        if (*code != 0)
            eacp::Console::printError("\n" + cli.helpText());

        return code;
    }

    if (crt)
        commandLine.crt = parseCrtPreset(*crt);

    if (pacing)
        commandLine.pacing = parsePacingMode(*pacing);

    if (commandLine.games)
        if (auto error = addGameList(*commandLine.games); !error.empty())
            return cli.fail(error);

    auto error = std::string {};
    commandLine.driver =
        resolveDriver(commandLine.machine, commandLine.settings, error);

    if (commandLine.driver == nullptr)
        return cli.fail(error);

    return std::nullopt;
}
} // namespace Emulate
