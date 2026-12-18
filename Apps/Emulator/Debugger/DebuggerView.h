#pragma once

#include "DebugSnapshot.h"
#include "../AudioOutput.h"

#include <imgui-eacp/ImGuiEacp.h>

#include <eacp/Core/Utils/Containers.h>

#include <array>
#include <cstdint>
#include <optional>

namespace Emulate
{
class DebugBridge;

// The debugger's windows, drawn with Dear ImGui over the machine's picture:
//
//   CPU       registers (editable while paused), flags, and the disassembly
//             around the program counter with a breakpoint gutter; pause,
//             continue, step and run to the selected line
//   Memory    a hex view of each address space, from peek, with a byte
//             editor (RAM only: ROM and I/O are left alone)
//   Graphics  the driver's palettes, decoded graphics ROMs (in any of their
//             colours) and tilemaps, where it offers them (DebugViews)
//   Audio     AudioSync's fill level, ratio, underruns and dropped frames
//
// Everything it shows comes from the newest DebugSnapshot; everything it
// changes goes to the emulation thread as a DebugBridge command.
class DebuggerView final : public eacp::Gui::ImGuiView
{
public:
    DebuggerView();

    // Main thread. The running machine's bridge and audio output; called
    // again whenever the machine is replaced, which forgets the old snapshot.
    void connect(DebugBridge& bridgeToUse, const AudioOutput& audioToUse);

    // Main thread. Hidden, the view stays in place but draws nothing and
    // stops redrawing every refresh, so it costs one clear when hidden.
    void setShowing(bool shouldShow);
    bool isShowing() const noexcept { return showing; }

protected:
    void draw() override;

private:
    // A snapshot picture as a GPU texture, scaled up by a whole factor on
    // the CPU so ImGui's linear sampling keeps the pixels square.
    struct ImageTexture
    {
        std::optional<eacp::GPU::Texture> texture;
        eacp::Vector<std::uint8_t> pixels;
        std::uint64_t hash = 0;
        int width = 0;
        int height = 0;
    };

    void drawCpuWindow();
    void drawControls(const DebugSnapshot::Cpu& cpu);
    void drawRegisters(const DebugSnapshot::Cpu& cpu);
    void drawDisassembly(const DebugSnapshot::Cpu& cpu);
    void drawMemoryWindow();
    void drawGraphicsWindow();
    void drawImage(const DebugSnapshot::Image& image, ImageTexture& slot, int scale);
    void drawAudioWindow();

    DebugBridge* bridge = nullptr;
    const AudioOutput* audio = nullptr;
    const DebugSnapshot* snapshot = nullptr;
    bool showing = false;

    int selectedCpu = 0;
    bool followPc = true;
    std::uint32_t listingAddress = 0;
    std::uint32_t cursorAddress = 0;
    bool hasCursor = false;
    std::array<char, 16> listingGotoText {};

    int selectedSpace = 0;
    std::uint32_t editAddress = 0;
    std::uint32_t editValue = 0;
    std::uint32_t gotoAddress = 0;
    bool scrollToGoto = false;
    std::array<char, 16> memoryGotoText {};

    // The memory view shows a space a page at a time, so a 16 MB space does
    // not make a million rows; a 64 KB one is one page, from 0.
    std::uint32_t memoryPage = 0;

    // Sent to the bridge after each draw.
    DebugViewedAddresses viewed;

    eacp::Vector<ImageTexture> gfxTextures;
    eacp::Vector<ImageTexture> tilemapTextures;

    static constexpr int historySize = 180;
    std::array<float, historySize> fillHistory {};
    int historyIndex = 0;
};
} // namespace Emulate
