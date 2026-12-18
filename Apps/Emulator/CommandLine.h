#pragma once

#include "CrtPresets.h"

#include <MachineList.h>

#include <optional>
#include <string>

namespace Emulate
{
// What the Emulator starts with: `Emulator [--machine <name>] [--roms <folder,
// zip or image>] [--rom-file <name>]... [--games <list.json>] [--crt <look>]`.
// ROMs without a machine are identified.
struct CommandLine
{
    std::string machine;
    MachineSettings settings;
    std::optional<std::string> games;
    CrtPreset crt = CrtPreset::off;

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
