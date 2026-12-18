#pragma once

#include <Drivers/Drivers.h>

#include <string>
#include <string_view>

namespace Emulate
{
// Where a machine's ROMs come from, for the drivers that need them.
struct MachineSettings
{
    // A folder, a zip, or a single ROM image file.
    std::string roms;

    // The ROM file names inside the folder or zip, overriding the driver's
    // own layout (Midway 8080 drivers): one 8K image, or four 2K chips in
    // socket order H, G, F, E.
    eacp::Vector<std::string> romFiles;
};

// The apps' one driver registry: the test-pattern machine first (the default,
// needing no ROMs), then every built-in board's drivers. Made on first use,
// on the main thread.
DriverRegistry& getDriverRegistry();

std::string_view getDefaultMachineName();

// Adds the games of a JSON game list file, read by its board's parser (see
// GameLists.h and getBuiltInGameListFormats). Returns why it failed, or empty.
std::string addGameList(const std::string& path);

// The driver to run: the named one; with no name but ROMs, the registry's best
// complete match for them, else the generic board when at least one of the
// files it would take is there; with neither, the default. Null, with `error`
// set, when there is none: the ROMs can't be opened, or no supported driver
// recognises them.
const DriverInfo* resolveDriver(std::string_view name,
                                const MachineSettings& settings,
                                std::string& error);

// The driver's machine, with its ROMs and samples read from the settings'
// source when it needs them.
LoadedMachine loadDriver(const DriverInfo& driver, const MachineSettings& settings);

// resolveDriver, then loadDriver.
LoadedMachine createMachine(std::string_view name,
                            const MachineSettings& settings = {});
} // namespace Emulate
