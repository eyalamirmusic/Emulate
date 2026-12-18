#pragma once

#include <Emulate/CPU/Processor.h>
#include <Emulate/Debug/Disassembler.h>
#include <Emulate/Video/Picture.h>

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>
#include <string>

namespace Emulate
{
// A copy of what the debugger's windows show, taken on the emulation thread
// between frames (or while paused) and handed to the UI thread whole, so the
// windows never touch the running machine. Memory is copied through peek(), so
// taking it runs no handler.
struct DebugSnapshot
{
    struct Cpu
    {
        std::string name;

        // The names point into each adapter's static register table.
        eacp::Vector<RegisterValue> registers;
        std::uint32_t pc = 0;
        std::string flags;
        Disassembler disassembler = nullptr;
        eacp::Vector<std::uint32_t> breakpoints;

        // Into spaces: the bus the program counter addresses.
        int programSpace = -1;
    };

    struct Space
    {
        std::string name;
        int addressBits = 16;

        // From address 0, at most maxBytes of them.
        eacp::Vector<std::uint8_t> bytes;
    };

    struct Image
    {
        std::string name;
        Picture picture;

        // For a gfx set: how many colour codes there are, and which one it
        // was drawn with.
        int numColours = 0;
        int colour = 0;
    };

    struct Colours
    {
        std::string name;
        eacp::Vector<Rgba> colours;
    };

    static constexpr int maxBytes = 0x10000;

    std::int64_t frameNumber = 0;
    bool paused = false;
    bool midFrame = false;

    // Which CPU stopped, and where: -1 when the machine is not stopped at a
    // breakpoint, step or run-to.
    int stoppedCpu = -1;
    std::uint32_t stoppedAddress = 0;

    eacp::Vector<Cpu> cpus;
    eacp::Vector<Space> spaces;
    eacp::Vector<Colours> palettes;
    eacp::Vector<Image> gfxSets;
    eacp::Vector<Image> tilemaps;
};

// Decodes from a snapshot's copy of a space.
inline PeekFunction peekInto(const DebugSnapshot::Space& space)
{
    return [&space](std::uint32_t address) -> std::uint8_t
    {
        auto index = static_cast<int>(address);
        return index < space.bytes.size() ? space.bytes[index] : 0xFF;
    };
}
} // namespace Emulate
