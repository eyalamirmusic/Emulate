#include "DebuggerView.h"

#include "DebugAddresses.h"
#include "DebugBridge.h"

#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <string>

namespace Emulate
{
namespace
{
constexpr int bytesPerRow = 16;
constexpr std::uint32_t memoryPageBytes = DebugSnapshot::maxBytes;

// Rows either side of those on screen that the memory view asks the bridge to
// copy, so scrolling rarely reaches rows not in the snapshot yet.
constexpr int memoryMarginRows = 64;
constexpr float windowAlpha = 0.92f;

// A monospaced font, so hex columns line up. A path that is not there falls
// back to ImGui's built-in font, which is monospaced too.
const char* monospacedFont()
{
#if defined(__APPLE__)
    return "/System/Library/Fonts/Menlo.ttc";
#elif defined(_WIN32)
    return "C:/Windows/Fonts/consola.ttf";
#else
    return "/usr/share/fonts/dejavu-sans-mono-fonts/DejaVuSansMono.ttf";
#endif
}

eacp::Gui::ViewOptions makeOptions()
{
    auto options = eacp::Gui::ViewOptions {};

    // Cleared to nothing, so the picture shows between the windows.
    options.clearColor = eacp::Graphics::Color::transparent();
    options.fontPath = monospacedFont();
    options.fontSize = 14.0f;
    return options;
}

int hexDigits(int bits)
{
    return std::max(1, (bits + 3) / 4);
}

std::string hexText(std::uint32_t value, int digits)
{
    switch (digits)
    {
        case 1:
            return eacp::Strings::format("{:01X}", value);
        case 2:
            return eacp::Strings::format("{:02X}", value);
        case 3:
            return eacp::Strings::format("{:03X}", value);
        case 4:
            return eacp::Strings::format("{:04X}", value);
        default:
            return eacp::Strings::format("{:06X}", value);
    }
}

const char* hexFormat(int digits)
{
    switch (digits)
    {
        case 1:
            return "%01X";
        case 2:
            return "%02X";
        case 4:
            return "%04X";
        case 6:
            return "%06X";
        default:
            return "%08X";
    }
}

// The width a go-to box needs for an address of that many digits.
float addressBoxWidth(int digits)
{
    return 24.0f + 9.0f * static_cast<float>(digits);
}

// A go-to box: shows the current address as its hint, and takes a typed one
// (see DebugAddresses::parse) on Enter. A rejected entry stays to be fixed.
std::optional<std::uint32_t> inputGoto(const char* label,
                                       std::array<char, 16>& text,
                                       std::uint32_t current,
                                       int addressBits)
{
    auto hint = DebugAddresses::format(current, addressBits);
    ImGui::SetNextItemWidth(addressBoxWidth(DebugAddresses::digitsFor(addressBits)));

    if (!ImGui::InputTextWithHint(label,
                                  hint.c_str(),
                                  text.data(),
                                  text.size(),
                                  ImGuiInputTextFlags_EnterReturnsTrue))
        return std::nullopt;

    auto address = DebugAddresses::parse(text.data(), addressBits);

    if (address)
        text[0] = '\0';

    return address;
}

bool inputHex(const char* label, std::uint32_t& value, int digits, float width)
{
    ImGui::SetNextItemWidth(width);
    return ImGui::InputScalar(label,
                              ImGuiDataType_U32,
                              &value,
                              nullptr,
                              nullptr,
                              hexFormat(digits),
                              ImGuiInputTextFlags_CharsHexadecimal
                                  | ImGuiInputTextFlags_EnterReturnsTrue);
}
} // namespace

DebuggerView::DebuggerView()
    : ImGuiView(makeOptions())
{
    setTransparent(true);
    setContinuous(false);
}

void DebuggerView::setShowing(bool shouldShow)
{
    showing = shouldShow;
    setContinuous(showing);

    // One more frame either way: the first windows, or the clear that
    // takes them off.
    repaint();
}

void DebuggerView::connect(DebugBridge& bridgeToUse, const AudioOutput& audioToUse)
{
    bridge = &bridgeToUse;
    audio = &audioToUse;
    snapshot = nullptr;
    selectedCpu = 0;
    selectedSpace = 0;
    hasCursor = false;
    followPc = true;
    memoryPage = 0;
    viewed = {};
}

void DebuggerView::draw()
{
    if (bridge == nullptr || !showing)
        return;

    if (auto* latest = bridge->takeSnapshot())
        snapshot = latest;

    drawCpuWindow();
    drawMemoryWindow();
    drawGraphicsWindow();
    drawAudioWindow();

    bridge->setViewedAddresses(viewed);
}

void DebuggerView::drawCpuWindow()
{
    ImGui::SetNextWindowPos({8.0f, 8.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({380.0f, 600.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(windowAlpha);

    if (!ImGui::Begin("CPU"))
    {
        ImGui::End();
        return;
    }

    if (snapshot == nullptr || snapshot->cpus.empty())
    {
        ImGui::TextDisabled(snapshot == nullptr ? "Waiting for the machine..."
                                                : "This machine has no CPU.");
        ImGui::End();
        return;
    }

    auto& cpus = snapshot->cpus;
    selectedCpu = std::clamp(selectedCpu, 0, cpus.size() - 1);

    if (cpus.size() > 1)
    {
        if (ImGui::BeginCombo("CPU", cpus[selectedCpu].name.c_str()))
        {
            for (auto i = 0; i < cpus.size(); ++i)
                if (ImGui::Selectable(cpus[i].name.c_str(), i == selectedCpu))
                    selectedCpu = i;

            ImGui::EndCombo();
        }
    }

    auto& cpu = cpus[selectedCpu];

    drawControls(cpu);
    drawRegisters(cpu);
    drawDisassembly(cpu);

    ImGui::End();
}

void DebuggerView::drawControls(const DebugSnapshot::Cpu& cpu)
{
    auto status = std::string {"running"};

    if (snapshot->paused)
    {
        status = "paused";

        if (snapshot->stoppedCpu >= 0)
        {
            auto bits = 16;
            auto& cpus = snapshot->cpus;

            if (snapshot->stoppedCpu < cpus.size())
            {
                auto space = cpus[snapshot->stoppedCpu].programSpace;

                if (space >= 0 && space < snapshot->spaces.size())
                    bits = snapshot->spaces[space].addressBits;
            }

            status = "stopped at "
                     + DebugAddresses::format(snapshot->stoppedAddress, bits);
        }
        else if (snapshot->midFrame)
            status = "paused mid-frame";
    }

    ImGui::Text("%s  frame %lld  %s",
                cpu.name.c_str(),
                static_cast<long long>(snapshot->frameNumber),
                status.c_str());

    if (snapshot->paused)
    {
        if (ImGui::Button("Continue"))
            bridge->resume();
    }
    else if (ImGui::Button("Pause"))
    {
        bridge->pause();
    }

    ImGui::SameLine();

    if (ImGui::Button("Step"))
        bridge->step(selectedCpu);

    ImGui::SameLine();
    ImGui::BeginDisabled(!hasCursor);

    if (ImGui::Button("Run to cursor"))
        bridge->runTo(selectedCpu, cursorAddress);

    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(cpu.breakpoints.empty());

    if (ImGui::Button("Clear breakpoints"))
        bridge->clearBreakpoints();

    ImGui::EndDisabled();
}

void DebuggerView::drawRegisters(const DebugSnapshot::Cpu& cpu)
{
    ImGui::SeparatorText("Registers");

    if (cpu.registers.empty())
    {
        ImGui::TextDisabled("none");
        return;
    }

    constexpr auto columns = 3;
    constexpr auto flags = ImGuiTableFlags_SizingFixedFit;

    if (ImGui::BeginTable("registers", columns * 2, flags))
    {
        for (auto i = 0; i < cpu.registers.size(); ++i)
        {
            auto& reg = cpu.registers[i];
            auto digits = hexDigits(reg.bits);

            ImGui::TableNextColumn();
            ImGui::TextUnformatted(reg.name.data(), reg.name.data() + reg.name.size());
            ImGui::TableNextColumn();

            // Editable only while paused, so the value typed over is the one
            // the machine holds.
            if (snapshot->paused)
            {
                auto value = reg.value;
                ImGui::PushID(i);

                if (inputHex("##value", value, digits, 12.0f + 9.0f * digits))
                    bridge->setRegister(selectedCpu, i, value);

                ImGui::PopID();
            }
            else
            {
                auto text = hexText(reg.value, digits);
                ImGui::TextUnformatted(text.c_str());
            }
        }

        ImGui::EndTable();
    }

    if (!cpu.flags.empty())
        ImGui::Text("Flags  %s", cpu.flags.c_str());
}

void DebuggerView::drawDisassembly(const DebugSnapshot::Cpu& cpu)
{
    ImGui::SeparatorText("Disassembly");
    viewed.listingCpu = -1;

    if (cpu.disassembler == nullptr || cpu.programSpace < 0
        || cpu.programSpace >= snapshot->spaces.size())
    {
        ImGui::TextDisabled("no disassembler");
        return;
    }

    auto& space = snapshot->spaces[cpu.programSpace];
    auto mask = space.addressMask;
    auto bits = space.addressBits;
    auto peek = peekInto(space);

    ImGui::Checkbox("Follow PC", &followPc);
    ImGui::SameLine();

    auto current = followPc ? cpu.pc : listingAddress;

    if (auto address = inputGoto("Go to", listingGotoText, current, bits))
    {
        followPc = false;
        listingAddress = *address & mask;
    }

    if (followPc)
        listingAddress = cpu.pc;
    else
    {
        viewed.listingCpu = selectedCpu;
        viewed.listingAddress = listingAddress;
    }

    ImGui::TextDisabled("click the gutter for a breakpoint, a line for the cursor");

    if (!ImGui::BeginChild("listing", {0.0f, 0.0f}, ImGuiChildFlags_Borders))
    {
        ImGui::EndChild();
        return;
    }

    auto at = DebugAddresses::findListingStart(
        cpu.disassembler, peek, listingAddress, mask, cpu.instructionAlignment);
    auto lineHeight = ImGui::GetTextLineHeight();
    auto* drawList = ImGui::GetWindowDrawList();

    for (auto line = 0; line < DebugAddresses::listingLines; ++line)
    {
        auto instruction = cpu.disassembler(peek, at);
        auto hasBreakpoint = cpu.breakpoints.contains(at);
        auto isPc = at == cpu.pc;

        ImGui::PushID(static_cast<int>(at));

        if (ImGui::InvisibleButton("gutter", {lineHeight, lineHeight}))
            bridge->toggleBreakpoint(selectedCpu, at);

        auto min = ImGui::GetItemRectMin();
        auto max = ImGui::GetItemRectMax();
        auto centre = ImVec2 {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};

        if (hasBreakpoint)
            drawList->AddCircleFilled(centre, lineHeight * 0.35f, IM_COL32(230, 50, 50, 255));
        else if (ImGui::IsItemHovered())
            drawList->AddCircle(centre, lineHeight * 0.35f, IM_COL32(230, 50, 50, 160));

        ImGui::SameLine();

        auto bytes = std::string {};

        for (auto i = 0; i < instruction.length && i < Instruction::maxLength; ++i)
            bytes += eacp::Strings::format("{:02X} ", instruction.bytes[static_cast<std::size_t>(i)]);

        auto text = eacp::Strings::format("{}{}  {:<15}{}",
                                          isPc ? "> " : "  ",
                                          DebugAddresses::format(at, bits),
                                          bytes,
                                          instruction.text);

        if (isPc)
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 220, 90, 255));

        if (ImGui::Selectable(text.c_str(), hasCursor && cursorAddress == at))
        {
            cursorAddress = at;
            hasCursor = true;
        }

        if (isPc)
            ImGui::PopStyleColor();

        ImGui::PopID();

        at = (at + static_cast<std::uint32_t>(std::max(instruction.length, 1))) & mask;
    }

    ImGui::EndChild();
}

void DebuggerView::drawMemoryWindow()
{
    auto display = ImGui::GetIO().DisplaySize;

    ImGui::SetNextWindowPos({std::max(8.0f, display.x - 560.0f), 8.0f},
                            ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({552.0f, 340.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(windowAlpha);

    if (!ImGui::Begin("Memory"))
    {
        ImGui::End();
        return;
    }

    if (snapshot == nullptr || snapshot->spaces.empty())
    {
        ImGui::TextDisabled("no address spaces");
        ImGui::End();
        return;
    }

    auto& spaces = snapshot->spaces;
    selectedSpace = std::clamp(selectedSpace, 0, spaces.size() - 1);

    ImGui::SetNextItemWidth(120.0f);

    if (ImGui::BeginCombo("Space", spaces[selectedSpace].name.c_str()))
    {
        for (auto i = 0; i < spaces.size(); ++i)
            if (ImGui::Selectable(
                    eacp::Strings::format("{}##{}", spaces[i].name, i).c_str(), i == selectedSpace))
                selectedSpace = i;

        ImGui::EndCombo();
    }

    auto& space = spaces[selectedSpace];
    auto mask = space.addressMask;
    auto bits = space.addressBits;
    auto digits = DebugAddresses::digitsFor(bits);
    auto spaceBytes = std::uint64_t {mask} + 1;

    memoryPage &= mask & ~(memoryPageBytes - 1);

    ImGui::SameLine();

    if (auto address = inputGoto("Go to##memory", memoryGotoText, gotoAddress, bits))
    {
        gotoAddress = *address & mask;
        memoryPage = gotoAddress & ~(memoryPageBytes - 1);
        scrollToGoto = true;
    }

    // A space bigger than a page shows one page at a time.
    if (spaceBytes > memoryPageBytes)
    {
        auto lastPage = static_cast<std::uint32_t>(spaceBytes - memoryPageBytes);

        ImGui::BeginDisabled(memoryPage == 0);

        if (ImGui::ArrowButton("previous page", ImGuiDir_Left))
            memoryPage -= memoryPageBytes;

        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(memoryPage == lastPage);

        if (ImGui::ArrowButton("next page", ImGuiDir_Right))
            memoryPage += memoryPageBytes;

        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Text("page %s-%s",
                    DebugAddresses::format(memoryPage, bits).c_str(),
                    DebugAddresses::format(memoryPage + memoryPageBytes - 1, bits).c_str());
    }

    // The byte editor: writes go through poke(), which changes RAM and
    // leaves ROM and I/O alone.
    inputHex("Address", editAddress, digits, addressBoxWidth(digits));
    ImGui::SameLine();
    inputHex("Value", editValue, 2, 40.0f);
    ImGui::SameLine();

    if (ImGui::Button("Write"))
        bridge->poke(selectedSpace, editAddress & mask, static_cast<std::uint8_t>(editValue));

    if (!ImGui::BeginChild("hex", {0.0f, 0.0f}, ImGuiChildFlags_Borders))
    {
        ImGui::EndChild();
        ImGui::End();
        return;
    }

    auto pageBytes = std::min<std::uint64_t>(spaceBytes - memoryPage, memoryPageBytes);
    auto rows = static_cast<int>((pageBytes + bytesPerRow - 1) / bytesPerRow);
    auto lineHeight = ImGui::GetTextLineHeightWithSpacing();

    if (scrollToGoto)
    {
        auto row = (gotoAddress - memoryPage) / bytesPerRow;
        ImGui::SetScrollY(static_cast<float>(row) * lineHeight);
        scrollToGoto = false;
    }

    auto charWidth = ImGui::CalcTextSize("0").x;
    auto clipper = ImGuiListClipper {};
    auto firstShown = rows;
    auto lastShown = 0;
    clipper.Begin(rows, lineHeight);

    while (clipper.Step())
    {
        firstShown = std::min(firstShown, clipper.DisplayStart);
        lastShown = std::max(lastShown, clipper.DisplayEnd);

        for (auto row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
        {
            auto base = memoryPage + static_cast<std::uint32_t>(row * bytesPerRow);
            auto ascii = std::string {};

            ImGui::Text("%s:", DebugAddresses::format(base, bits).c_str());

            for (auto column = 0; column < bytesPerRow; ++column)
            {
                auto offset = static_cast<std::uint64_t>(row * bytesPerRow + column);

                if (offset >= pageBytes)
                    break;

                auto address = memoryPage + static_cast<std::uint32_t>(offset);
                auto byte = space.find(address);

                ImGui::SameLine(0.0f, column == 8 ? charWidth * 1.5f : charWidth * 0.5f);

                // Not in the snapshot yet: just scrolled to, copied next.
                if (!byte)
                {
                    ascii += ' ';
                    ImGui::TextDisabled("--");
                    continue;
                }

                auto value = *byte;
                ascii += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : '.';

                auto label = eacp::Strings::format("{:02X}##{}", value, address);
                auto isEdited = address == editAddress;

                if (ImGui::Selectable(label.c_str(),
                                      isEdited,
                                      ImGuiSelectableFlags_None,
                                      {charWidth * 2.0f, 0.0f}))
                {
                    editAddress = address;
                    editValue = value;
                }
            }

            ImGui::SameLine(0.0f, charWidth * 2.0f);
            ImGui::TextUnformatted(ascii.c_str());
        }
    }

    firstShown = std::max(0, firstShown - memoryMarginRows);
    lastShown = std::min(rows, lastShown + memoryMarginRows);

    viewed.memorySpace = selectedSpace;
    viewed.memoryStart = memoryPage + static_cast<std::uint32_t>(firstShown * bytesPerRow);
    viewed.memoryLength =
        static_cast<std::uint32_t>(std::max(0, lastShown - firstShown) * bytesPerRow);

    ImGui::EndChild();
    ImGui::End();
}

void DebuggerView::drawImage(const DebugSnapshot::Image& image,
                             ImageTexture& slot,
                             int scale)
{
    auto& picture = image.picture;
    auto width = picture.getWidth();
    auto height = picture.getHeight();

    if (width <= 0 || height <= 0)
        return;

    auto hash = picture.hash();
    auto scaledWidth = width * scale;
    auto scaledHeight = height * scale;

    // Draw time, before the pass opens: the one point a texture may be made
    // or uploaded.
    if (!slot.texture || slot.hash != hash || slot.width != scaledWidth
        || slot.height != scaledHeight)
    {
        slot.pixels.resize(scaledWidth * scaledHeight * Picture::bytesPerPixel, 0);
        auto source = picture.getPixels();

        for (auto y = 0; y < scaledHeight; ++y)
            for (auto x = 0; x < scaledWidth; ++x)
            {
                auto from = ((y / scale) * width + x / scale) * Picture::bytesPerPixel;
                auto to = (y * scaledWidth + x) * Picture::bytesPerPixel;

                for (auto channel = 0; channel < Picture::bytesPerPixel; ++channel)
                    slot.pixels[to + channel] = source[from + channel];
            }

        if (!slot.texture || slot.width != scaledWidth || slot.height != scaledHeight)
        {
            auto descriptor = eacp::GPU::TextureDescriptor {};
            descriptor.width = scaledWidth;
            descriptor.height = scaledHeight;
            descriptor.format = eacp::GPU::TextureFormat::RGBA8Unorm;
            slot.texture.emplace(eacp::GPU::Device::shared().makeTexture(
                descriptor, slot.pixels.data()));
        }
        else
        {
            slot.texture->update(slot.pixels.data());
        }

        slot.hash = hash;
        slot.width = scaledWidth;
        slot.height = scaledHeight;
    }

    ImGui::Image(eacp::Gui::DrawRenderer::toTextureID(*slot.texture),
                 {static_cast<float>(scaledWidth), static_cast<float>(scaledHeight)});
}

void DebuggerView::drawGraphicsWindow()
{
    auto display = ImGui::GetIO().DisplaySize;

    ImGui::SetNextWindowPos({std::max(8.0f, display.x - 560.0f), 356.0f},
                            ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({552.0f, 420.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(windowAlpha);

    if (!ImGui::Begin("Graphics"))
    {
        ImGui::End();
        return;
    }

    if (snapshot == nullptr
        || (snapshot->palettes.empty() && snapshot->gfxSets.empty()
            && snapshot->tilemaps.empty()))
    {
        ImGui::TextDisabled("This machine shows no video hardware to the debugger.");
        ImGui::End();
        return;
    }

    while (gfxTextures.size() < snapshot->gfxSets.size())
        gfxTextures.create();

    while (tilemapTextures.size() < snapshot->tilemaps.size())
        tilemapTextures.create();

    if (ImGui::BeginTabBar("video"))
    {
        if (!snapshot->palettes.empty() && ImGui::BeginTabItem("Palettes"))
        {
            for (auto& palette: snapshot->palettes)
            {
                ImGui::SeparatorText(palette.name.c_str());

                for (auto i = 0; i < palette.colours.size(); ++i)
                {
                    auto colour = palette.colours[i];
                    auto value = ImVec4 {colour.r / 255.0f,
                                         colour.g / 255.0f,
                                         colour.b / 255.0f,
                                         1.0f};

                    if (i % 16 != 0)
                        ImGui::SameLine(0.0f, 2.0f);

                    ImGui::ColorButton(eacp::Strings::format("{:02X}##{}", i, palette.name).c_str(),
                                       value,
                                       ImGuiColorEditFlags_NoAlpha,
                                       {22.0f, 22.0f});
                }
            }

            ImGui::EndTabItem();
        }

        if (!snapshot->gfxSets.empty() && ImGui::BeginTabItem("Gfx sets"))
        {
            for (auto i = 0; i < snapshot->gfxSets.size(); ++i)
            {
                auto& image = snapshot->gfxSets[i];
                ImGui::SeparatorText(image.name.c_str());

                auto colour = image.colour;
                ImGui::PushID(i);
                ImGui::SetNextItemWidth(200.0f);

                if (ImGui::SliderInt("colour", &colour, 0, image.numColours - 1))
                    bridge->setGfxColour(i, colour);

                ImGui::PopID();
                drawImage(image, gfxTextures[i], 2);
            }

            ImGui::EndTabItem();
        }

        if (!snapshot->tilemaps.empty() && ImGui::BeginTabItem("Tilemaps"))
        {
            for (auto i = 0; i < snapshot->tilemaps.size(); ++i)
            {
                ImGui::SeparatorText(snapshot->tilemaps[i].name.c_str());
                drawImage(snapshot->tilemaps[i], tilemapTextures[i], 1);
            }

            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();
}

void DebuggerView::drawAudioWindow()
{
    auto display = ImGui::GetIO().DisplaySize;

    ImGui::SetNextWindowPos({8.0f, std::max(8.0f, display.y - 196.0f)},
                            ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({380.0f, 188.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(windowAlpha);

    if (!ImGui::Begin("Audio sync"))
    {
        ImGui::End();
        return;
    }

    auto status = audio != nullptr ? audio->getStatus() : AudioOutput::Status {};

    fillHistory[static_cast<std::size_t>(historyIndex)] =
        static_cast<float>(status.fillLevel);
    historyIndex = (historyIndex + 1) % historySize;

    if (!status.isRunning)
        ImGui::TextDisabled("no audio device");

    ImGui::Text("Fill");
    ImGui::SameLine();
    ImGui::ProgressBar(static_cast<float>(status.fillLevel),
                       {-1.0f, 0.0f},
                       eacp::Strings::format("{:.2f}", status.fillLevel).c_str());

    ImGui::PlotLines("##fill",
                     fillHistory.data(),
                     historySize,
                     historyIndex,
                     nullptr,
                     0.0f,
                     1.0f,
                     {-1.0f, 40.0f});

    ImGui::Text("Ratio  %.5f%s",
                status.ratioAdjust,
                status.isAtRateLimit ? "  (at its limit)" : "");
    ImGui::Text("Underruns  %lld   Dropped frames  %lld",
                static_cast<long long>(status.underruns),
                static_cast<long long>(status.droppedFrames));

    ImGui::End();
}
} // namespace Emulate
