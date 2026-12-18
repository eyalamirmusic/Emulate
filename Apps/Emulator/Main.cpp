#include "AudioOutput.h"
#include "Controls.h"
#include "EmulationThread.h"
#include "ScreenView.h"
#include "Debugger/DebuggerOverlay.h"

#include <MachineList.h>

#include <eacp/Core/App/Args.h>
#include <eacp/Core/App/App.h>
#include <eacp/Core/Threads/Timer.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>
#include <eacp/Graphics/Graphics.h>
#include <eacp/Graphics/Graphics/Keyboard.h>
#include <eacp/Graphics/Input/GameInput.h>

#include <optional>

namespace
{
using namespace Emulate;

namespace Keys = eacp::Graphics::KeyCode;

constexpr int initialScale = 3;

eacp::Graphics::WindowOptions emulatorWindowOptions(const DriverInfo& driver)
{
    auto [width, height] = getDisplaySize(driver.machine);

    auto options = eacp::Graphics::WindowOptions {};
    options.title = "Emulate: " + driver.name;
    options.width = width * initialScale;
    options.height = height * initialScale;
    options.minWidth = width;
    options.minHeight = height;
    options.flags = {eacp::Graphics::WindowFlags::Titled,
                     eacp::Graphics::WindowFlags::Closable,
                     eacp::Graphics::WindowFlags::Miniaturizable,
                     eacp::Graphics::WindowFlags::Resizable};
    return options;
}

std::string describe(const AudioOutput::Status& status)
{
    return eacp::Strings::format(
        "audio: underruns {}, dropped frames {}, fill {:.2f}, ratio {:.5f}{}",
        status.underruns,
        status.droppedFrames,
        status.fillLevel,
        status.ratioAdjust,
        status.isAtRateLimit ? " (at its limit)" : "");
}

// `Emulator [--machine <name>] [--roms <folder, zip or image>] [--rom-file
// <name>]... [--games <list.json>]`. ROMs without a machine are identified.
struct CommandLine
{
    std::string machine;
    MachineSettings settings;
    std::optional<std::string> games;
    std::optional<std::string> crt;
};

CommandLine parseCommandLine()
{
    auto commandLine = CommandLine {};

    auto cli = eacp::Args::Parser {
        "Emulator",
        "Runs a machine in a window, with its sound on the default output."};
    cli.option("--machine", "-m", commandLine.machine, "the machine to run");
    cli.option("--roms", commandLine.settings.roms, "a ROM folder, zip or image");
    cli.option("--rom-file",
               commandLine.settings.romFiles,
               "a ROM file name in the folder or zip, repeated in socket order");
    cli.option("--games", commandLine.games, "a JSON game list to add");
    cli.option("--crt", commandLine.crt, "the screen's look: off, clean or arcade");

    if (cli.exitCodeFor(cli.parse()))
        return {};

    if (commandLine.games)
        if (auto error = addGameList(*commandLine.games); !error.empty())
            eacp::Console::printError(error);

    return commandLine;
}

eacp::FilePath getStateFile(const DriverInfo& driver)
{
    return eacp::FilePath::appSupportDirectory() / "States"
           / (driver.name + ".state");
}

// One machine running: the machine, its emulation thread and its sound. Made
// and destroyed on the main thread; destroying it stops the thread first.
struct Session
{
    Session(const DriverInfo& driverToUse, eacp::OwningPointer<Machine> machineToUse)
        : driver(driverToUse)
        , machine(std::move(machineToUse))
    {
        emulation.onAudio = [this](const AudioBlock& block) { audio.push(block); };
        emulation.start();
    }

    ~Session() { emulation.stop(); }

    DriverInfo driver;
    eacp::OwningPointer<Machine> machine;
    AudioOutput audio {machine->getInfo()};
    EmulationThread emulation {*machine, driver.name, getStateFile(driver)};
};

eacp::OwningPointer<Session> createSession(std::string_view name,
                                           const MachineSettings& settings)
{
    auto error = std::string {};
    auto* driver = resolveDriver(name, settings, error);

    if (driver == nullptr)
    {
        eacp::Console::printError(error);
        return {};
    }

    auto loaded = loadDriver(*driver, settings);

    if (!loaded.isValid())
    {
        eacp::Console::printError(loaded.error);
        return {};
    }

    return eacp::makeOwned<Session>(*driver, std::move(loaded.machine));
}

eacp::OwningPointer<Session> createStartingSession(const CommandLine& commandLine)
{
    if (auto session = createSession(commandLine.machine, commandLine.settings))
        return session;

    return createSession(getDefaultMachineName(), {});
}

CrtPreset getStartingPreset(const CommandLine& commandLine)
{
    if (!commandLine.crt)
        return CrtPreset::off;

    if (auto preset = parseCrtPreset(*commandLine.crt))
        return *preset;

    eacp::Console::printError("unknown --crt look: " + *commandLine.crt
                              + " (expected off, clean or arcade)");
    return CrtPreset::off;
}
} // namespace

// The machine runs on its own thread, one frame per display refresh: each
// refresh the view hands the emulation thread the controls held now, asks it for
// a frame and shows the newest one finished. Its sound goes through AudioSync to
// the default output. Keys beyond the cabinet's (see Controls.h): O opens a ROM
// set (identified, replacing the running machine), F5 saves the state file, F7
// loads it, R or Backspace held rewinds, and F2 cycles the screen's look (Off,
// Clean scanlines, Arcade CRT; kept for this run only, as eacp has no settings
// store yet).
struct EmulatorApp
{
    EmulatorApp()
    {
        view.onRefresh = [this] { onRefresh(); };
        view.takePicture = [this] { return session->emulation.takePicture(); };
        view.setRotation(session->machine->getInfo().rotation);
        view.setPreset(getStartingPreset(commandLine));

        overlay.connect(session->emulation.getDebugBridge(), session->audio);
        window.setContentView(overlay);
    }

    void onRefresh()
    {
        auto& frame = input.snapshot();
        auto& emulation = session->emulation;

        // F12 shows the debugger; while it has the keyboard, keys are its.
        overlay.update(frame);

        if (overlay.wantsKeyboard())
        {
            emulation.setInputs({});
            emulation.requestFrame();
            return;
        }

        if (frame.wasPressed(Keys::O))
            chooseRoms();

        if (frame.wasPressed(Keys::F5))
            emulation.requestSave();

        if (frame.wasPressed(Keys::F7))
            emulation.requestLoad();

        if (frame.wasPressed(Keys::F2))
            cyclePreset();

        emulation.setRewinding(frame.isDown(Keys::R) || frame.isDown(Keys::Delete));
        emulation.setInputs(readControls(frame));
        emulation.requestFrame();
    }

    void cyclePreset()
    {
        auto preset = getNextPreset(view.getPreset());
        view.setPreset(preset);
        eacp::Console::print("screen: " + std::string(getName(preset)));
    }

    void chooseRoms()
    {
        auto options = eacp::Apps::FilePickerOptions {};
        options.title = "Open a ROM set (a zip or an 8K image)";

        eacp::Apps::chooseFileAsync(options,
                                    [this](const std::optional<std::string>& path)
                                    {
                                        if (path)
                                            openRoms(*path);
                                    });
    }

    // The new machine is loaded while the old one still runs, so a set that
    // fails to load leaves it running.
    void openRoms(const std::string& path)
    {
        auto settings = MachineSettings {path, {}};
        auto error = std::string {};
        auto* driver = resolveDriver({}, settings, error);
        auto loaded = driver != nullptr ? loadDriver(*driver, settings)
                                        : LoadedMachine {{}, error};

        if (!loaded.isValid())
        {
            eacp::Console::printError(loaded.error);
            return;
        }

        auto& info = loaded.machine->getInfo();
        window.setTitle("Emulate: " + driver->name);
        view.setRotation(info.rotation);

        session.reset();
        session = eacp::makeOwned<Session>(*driver, std::move(loaded.machine));
        overlay.connect(session->emulation.getDebugBridge(), session->audio);
    }

    // Once a second, on the main thread: a line whenever the audio sync's
    // signals change. Underruns, drops and a ratio held at its limit are what
    // would switch pacing over to the audio clock.
    void reportAudio()
    {
        auto status = session->audio.getStatus();

        if (!status.isRunning || status == lastStatus)
            return;

        auto changed = !lastStatus.isRunning
                       || status.underruns != lastStatus.underruns
                       || status.droppedFrames != lastStatus.droppedFrames
                       || status.isAtRateLimit != lastStatus.isAtRateLimit;

        if (changed)
            eacp::Console::printError(describe(status));

        lastStatus = status;
    }

    CommandLine commandLine = parseCommandLine();
    eacp::OwningPointer<Session> session = createStartingSession(commandLine);
    ScreenView view;
    DebuggerOverlay overlay {view};
    eacp::Graphics::Window window {emulatorWindowOptions(session->driver)};
    eacp::Graphics::GameInput input {window};
    AudioOutput::Status lastStatus;
    eacp::Threads::Timer statusTimer {[this] { reportAudio(); }, 1};
};

int main(int argc, char* argv[])
{
    return eacp::Apps::run<EmulatorApp>(argc, argv);
}
