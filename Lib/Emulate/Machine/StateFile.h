#pragma once

#include <eacp/Core/Utils/Containers.h>
#include <eacp/Core/Utils/FilePath.h>

#include <Miro/Reflect.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Emulate
{
class Machine;

using StateBytes = eacp::Vector<std::uint8_t>;

// A save state (Machine::saveState()'s JSON) deflated with eacp's zlib, and
// back. The JSON carries RAM as base64, which deflate shrinks well, since RAM
// is mostly runs and repeats. Nullopt when the bytes are not a zlib stream.
StateBytes compressState(std::string_view state);
std::optional<std::string> decompressState(eacp::Span<const std::uint8_t> bytes);

// Who a state file belongs to. driver is the registry's name for the game or
// board; machine is MachineInfo::name, which Machine::loadState() checks
// again.
struct StateFileHeader
{
    MIRO_REFLECT(driver, machine, stateVersion)

    std::string driver;
    std::string machine;
    int stateVersion = 0;
};

// A save state on disk:
//   8 bytes   "EMUSTATE"
//   4 bytes   format version, little-endian
//   4 bytes   header length n, little-endian
//   n bytes   StateFileHeader as JSON
//   the rest  the state, compressState()d
// The header is readable without inflating the state, so a frontend can list
// or reject files cheaply.
namespace StateFile
{
constexpr std::string_view magic = "EMUSTATE";
constexpr std::uint32_t formatVersion = 1;

StateBytes encode(const StateFileHeader& header, std::string_view state);

// A decoded file: the header and the state's JSON, or why not (a bad magic,
// another format version, a damaged header or state).
struct Contents
{
    bool isValid() const noexcept { return error.empty(); }

    StateFileHeader header;
    std::string state;
    std::string error;
};

Contents decode(eacp::Span<const std::uint8_t> bytes);
} // namespace StateFile

// The machine's state written to `path` as a state file for `driverName`.
// Returns why it failed, or empty.
std::string saveStateFile(Machine& machine,
                          std::string_view driverName,
                          const eacp::FilePath& path);

// Loads a state file into the machine, refusing (and leaving the machine as it
// was) a file of another format, driver, machine or state version. Returns
// why it failed, or empty.
std::string loadStateFile(Machine& machine,
                          std::string_view driverName,
                          const eacp::FilePath& path);

} // namespace Emulate
