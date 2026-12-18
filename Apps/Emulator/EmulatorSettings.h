#pragma once

#include "CommandLine.h"
#include "Controls.h"
#include "CrtPresets.h"
#include "Pacing.h"

#include <SettingsStore/Store.h>

#include <Miro/Reflect.h>

#include <optional>
#include <string>

namespace Emulate
{
// Where the window was when the app last closed: its top-left in screen
// points, and its content size, which is kept only for the machine it was
// sized for (another machine's screen has another shape).
struct WindowPlacement
{
    bool isSaved = false;
    float x = 0.f;
    float y = 0.f;
    int width = 0;
    int height = 0;
    std::string machine;

    MIRO_REFLECT(isSaved, x, y, width, height, machine)
};

// What the Emulator keeps between runs, in Settings.json in its per-user
// folder (eacp::Settings::Store::getDefaultFile). Changes made in the app are
// saved: F2's screen look, the folder a ROM set was last opened from, and the
// window's placement on quitting, and the --games list. Options on the command
// line (--crt, --pacing) apply to that run only and are not saved. The pacing and the
// controls have no screen of their own yet: they are changed by editing the
// file, which is written with every field the first time the app quits.
struct EmulatorSettings
{
    // The settings file's format; see eacp::Settings::Store. 2 added players 3
    // and 4 and a gamepad per player (upgradeControlsFromVersion1).
    static constexpr int version = 2;

    CrtPreset crt = CrtPreset::off;
    PacingMode pacing = PacingMode::automatic;
    ControlMap controls = getDefaultControls();
    WindowPlacement window;

    // Where the ROM picker (O) opens.
    std::string romFolder;

    // The JSON game lists added at every start, so O identifies their sets
    // without --games. A list given with --games is kept here (see
    // rememberGameList); one is forgotten by editing the file.
    eacp::Vector<std::string> gameLists;

    MIRO_REFLECT(crt, pacing, controls, window, romFolder, gameLists)
};

// A store for EmulatorSettings: at `file` (the --settings option, or a
// test's), else at the default file.
eacp::Settings::Store
    makeSettingsStore(const std::optional<std::string>& file = std::nullopt);

// The settings this run uses: the stored ones, with anything the command line
// set (--crt, --pacing) in their place.
EmulatorSettings applyCommandLine(EmulatorSettings settings,
                                  const CommandLine& commandLine);

// The settings with --games, as a full path, added to the stored game lists
// when it is not one of them already.
EmulatorSettings rememberGameList(EmulatorSettings settings,
                                  const CommandLine& commandLine);

// Adds the stored game lists, but not --games, which parseCommandLine added
// already. Returns why each list that could not be added failed; the others
// stay added.
eacp::Vector<std::string> addStoredGameLists(const EmulatorSettings& settings,
                                             const CommandLine& commandLine);
} // namespace Emulate
