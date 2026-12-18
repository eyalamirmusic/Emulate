#pragma once

#include <Emulate/CPU/Processor.h>
#include <Emulate/Debug/Disassembler.h>
#include <Emulate/Video/Picture.h>

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>
#include <optional>
#include <string>

namespace Emulate
{
// What the debugger's windows are looking at besides each CPU's program
// counter, so a snapshot of a space too big to copy whole (the 68000's 16 MB)
// copies those parts of it. Sent by the UI thread when it changes.
struct DebugViewedAddresses
{
    // The listing's address when it does not follow the PC: -1 for none.
    int listingCpu = -1;
    std::uint32_t listingAddress = 0;

    // The memory view's rows on screen, with some either side: -1 for none.
    int memorySpace = -1;
    std::uint32_t memoryStart = 0;
    std::uint32_t memoryLength = 0;

    bool operator==(const DebugViewedAddresses&) const = default;
};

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

        // Instructions start on multiples of this (2 on the 68000).
        int instructionAlignment = 1;
    };

    // A run of a space's bytes, from `start`.
    struct Window
    {
        std::uint32_t start = 0;
        eacp::Vector<std::uint8_t> bytes;
    };

    struct Space
    {
        std::string name;
        int addressBits = 16;
        std::uint32_t addressMask = 0xFFFF;

        // A space of up to maxBytes is copied whole, as one window from 0.
        // A bigger one is copied only where it is looked at: around each
        // program counter, the listing's address and the memory view's rows.
        eacp::Vector<Window> windows;

        // The byte at `address`, or nothing when it was not copied.
        std::optional<std::uint8_t> find(std::uint32_t address) const
        {
            address &= addressMask;

            for (auto& window: windows)
            {
                auto size = static_cast<std::uint32_t>(window.bytes.size());

                if (address >= window.start && address - window.start < size)
                    return window.bytes[static_cast<int>(address - window.start)];
            }

            return std::nullopt;
        }

        bool isCopiedWhole() const noexcept
        {
            return windows.size() == 1 && windows[0].start == 0
                   && static_cast<std::uint64_t>(windows[0].bytes.size())
                          == std::uint64_t {addressMask} + 1;
        }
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

    // The largest space copied whole, and the most copied for the memory view.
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
    { return space.find(address).value_or(std::uint8_t {0xFF}); };
}
} // namespace Emulate
