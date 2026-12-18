// The Emulator's command line: what it accepts goes on to the window, and a
// bad option or value stops it with a non-zero exit code before one opens.

#include <CommandLine.h>

#include <eacp/Core/App/Args.h>

#include <NanoTest/NanoTest.h>

#include <initializer_list>
#include <optional>

namespace EmulatorCommandLineTests
{
using namespace nano;
using Emulate::CommandLine;
using Emulate::CrtPreset;

std::optional<int> parse(std::initializer_list<const char*> args,
                         CommandLine& commandLine)
{
    auto argv = eacp::Vector<const char*> {"Emulator"};

    for (auto* arg: args)
        argv.add(arg);

    return Emulate::parseCommandLine(
        static_cast<int>(argv.size()), argv.data(), commandLine);
}

std::optional<int> parse(std::initializer_list<const char*> args)
{
    auto commandLine = CommandLine {};
    return parse(args, commandLine);
}

auto tNoOptions = test("EmulatorCommandLine/noOptionsRunTheDefault") = []
{
    auto commandLine = CommandLine {};
    check(!parse({}, commandLine).has_value());
    check(commandLine.driver != nullptr);
    check(commandLine.driver->name == Emulate::getDefaultMachineName());
    check(!commandLine.crt.has_value());
    check(!commandLine.pacing.has_value());
    check(!commandLine.settingsFile.has_value());
};

auto tValid = test("EmulatorCommandLine/validOptionsGoOn") = []
{
    auto name = std::string(Emulate::getDefaultMachineName());
    auto commandLine = CommandLine {};
    check(!parse({"--machine", name.c_str(), "--crt", "arcade"}, commandLine)
               .has_value());
    check(commandLine.driver != nullptr);
    check(commandLine.crt == CrtPreset::arcadeCrt);
};

auto tHelp = test("EmulatorCommandLine/helpExitsWithZero") = []
{ check(parse({"--help"}) == 0); };

auto tUnknownOption = test("EmulatorCommandLine/unknownOptionFails") = []
{ check(parse({"--bogus"}) == eacp::Args::badArguments); };

auto tStrayArgument = test("EmulatorCommandLine/strayArgumentFails") = []
{ check(parse({"stray"}) == eacp::Args::badArguments); };

auto tMissingValue = test("EmulatorCommandLine/missingValueFails") = []
{ check(parse({"--machine"}) == eacp::Args::badArguments); };

auto tBadCrt = test("EmulatorCommandLine/unknownCrtLookFails") = []
{ check(parse({"--crt", "sepia"}) == eacp::Args::badArguments); };

auto tPacing = test("EmulatorCommandLine/pacingIsRead") = []
{
    auto commandLine = CommandLine {};
    check(!parse({"--pacing", "auto"}, commandLine).has_value());
    check(commandLine.pacing == Emulate::PacingMode::automatic);

    check(!parse({"--pacing", "audio"}, commandLine).has_value());
    check(commandLine.pacing == Emulate::PacingMode::audio);

    check(!parse({"--pacing", "display"}, commandLine).has_value());
    check(commandLine.pacing == Emulate::PacingMode::display);
};

auto tSettingsFile = test("EmulatorCommandLine/settingsFileIsRead") = []
{
    auto commandLine = CommandLine {};
    check(!parse({"--settings", "some/where.json"}, commandLine).has_value());
    check(commandLine.settingsFile == std::optional<std::string> {"some/where.json"});
};

auto tBadPacing = test("EmulatorCommandLine/unknownPacingFails") = []
{ check(parse({"--pacing", "vsync"}) == eacp::Args::badArguments); };

auto tUnknownMachine = test("EmulatorCommandLine/unknownMachineFails") = []
{ check(parse({"--machine", "no-such-machine"}) == eacp::Args::badArguments); };

auto tMissingGames = test("EmulatorCommandLine/missingGameListFails") = []
{ check(parse({"--games", "no/such/list.json"}) == eacp::Args::badArguments); };
} // namespace EmulatorCommandLineTests
