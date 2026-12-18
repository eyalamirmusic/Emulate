#pragma once

#include "../Common/RomLoader.h"
#include "../Common/RomSource.h"
#include "../Common/Samples.h"

#include <Emulate/Machine/Machine.h>

#include <eacp/Core/Utils/Containers.h>

#include <functional>
#include <string>
#include <string_view>

namespace Emulate
{
// Builds a driver's machine from its assembled ROM region and its samples (in
// the driver's sampleNames order; missing ones are empty).
using MachineFactory =
    std::function<eacp::OwningPointer<Machine>(const RomImage&, const SampleSet&)>;

// One runnable game or board: what a frontend lists and how to build it.
struct DriverInfo
{
    bool needsRoms() const noexcept { return !roms.files.empty(); }

    // The short name a user types (`--machine <name>`), unique in a registry.
    std::string name;
    std::string description;

    // The board family it runs on, e.g. "midway8080bw".
    std::string board;

    // Optional catalogue data; empty when not known.
    std::string year;
    std::string manufacturer;

    // The machine's display data (size, rotation, rates). machine.name is the
    // board's, which save states are checked against.
    MachineInfo machine;

    // The ROM files the driver expects; empty for a machine that needs none.
    RomLayout roms;

    // The sample files it looks for, one per sound slot.
    eacp::Vector<std::string> sampleNames;

    MachineFactory create;
};

// A machine built from a driver, or why it could not be (a missing or wrong
// ROM file).
struct LoadedMachine
{
    bool isValid() const noexcept { return machine.get() != nullptr; }

    eacp::OwningPointer<Machine> machine;
    std::string error;
};

// The ROMs (from `layout`, the driver's own unless given) and samples read
// from the source, then the driver's factory.
LoadedMachine loadMachine(const DriverInfo& driver, const RomSource& source);
LoadedMachine loadMachine(const DriverInfo& driver,
                          const RomSource& source,
                          const RomLayout& layout);

// How well a source holds a driver's ROMs. A file counts as found when one by
// its name (ignoring case and folders) has its size, and, when the layout
// gives hashes, its CRC32 and SHA-256.
struct RomMatch
{
    bool isComplete() const noexcept { return missing.empty(); }

    const DriverInfo* driver = nullptr;
    int filesFound = 0;

    // The found files whose hashes were checked too.
    int filesVerified = 0;

    // The files not found, or found wrong, with why.
    eacp::Vector<std::string> missing;
};

// The drivers a frontend can run, in the order added. Filled explicitly, by
// calling registrar functions (see BuiltInDrivers.h), never by static
// initialisation. Pointers it hands out stay valid until the next add().
class DriverRegistry
{
public:
    using Registrar = void (*)(DriverRegistry&);

    DriverRegistry() = default;

    // A registry filled by each registrar in turn.
    explicit DriverRegistry(eacp::Span<const Registrar> registrars);

    // False, adding nothing, when the name is empty or taken, or there is no
    // factory.
    bool add(DriverInfo driver);

    const eacp::Vector<DriverInfo>& getDrivers() const noexcept { return drivers; }
    int size() const noexcept { return drivers.size(); }

    const DriverInfo* find(std::string_view name) const;

    // Every driver needing ROMs with at least one file found in the source,
    // best first: by fewest files missing (complete matches first), then most
    // verified by hash, then most found, then in registry order.
    eacp::Vector<RomMatch> identify(const RomSource& source) const;

    // The best complete match, or null when no driver's files are all there.
    const DriverInfo* identifyBest(const RomSource& source) const;

private:
    eacp::Vector<DriverInfo> drivers;
};

} // namespace Emulate
