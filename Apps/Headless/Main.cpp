#include <MachineList.h>

#include <eacp/Core/App/App.h>
#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <optional>
#include <string>

namespace
{
struct Options
{
    std::string machine;
    Emulate::MachineSettings settings;
    std::optional<std::string> games;
    int frames = 60;
    std::optional<int> saveAt;
    std::string stateFile = "Headless.state";
    std::optional<std::string> load;
    bool list = false;
};

void listMachines()
{
    for (auto& driver: Emulate::getDriverRegistry().getDrivers())
        eacp::Console::print(
            eacp::Strings::format("{}  {}{}",
                                  driver.name,
                                  driver.description,
                                  driver.needsRoms() ? " (needs ROMs)" : ""));
}

bool reportIfFailed(const std::string& error)
{
    if (!error.empty())
        eacp::Console::printError(error);

    return !error.empty();
}

bool saveStateIfDue(Emulate::Machine& machine,
                    const Emulate::DriverInfo& driver,
                    const Options& options)
{
    if (options.saveAt != machine.getFrameNumber())
        return true;

    if (reportIfFailed(
            Emulate::saveStateFile(machine, driver.name, options.stateFile)))
        return false;

    eacp::Console::printError(eacp::Strings::format(
        "saved state before frame {} to {}", *options.saveAt, options.stateFile));
    return true;
}

void printFrame(const Emulate::Frame& frame)
{
    eacp::Console::print(
        eacp::Strings::format("frame {} video {} audio {}",
                              frame.number,
                              eacp::Strings::formatHex(frame.picture.hash()),
                              eacp::Strings::formatHex(frame.audio.hash())));
}

int runMachine(const Options& options)
{
    auto error = std::string {};
    auto* driver = Emulate::resolveDriver(options.machine, options.settings, error);

    if (driver == nullptr)
    {
        eacp::Console::printError(error + " (--list shows the machines)");
        return 1;
    }

    auto loaded = Emulate::loadDriver(*driver, options.settings);

    if (reportIfFailed(loaded.error))
        return 1;

    auto& machine = *loaded.machine;

    if (options.load
        && reportIfFailed(
            Emulate::loadStateFile(machine, driver->name, *options.load)))
        return 1;

    if (!saveStateIfDue(machine, *driver, options))
        return 1;

    for (auto i = 0; i < options.frames; ++i)
    {
        printFrame(machine.runFrame());

        if (!saveStateIfDue(machine, *driver, options))
            return 1;
    }

    return 0;
}

int runHeadless()
{
    auto options = Options {};

    auto cli = eacp::Args::Parser {
        "Headless",
        "Runs a machine without a window or audio device and prints a hash of "
        "each frame's picture and sound."};
    cli.option("--machine",
               "-m",
               options.machine,
               "the machine to run (default: the test pattern, or the one the "
               "ROMs are identified as)");
    cli.option("--roms",
               options.settings.roms,
               "a ROM folder, zip or image, for machines that need one");
    cli.option("--rom-file",
               options.settings.romFiles,
               "a ROM file name in the folder or zip, repeated in socket order");
    cli.option("--games", options.games, "a JSON game list to add to the machines");
    cli.option("--frames", "-n", options.frames, "how many frames to run")
        .atLeast(0);
    cli.option("--save-at",
               options.saveAt,
               "save a state file once this many frames have run (the machine's "
               "frame number), to --state-file")
        .atLeast(0);
    cli.option("--state-file", options.stateFile, "where --save-at writes");
    cli.option("--load", options.load, "a state file to start from");
    cli.flag("--list", options.list, "list the machines and exit");

    if (auto code = cli.exitCodeFor(cli.parse()))
        return *code;

    if (options.games && reportIfFailed(Emulate::addGameList(*options.games)))
        return 1;

    if (options.list)
    {
        listMachines();
        return 0;
    }

    return runMachine(options);
}
} // namespace

int main(int argc, char* argv[])
{
    return eacp::Apps::runConsole(argc, argv, runHeadless);
}
