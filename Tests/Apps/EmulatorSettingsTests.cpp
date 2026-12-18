// The Emulator's settings: kept between runs in a temporary folder, with the
// command line overriding them for one run, and the control mapping they hold
// read from input fed straight into eacp's GameInputQueue.

#include <EmulatorSettings.h>

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Graphics/Graphics/Keyboard.h>

#include <NanoTest/NanoTest.h>

#include <initializer_list>

namespace EmulatorSettingsTests
{
using namespace nano;
using eacp::FilePath;
using eacp::Graphics::GameInputQueue;
using eacp::Graphics::GamepadAxis;
using eacp::Graphics::GamepadButton;
using eacp::Settings::LoadResult;
using Emulate::Button;
using Emulate::CommandLine;
using Emulate::Controls;
using Emulate::CrtPreset;
using Emulate::EmulatorSettings;
using Emulate::PacingMode;

namespace Keys = eacp::Graphics::KeyCode;

struct TempFolder
{
    TempFolder()
        : path(eacp::Files::nonexistentChild(
              FilePath::tempDirectory(), "EmulatorSettingsTests", ""))
    {
    }

    ~TempFolder() { eacp::Files::removeAll(path); }

    std::string file() const { return (path / "Settings.json").str(); }

    FilePath path;
};

CommandLine parse(std::initializer_list<const char*> args)
{
    auto argv = eacp::Vector<const char*> {"Emulator"};

    for (auto* arg: args)
        argv.add(arg);

    auto commandLine = CommandLine {};
    check(!Emulate::parseCommandLine(
               static_cast<int>(argv.size()), argv.data(), commandLine)
               .has_value());
    return commandLine;
}

EmulatorSettings load(eacp::Settings::Store& store)
{
    auto settings = EmulatorSettings {};
    store.load(settings);
    return settings;
}

auto tRoundTrip = test("EmulatorSettings/roundTrip") = []
{
    auto folder = TempFolder {};
    auto store = Emulate::makeSettingsStore(folder.file());
    check(store.getVersion() == EmulatorSettings::version);

    auto saved = EmulatorSettings {};
    saved.crt = CrtPreset::arcadeCrt;
    saved.pacing = PacingMode::audio;
    saved.romFolder = "/home/someone/roms";
    saved.window.isSaved = true;
    saved.window.x = 120.f;
    saved.window.y = 80.f;
    saved.window.width = 672;
    saved.window.height = 768;
    saved.window.machine = "midway8080bw";
    saved.controls.bindings[0].keys = {"Q"};
    saved.controls.bindings[0].gamepad = 2;
    auto& last = saved.controls.bindings[saved.controls.bindings.size() - 1];
    last.keys = {"F12"};
    check(store.save(saved));

    auto loaded = EmulatorSettings {};
    check(store.load(loaded) == LoadResult::loaded);
    check(loaded.crt == CrtPreset::arcadeCrt);
    check(loaded.pacing == PacingMode::audio);
    check(loaded.romFolder == "/home/someone/roms");
    check(loaded.window.isSaved);
    check(loaded.window.x == 120.f && loaded.window.y == 80.f);
    check(loaded.window.width == 672 && loaded.window.height == 768);
    check(loaded.window.machine == "midway8080bw");
    check(loaded.controls.bindings.size() == saved.controls.bindings.size());
    check(loaded.controls.bindings[0].keys.size() == 1);
    check(loaded.controls.bindings[0].keys[0] == "Q");
    check(loaded.controls.bindings[0].button == saved.controls.bindings[0].button);
    check(loaded.controls.bindings[0].gamepad == 2);

    auto& loadedLast = loaded.controls.bindings[loaded.controls.bindings.size() - 1];
    check(loadedLast.button == Button::p4Button6);
    check(loadedLast.button == last.button);
    check(loadedLast.keys.size() == 1 && loadedLast.keys[0] == "F12");
    check(loadedLast.gamepad == 3);
};

auto tGameLists = test("EmulatorSettings/gameListIsKeptForLaterRuns") = []
{
    auto folder = TempFolder {};
    check(eacp::Files::createDirectories(folder.path));

    auto list = (folder.path / "games.json").str();
    eacp::Files::writeFile(list, R"({"board": "midway8080bw", "games": [
        {"name": "keptgame", "roms": {"files": [{"name": "k.0", "size": 8192}]}}
    ]})");

    // --games adds the list as the command line is read.
    auto withList = parse({"--games", list.c_str()});
    check(Emulate::getDriverRegistry().find("keptgame") != nullptr);

    // It is kept as a full path.
    auto kept = eacp::Files::absolute(FilePath {list}).lexicallyNormal().str();
    auto store = Emulate::makeSettingsStore(folder.file());
    auto first = Emulate::rememberGameList(load(store), withList);
    check(first.gameLists.size() == 1);
    check(first.gameLists[0] == kept);

    // Given again, it is not kept twice, nor added a second time.
    first = Emulate::rememberGameList(first, withList);
    check(first.gameLists.size() == 1);
    check(Emulate::addStoredGameLists(first, withList).empty());
    check(store.save(first));

    // A later run without the option finds it stored; with nothing new
    // given, nothing more is kept. Adding it once more fails (its game is
    // there already), and a list that has gone is said too.
    auto later = Emulate::rememberGameList(load(store), parse({}));
    check(later.gameLists.size() == 1);
    check(later.gameLists[0] == kept);

    later.gameLists.add((folder.path / "gone.json").str());
    check(Emulate::addStoredGameLists(later, parse({})).size() == 2);
};

auto tMissing = test("EmulatorSettings/missingFileGivesDefaults") = []
{
    auto folder = TempFolder {};
    auto store = Emulate::makeSettingsStore(folder.file());

    auto settings = EmulatorSettings {};
    check(store.load(settings) == LoadResult::missing);
    check(settings.crt == CrtPreset::off);
    check(settings.pacing == PacingMode::automatic);
    check(!settings.window.isSaved);
    check(settings.controls.bindings.size()
          == Emulate::getDefaultControls().bindings.size());
};

auto tCorrupt = test("EmulatorSettings/corruptFileGivesDefaults") = []
{
    auto folder = TempFolder {};
    auto store = Emulate::makeSettingsStore(folder.file());
    eacp::Files::writeFile(store.getFile(), "{\"settings\": {\"crt\": ");

    auto settings = EmulatorSettings {};
    check(store.load(settings) == LoadResult::unreadable);
    check(settings.crt == CrtPreset::off);
    check(!settings.controls.bindings.empty());
};

auto tPartial = test("EmulatorSettings/handEditedFileKeepsTheRest") = []
{
    auto folder = TempFolder {};
    auto store = Emulate::makeSettingsStore(folder.file());
    eacp::Files::writeFile(store.getFile(),
                           R"({"version": 1, "settings": {
                               "crt": "cleanScanlines",
                               "pacing": "sometimes",
                               "fullScreen": true}})");

    auto settings = load(store);
    check(settings.crt == CrtPreset::cleanScanlines);
    check(settings.pacing == PacingMode::automatic);
    check(!settings.controls.bindings.empty());
};

auto tStoredOnly = test("EmulatorSettings/storedSettingsApplyWithoutOptions") = []
{
    auto stored = EmulatorSettings {};
    stored.crt = CrtPreset::cleanScanlines;
    stored.pacing = PacingMode::display;

    auto run = Emulate::applyCommandLine(stored, parse({}));
    check(run.crt == CrtPreset::cleanScanlines);
    check(run.pacing == PacingMode::display);
};

auto tOverride = test("EmulatorSettings/commandLineOverridesForTheRunOnly") = []
{
    auto folder = TempFolder {};
    auto store = Emulate::makeSettingsStore(folder.file());

    auto stored = EmulatorSettings {};
    stored.crt = CrtPreset::cleanScanlines;
    stored.pacing = PacingMode::display;
    check(store.save(stored));

    auto commandLine = parse({"--crt", "arcade", "--pacing", "audio"});
    auto loaded = load(store);
    auto run = Emulate::applyCommandLine(loaded, commandLine);
    check(run.crt == CrtPreset::arcadeCrt);
    check(run.pacing == PacingMode::audio);

    // What the app saves is the stored settings, which the run's override
    // left alone.
    check(loaded.crt == CrtPreset::cleanScanlines);
    check(store.save(loaded));
    check(load(store).crt == CrtPreset::cleanScanlines);
    check(load(store).pacing == PacingMode::display);
};

auto tOneOverride = test("EmulatorSettings/oneOptionLeavesTheOtherStored") = []
{
    auto stored = EmulatorSettings {};
    stored.crt = CrtPreset::arcadeCrt;
    stored.pacing = PacingMode::audio;

    auto run = Emulate::applyCommandLine(stored, parse({"--crt", "off"}));
    check(run.crt == CrtPreset::off);
    check(run.pacing == PacingMode::audio);
};

auto tKeyNames = test("EmulatorControls/keyNamesAreFound") = []
{
    check(Emulate::findKeyCode("Space") == Keys::Space);
    check(Emulate::findKeyCode("leftarrow") == Keys::LeftArrow);
    check(Emulate::findKeyCode("F2") == Keys::F2);
    check(Emulate::findKeyCode("Num5") == Keys::Num5);
    check(!Emulate::findKeyCode("Hyper").has_value());
    check(!Emulate::findKeyCode("").has_value());
};

auto tDefaultNamesResolve = test("EmulatorControls/defaultKeyNamesAllResolve") = []
{
    for (auto& binding: Emulate::getDefaultControls().bindings)
    {
        check(binding.button != Button::count);

        for (auto& key: binding.keys)
            check(Emulate::findKeyCode(key).has_value());
    }
};

auto tDefaultKeys = test("EmulatorControls/defaultKeysDriveTheCabinet") = []
{
    auto controls = Controls {};
    auto queue = GameInputQueue {};
    auto time = 1.0;

    check(controls.read(queue.snapshot(time)) == Emulate::Inputs {});

    queue.keyChanged(Keys::Num5, true, time);
    queue.keyChanged(Keys::Space, true, time);
    queue.keyChanged(Keys::LeftArrow, true, time);
    auto inputs = controls.read(queue.snapshot(time));
    check(inputs.isDown(Button::coin1));
    check(inputs.isDown(Button::p1Button1));
    check(inputs.isDown(Button::p1Left));
    check(!inputs.isDown(Button::p1Right));
    check(!inputs.isDown(Button::start1));
};

auto tDefaultPad = test("EmulatorControls/defaultGamepadDrivesTheCabinet") = []
{
    auto controls = Controls {};
    auto queue = GameInputQueue {};
    auto time = 1.0;

    queue.gamepadConnected(0, eacp::Graphics::GamepadFamily::Xbox, 0, time);
    queue.gamepadButtonChanged(0, GamepadButton::Start, true, time);
    queue.gamepadAxisChanged(0, GamepadAxis::LeftY, 1.f);
    queue.gamepadAxisChanged(0, GamepadAxis::LeftX, -0.2f);

    auto inputs = controls.read(queue.snapshot(time));
    check(inputs.isDown(Button::start1));
    check(inputs.isDown(Button::p1Up));
    check(!inputs.isDown(Button::p1Down));
    check(!inputs.isDown(Button::p1Left));
};

auto tRemapped = test("EmulatorControls/storedMappingIsUsed") = []
{
    auto folder = TempFolder {};
    auto store = Emulate::makeSettingsStore(folder.file());
    eacp::Files::writeFile(store.getFile(),
                           R"({"version": 2, "settings": {"controls": {"bindings": [
                               {"button": "p1Button1", "keys": ["X", "Hyper"],
                                "padButtons": ["East"]},
                               {"button": "noSuchButton", "keys": ["Space"]},
                               {"button": "p1Left", "stick": "left"}
                           ]}}})");

    auto settings = load(store);
    check(settings.controls.bindings.size() == 3);

    auto controls = Controls {settings.controls};
    auto queue = GameInputQueue {};
    auto time = 1.0;

    // Space was fire by default; now nothing.
    queue.keyChanged(Keys::Space, true, time);
    check(controls.read(queue.snapshot(time)) == Emulate::Inputs {});

    queue.keyChanged(Keys::X, true, time);
    check(controls.read(queue.snapshot(time)).isDown(Button::p1Button1));
    queue.keyChanged(Keys::X, false, time);

    queue.gamepadConnected(3, eacp::Graphics::GamepadFamily::Generic, 0, time);
    queue.gamepadButtonChanged(3, GamepadButton::East, true, time);
    queue.gamepadAxisChanged(3, GamepadAxis::LeftX, -1.f);
    auto inputs = controls.read(queue.snapshot(time));
    check(inputs.isDown(Button::p1Button1));
    check(inputs.isDown(Button::p1Left));
    check(!inputs.isDown(Button::coin1));
};

auto tDefaultsDistinct = test("EmulatorControls/defaultKeysAreDistinctAndFree") = []
{
    // The app's own keys: open, save and load state, screen look, rewind.
    auto appKeys = eacp::Vector<std::uint16_t> {
        Keys::O, Keys::R, Keys::Delete, Keys::F2, Keys::F5, Keys::F7};
    auto used = eacp::Vector<std::uint16_t> {};

    for (auto& binding: Emulate::getDefaultControls().bindings)
    {
        for (auto& key: binding.keys)
        {
            auto code = *Emulate::findKeyCode(key);
            check(!appKeys.contains(code));
            check(!used.contains(code));
            used.add(code);
        }
    }
};

auto tDefaultFourPlayers = test("EmulatorControls/defaultKeysDriveFourPlayers") = []
{
    auto controls = Controls {};
    auto queue = GameInputQueue {};
    auto time = 1.0;

    queue.keyChanged(Keys::Num6, true, time);
    queue.keyChanged(Keys::W, true, time);
    queue.keyChanged(Keys::E, true, time);
    queue.keyChanged(Keys::Num3, true, time);
    queue.keyChanged(Keys::J, true, time);
    queue.keyChanged(Keys::U, true, time);
    queue.keyChanged(Keys::Num8, true, time);
    queue.keyChanged(Keys::Keypad5, true, time);
    queue.keyChanged(Keys::KeypadDecimal, true, time);
    queue.keyChanged(Keys::X, true, time);

    auto inputs = controls.read(queue.snapshot(time));
    check(inputs.isDown(Button::coin2));
    check(inputs.isDown(Button::p2Up));
    check(inputs.isDown(Button::p2Button2));
    check(inputs.isDown(Button::start3));
    check(inputs.isDown(Button::p3Left));
    check(inputs.isDown(Button::p3Button1));
    check(inputs.isDown(Button::coin4));
    check(inputs.isDown(Button::p4Down));
    check(inputs.isDown(Button::p4Button2));
    check(inputs.isDown(Button::p1Button2));
    check(!inputs.isDown(Button::coin1));
    check(!inputs.isDown(Button::p1Up));
    check(!inputs.isDown(Button::p2Button1));
    check(!inputs.isDown(Button::p4Button1));
};

auto tPadPerPlayer = test("EmulatorControls/eachGamepadDrivesItsOwnPlayer") = []
{
    auto controls = Controls {};
    auto queue = GameInputQueue {};
    auto time = 1.0;

    queue.gamepadConnected(7, eacp::Graphics::GamepadFamily::Xbox, 0, time);
    queue.gamepadConnected(2, eacp::Graphics::GamepadFamily::Xbox, 1, time);
    queue.gamepadConnected(5, eacp::Graphics::GamepadFamily::Xbox, 2, time);
    queue.gamepadButtonChanged(7, GamepadButton::Back, true, time);
    queue.gamepadButtonChanged(2, GamepadButton::East, true, time);
    queue.gamepadAxisChanged(2, GamepadAxis::LeftX, 1.f);
    queue.gamepadButtonChanged(5, GamepadButton::RightShoulder, true, time);

    auto inputs = controls.read(queue.snapshot(time));
    check(inputs.isDown(Button::coin1));
    check(!inputs.isDown(Button::coin2));
    check(inputs.isDown(Button::p2Button2));
    check(inputs.isDown(Button::p2Right));
    check(!inputs.isDown(Button::p1Button2));
    check(!inputs.isDown(Button::p1Right));
    check(inputs.isDown(Button::p3Button6));
    check(!inputs.isDown(Button::p4Button6));
};

// A file as the version 1 app wrote it on quitting, with player 1's fire
// moved to X and East.
constexpr auto version1File = R"({"version": 1, "settings": {"controls": {"bindings": [
    {"button": "coin1", "keys": ["Num5", "C"], "padButtons": ["Back"], "stick": "none"},
    {"button": "start1", "keys": ["Num1", "Return"], "padButtons": ["Start"],
     "stick": "none"},
    {"button": "start2", "keys": ["Num2"], "padButtons": [], "stick": "none"},
    {"button": "p1Up", "keys": ["UpArrow"], "padButtons": ["DpadUp"], "stick": "up"},
    {"button": "p1Down", "keys": ["DownArrow"], "padButtons": ["DpadDown"],
     "stick": "down"},
    {"button": "p1Left", "keys": ["LeftArrow"], "padButtons": ["DpadLeft"],
     "stick": "left"},
    {"button": "p1Right", "keys": ["RightArrow"], "padButtons": ["DpadRight"],
     "stick": "right"},
    {"button": "p1Button1", "keys": ["X"], "padButtons": ["East"], "stick": "none"}
]}, "crt": "arcadeCrt"}})";

auto tVersion1 = test("EmulatorSettings/version1ControlsAreUpgraded") = []
{
    auto folder = TempFolder {};
    auto store = Emulate::makeSettingsStore(folder.file());
    eacp::Files::writeFile(store.getFile(), version1File);

    auto settings = EmulatorSettings {};
    check(store.load(settings) == LoadResult::loaded);
    check(store.getLoadedVersion() == 1);
    check(settings.crt == CrtPreset::arcadeCrt);

    // The file's own bindings come first, as they were, on the first gamepad.
    auto& bindings = settings.controls.bindings;
    check(bindings.size() > 8);
    check(bindings[0].button == Button::coin1);
    check(bindings[0].keys.size() == 2 && bindings[0].keys[1] == "C");
    check(bindings[7].button == Button::p1Button1);
    check(bindings[7].keys.size() == 1 && bindings[7].keys[0] == "X");
    check(bindings[7].padButtons.size() == 1
          && bindings[7].padButtons[0] == GamepadButton::East);

    for (auto i = 0; i < 8; ++i)
        check(bindings[static_cast<std::size_t>(i)].gamepad == 0);

    auto controls = Controls {settings.controls};
    auto queue = GameInputQueue {};
    auto time = 1.0;

    // X stays fire alone: the new default for button 2 does not take it.
    queue.keyChanged(Keys::X, true, time);
    queue.keyChanged(Keys::W, true, time);
    queue.keyChanged(Keys::Num7, true, time);
    queue.gamepadConnected(0, eacp::Graphics::GamepadFamily::Xbox, 0, time);
    queue.gamepadConnected(1, eacp::Graphics::GamepadFamily::Xbox, 1, time);
    queue.gamepadButtonChanged(0, GamepadButton::East, true, time);
    queue.gamepadButtonChanged(1, GamepadButton::South, true, time);

    auto inputs = controls.read(queue.snapshot(time));
    check(inputs.isDown(Button::p1Button1));
    check(!inputs.isDown(Button::p1Button2));
    check(inputs.isDown(Button::p2Up));
    check(inputs.isDown(Button::coin3));
    check(inputs.isDown(Button::p2Button1));

    // Saved again, it is the current version and loads the same.
    check(store.save(settings));
    auto again = EmulatorSettings {};
    check(store.load(again) == LoadResult::loaded);
    check(store.getLoadedVersion() == EmulatorSettings::version);
    check(again.controls.bindings.size() == bindings.size());
    check(again.controls.bindings[7].keys[0] == "X");
};
} // namespace EmulatorSettingsTests
