#include "DebuggerView.h"

#include "DebugBridge.h"

#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <string>

namespace Emulate
{
namespace
{
constexpr int listingLines = 40;
constexpr int linesBeforePc = 6;
constexpr int bytesPerRow = 16;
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
        default:
            return "%06X";
    }
}

std::uint32_t addressMaskOf(const DebugSnapshot::Space& space)
{
    return space.bytes.empty() ? 0 : static_cast<std::uint32_t>(space.bytes.size() - 1);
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
            status = eacp::Strings::format("stopped at {:04X}", snapshot->stoppedAddress);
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

// Decoding can only run forwards, so lines before the PC come from trying
// start points before it, furthest first, until one lands on it exactly.
std::uint32_t DebuggerView::findListingStart(const DebugSnapshot::Cpu& cpu,
                                             std::uint32_t address) const
{
    auto& space = snapshot->spaces[cpu.programSpace];
    auto peek = peekInto(space);
    auto mask = addressMaskOf(space);

    for (auto back = linesBeforePc * 4; back > 0; --back)
    {
        if (static_cast<std::uint32_t>(back) > address)
            continue;

        auto start = address - static_cast<std::uint32_t>(back);
        auto at = start;
        auto lines = 0;

        while (at < address && lines <= linesBeforePc)
        {
            at = (at + static_cast<std::uint32_t>(cpu.disassembler(peek, at).length))
                 & mask;
            ++lines;
        }

        if (at == address && lines <= linesBeforePc)
            return start;
    }

    return address;
}

void DebuggerView::drawDisassembly(const DebugSnapshot::Cpu& cpu)
{
    ImGui::SeparatorText("Disassembly");

    if (cpu.disassembler == nullptr || cpu.programSpace < 0
        || cpu.programSpace >= snapshot->spaces.size())
    {
        ImGui::TextDisabled("no disassembler");
        return;
    }

    auto& space = snapshot->spaces[cpu.programSpace];
    auto mask = addressMaskOf(space);
    auto peek = peekInto(space);

    ImGui::Checkbox("Follow PC", &followPc);
    ImGui::SameLine();

    auto address = followPc ? cpu.pc : listingAddress;

    if (inputHex("Go to", address, 4, 60.0f))
    {
        followPc = false;
        listingAddress = address & mask;
    }

    if (followPc)
        listingAddress = cpu.pc;

    ImGui::TextDisabled("click the gutter for a breakpoint, a line for the cursor");

    if (!ImGui::BeginChild("listing", {0.0f, 0.0f}, ImGuiChildFlags_Borders))
    {
        ImGui::EndChild();
        return;
    }

    auto at = findListingStart(cpu, listingAddress & mask);
    auto lineHeight = ImGui::GetTextLineHeight();
    auto* drawList = ImGui::GetWindowDrawList();

    for (auto line = 0; line < listingLines; ++line)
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

        auto text = eacp::Strings::format("{}{:04X}  {:<15}{}",
                           isPc ? "> " : "  ",
                           at,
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
    auto mask = addressMaskOf(space);

    ImGui::SameLine();

    if (inputHex("Go to##memory", gotoAddress, 4, 60.0f))
    {
        gotoAddress &= mask;
        scrollToGoto = true;
    }

    // The byte editor: writes go through poke(), which changes RAM and
    // leaves ROM and I/O alone.
    inputHex("Address", editAddress, 4, 60.0f);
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

    auto rows = (space.bytes.size() + bytesPerRow - 1) / bytesPerRow;
    auto lineHeight = ImGui::GetTextLineHeightWithSpacing();

    if (scrollToGoto)
    {
        ImGui::SetScrollY(static_cast<float>(gotoAddress / bytesPerRow) * lineHeight);
        scrollToGoto = false;
    }

    auto charWidth = ImGui::CalcTextSize("0").x;
    auto clipper = ImGuiListClipper {};
    clipper.Begin(rows, lineHeight);

    while (clipper.Step())
    {
        for (auto row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
        {
            auto base = row * bytesPerRow;
            auto ascii = std::string {};

            ImGui::Text("%04X:", base);

            for (auto column = 0; column < bytesPerRow; ++column)
            {
                auto address = base + column;

                if (address >= space.bytes.size())
                    break;

                auto value = space.bytes[address];
                ascii += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : '.';

                ImGui::SameLine(0.0f, column == 8 ? charWidth * 1.5f : charWidth * 0.5f);

                auto label = eacp::Strings::format("{:02X}##{}", value, address);
                auto isEdited = static_cast<std::uint32_t>(address) == editAddress;

                if (ImGui::Selectable(label.c_str(),
                                      isEdited,
                                      ImGuiSelectableFlags_None,
                                      {charWidth * 2.0f, 0.0f}))
                {
                    editAddress = static_cast<std::uint32_t>(address);
                    editValue = value;
                }
            }

            ImGui::SameLine(0.0f, charWidth * 2.0f);
            ImGui::TextUnformatted(ascii.c_str());
        }
    }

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
