#include "AudioOutput.h"
#include "CommandLine.h"
#include "Controls.h"
#include "EmulationThread.h"
#include "EmulatorSettings.h"
#include "ScreenView.h"
#include "Debugger/DebuggerOverlay.h"

#include <MachineList.h>

#include <eacp/Core/App/Alert.h>
#include <eacp/Core/App/App.h>
#include <eacp/Core/Threads/Timer.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>
#include <eacp/Graphics/Graphics.h>
#include <eacp/Graphics/Graphics/Keyboard.h>
#include <eacp/Graphics/Input/GameInput.h>

#include <functional>
#include <optional>
#include <utility>

namespace
{
using namespace Emulate;

namespace Keys = eacp::Graphics::KeyCode;

constexpr int initialScale = 3;

// The window opens where it was left, and at the size it had when that was for
// the same machine.
eacp::Graphics::WindowOptions emulatorWindowOptions(const DriverInfo& driver,
                                                    const WindowPlacement& placement)
{
    auto [width, height] = getDisplaySize(driver.machine);

    auto options = eacp::Graphics::WindowOptions {};
    options.title = "Emulate: " + driver.name;
    options.width = width * initialScale;
    options.height = height * initialScale;
    options.minWidth = width;
    options.minHeight = height;

    if (placement.isSaved)
    {
        options.initialPosition = eacp::Graphics::Point {placement.x, placement.y};

        if (placement.machine == driver.name && placement.width > 0
            && placement.height > 0)
        {
            options.width = placement.width;
            options.height = placement.height;
        }
    }

    options.flags = {eacp::Graphics::WindowFlags::Titled,
                     eacp::Graphics::WindowFlags::Closable,
                     eacp::Graphics::WindowFlags::Miniaturizable,
                     eacp::Graphics::WindowFlags::Resizable};
    return options;
}

std::string
    describe(const Pacing& pacing, double machineHz, std::optional<double> displayHz)
{
    auto display = displayHz ? eacp::Strings::format("{:.2f} Hz", *displayHz)
                             : std::string {"not measured yet"};
    auto how = std::string {"by the display, a frame every refresh"};

    if (pacing.isByAudio)
        how = "by audio";
    else if (pacing.refreshesPerFrame > 1)
        how = eacp::Strings::format("by the display, a frame every {} refreshes",
                                    pacing.refreshesPerFrame);

    return eacp::Strings::format(
        "pacing: {} (machine {:.3f} Hz, display {})", how, machineHz, display);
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

// The stored settings, or the defaults when there are none or they cannot be
// read. A file that cannot be read is said on stderr and copied aside to
// <file>.bad before the next save replaces it.
EmulatorSettings loadSettings(eacp::Settings::Store& store)
{
    auto settings = EmulatorSettings {};

    if (store.load(settings) == eacp::Settings::LoadResult::unreadable)
    {
        auto& file = store.getFile();
        auto copy = eacp::FilePath {file.str() + ".bad"};
        eacp::Files::copyFile(file, copy);
        eacp::Console::printError("settings: could not read " + file.nativeString()
                                  + ", using the defaults (a copy is in "
                                  + copy.nativeString() + ")");
    }

    return settings;
}

// The stored game lists, added once per process (an app made again by
// Apps::restart finds them added), saying on stderr which could not be.
void addStoredGameListsOnce(const EmulatorSettings& settings,
                            const CommandLine& commandLine)
{
    static auto isAdded = false;

    if (std::exchange(isAdded, true))
        return;

    for (auto& error: addStoredGameLists(settings, commandLine))
        eacp::Console::printError("game lists: " + error);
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
        emulation.getAudioWanted = [this] { return audio.getFramesWanted(); };
        emulation.start();
    }

    ~Session() { emulation.stop(); }

    DriverInfo driver;
    eacp::OwningPointer<Machine> machine;
    AudioOutput audio {machine->getInfo()};
    EmulationThread emulation {*machine, driver.name, getStateFile(driver)};
};

// The machine main() loaded before the loop started, taken once. An app made
// again (Apps::restart) loads it again.
eacp::OwningPointer<Session> createStartingSession(const CommandLine& commandLine,
                                                   LoadedMachine& starting)
{
    if (!starting.isValid())
        starting = loadDriver(*commandLine.driver, commandLine.settings);

    return eacp::makeOwned<Session>(*commandLine.driver,
                                    std::move(starting.machine));
}
} // namespace

// The machine runs on its own thread, one frame per display refresh: each
// refresh the view hands the emulation thread the controls held now, asks it for
// a frame and shows the newest one finished. Its sound goes through AudioSync to
// the default output. When the machine's rate is too far from the display's
// for the audio's resampling to absorb (or --pacing says so), the frames are
// paced by audio instead: see Pacing.h. The display's rate is measured from
// the refreshes, and the choice made again once a second. Keys beyond the
// cabinet's (see Controls.h): O opens a ROM set (identified, replacing the
// running machine), F5 saves the state file, F7 loads it, R or Backspace held
// rewinds, and F2 cycles the screen's look (Off, Clean scanlines, Arcade CRT).
// The look, the controls, the pacing, the ROM picker's folder and the window's
// placement are kept between runs (EmulatorSettings.h), and so is a --games
// list, which later runs add for O without the option; --crt and --pacing
// override them for one run without being saved.
struct EmulatorApp
{
    EmulatorApp(const CommandLine& commandLine, LoadedMachine& starting)
        : settingsStore(makeSettingsStore(commandLine.settingsFile))
        , settings(rememberGameList(loadSettings(settingsStore), commandLine))
        , session(createStartingSession(commandLine, starting))
    {
        addStoredGameListsOnce(settings, commandLine);

        auto runSettings = applyCommandLine(settings, commandLine);
        requestedPacing = runSettings.pacing;

        view.onRefresh = [this](double time) { onRefresh(time); };
        view.takePicture = [this] { return session->emulation.takePicture(); };
        view.setRotation(session->machine->getInfo().rotation);
        view.setPreset(runSettings.crt);

        overlay.connect(session->emulation.getDebugBridge(), session->audio);
        window.setContentView(overlay);
        trackWindowPlacement();
        updatePacing();
    }

    // The window's placement is saved as the app closes.
    ~EmulatorApp() { saveSettings(); }

    // Kept up to date as the window moves and resizes, since by the time the
    // app is destroyed its window may already be gone.
    void trackWindowPlacement()
    {
        auto position = window.getPosition();
        auto size = window.getSize();

        auto& placement = settings.window;
        placement.isSaved = true;
        placement.x = position.x;
        placement.y = position.y;
        placement.width = static_cast<int>(size.x);
        placement.height = static_cast<int>(size.y);
        placement.machine = session->driver.name;

        window.events.onMoved = [this](eacp::Graphics::Point moved)
        {
            settings.window.x = moved.x;
            settings.window.y = moved.y;
        };
    }

    void onResized(int width, int height)
    {
        settings.window.width = width;
        settings.window.height = height;
    }

    void saveSettings()
    {
        if (!settingsStore.save(settings))
            eacp::Console::printError("settings: could not write "
                                      + settingsStore.getFile().nativeString());
    }

    void onRefresh(double time)
    {
        refreshRate.addRefresh(time);

        auto& frame = input.snapshot();
        auto& emulation = session->emulation;

        // F12 shows the debugger; while it has the keyboard, keys are its.
        overlay.update(frame);

        if (overlay.wantsKeyboard())
        {
            emulation.setInputs({});
            requestFrame();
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
        emulation.setInputs(controls.read(frame));
        requestFrame();
    }

    // Paced by the display, every refreshesPerFrame-th refresh; paced by
    // audio, every refresh (which then drives only rewinding and the debugger).
    void requestFrame()
    {
        if (++refreshesSinceRequest < pacing.refreshesPerFrame)
            return;

        refreshesSinceRequest = 0;
        session->emulation.requestFrame();
    }

    void updatePacing()
    {
        auto machineHz = session->machine->getInfo().frameRate.toHz();
        auto displayHz = refreshRate.getRate();
        auto chosen = choosePacing(requestedPacing,
                                   machineHz,
                                   displayHz,
                                   session->audio.getStatus().isRunning);

        if (chosen == pacing && hasReportedPacing)
            return;

        pacing = chosen;
        hasReportedPacing = true;
        session->emulation.setPacedByAudio(pacing.isByAudio);
        session->audio.setPacedByAudio(pacing.isByAudio);
        eacp::Console::printError(describe(pacing, machineHz, displayHz));
    }

    void cyclePreset()
    {
        auto preset = getNextPreset(view.getPreset());
        view.setPreset(preset);
        eacp::Console::print("screen: " + std::string(getName(preset)));

        settings.crt = preset;
        saveSettings();
    }

    void chooseRoms()
    {
        auto options = eacp::Apps::FilePickerOptions {};
        options.title = "Open a ROM set (a zip or an 8K image)";
        options.initialDirectory = settings.romFolder;

        eacp::Apps::chooseFileAsync(options,
                                    [this](const std::optional<std::string>& path)
                                    {
                                        if (path)
                                            openRoms(*path);
                                    });
    }

    // On the console and in an alert over the window; the running machine
    // carries on behind it.
    static void showOpenError(const std::string& path, const std::string& error)
    {
        eacp::Console::printError(error);

        auto alert = eacp::Apps::AlertOptions {};
        alert.title = "Can't open " + eacp::FilePath::fromNative(path).fileName();
        alert.message = error;
        alert.icon = eacp::Apps::AlertIcon::error;
        eacp::Apps::showAlert(alert);
    }

    // The new machine is loaded while the old one still runs, so a set that
    // fails to load leaves it running.
    void openRoms(const std::string& path)
    {
        auto roms = MachineSettings {path, {}};
        auto error = std::string {};
        auto* driver = resolveDriver({}, roms, error);
        auto loaded = driver != nullptr ? loadDriver(*driver, roms)
                                        : LoadedMachine {{}, error};

        if (!loaded.isValid())
        {
            showOpenError(path, loaded.error);
            return;
        }

        auto& info = loaded.machine->getInfo();
        window.setTitle("Emulate: " + driver->name);
        view.setRotation(info.rotation);

        settings.romFolder = eacp::FilePath::fromNative(path).parentDirectory().str();
        settings.window.machine = driver->name;
        saveSettings();

        session.reset();
        session = eacp::makeOwned<Session>(*driver, std::move(loaded.machine));
        overlay.connect(session->emulation.getDebugBridge(), session->audio);

        hasReportedPacing = false;
        updatePacing();
    }

    void onSecond()
    {
        updatePacing();
        reportAudio();
    }

    // A line whenever the audio sync's signals change: underruns, drops and a
    // ratio held at its limit.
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

    eacp::Graphics::WindowOptions makeWindowOptions()
    {
        auto options = emulatorWindowOptions(session->driver, settings.window);
        options.onResize = [this](int width, int height) { onResized(width, height); };
        return options;
    }

    // What is saved: the stored settings and the in-app changes to them, never
    // the command line's overrides.
    eacp::Settings::Store settingsStore;
    EmulatorSettings settings;
    Controls controls {settings.controls};

    eacp::OwningPointer<Session> session;
    ScreenView view;
    DebuggerOverlay overlay {view};
    eacp::Graphics::Window window {makeWindowOptions()};
    eacp::Graphics::GameInput input {window};
    AudioOutput::Status lastStatus;

    PacingMode requestedPacing = PacingMode::automatic;
    Pacing pacing;
    bool hasReportedPacing = false;
    RefreshRateMeter refreshRate;
    int refreshesSinceRequest = 0;

    eacp::Threads::Timer statusTimer {[this] { onSecond(); }, 1};
};

// The command line is read and the machine loaded before the loop starts, so
// a bad option, an unknown machine or ROMs that do not load exit with an error
// and no window.
int main(int argc, char* argv[])
{
    eacp::Apps::setCommandLineArgs(argc, argv);

    auto commandLine = CommandLine {};

    if (auto code = parseCommandLine(argc, argv, commandLine))
        return *code;

    auto starting = loadDriver(*commandLine.driver, commandLine.settings);

    if (!starting.isValid())
    {
        eacp::Console::printError("Emulator: " + starting.error);
        return 1;
    }

    return eacp::Apps::run<EmulatorApp>(std::cref(commandLine), std::ref(starting));
}
