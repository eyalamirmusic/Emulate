#pragma once

#include "CrtPresets.h"
#include "Pacing.h"

#include <MachineList.h>

#include <optional>
#include <string>

namespace Emulate
{
// What the Emulator starts with: `Emulator [--machine <name>] [--roms <folder,
// zip or image>] [--rom-file <name>]... [--games <list.json>] [--crt <look>]
// [--pacing auto|display|audio] [--settings <file>]`. ROMs without a machine
// are identified. --crt and --pacing are set only when given: they then
// override the stored settings for this run (see EmulatorSettings.h).
struct CommandLine
{
    std::string machine;
    MachineSettings settings;
    std::optional<std::string> games;
    std::optional<CrtPreset> crt;
    std::optional<PacingMode> pacing;

    // The settings file to use instead of the one in the per-user folder.
    std::optional<std::string> settingsFile;

    // What the machine and ROMs resolved to, set once parsing succeeded.
    const DriverInfo* driver = nullptr;
};

// Reads main()'s argc/argv into `commandLine`, adds the --games list and
// resolves the driver. nullopt when the Emulator should go on and open its
// window. Otherwise the exit code, before any window opens: 0 after printing
// the help for --help, or Args::badArguments after printing what was wrong to
// stderr (followed by the help for an option it could not read).
std::optional<int>
    parseCommandLine(int argc, const char* const* argv, CommandLine& commandLine);
} // namespace Emulate
