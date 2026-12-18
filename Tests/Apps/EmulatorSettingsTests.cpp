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
                           R"({"version": 1, "settings": {"controls": {"bindings": [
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
} // namespace EmulatorSettingsTests
