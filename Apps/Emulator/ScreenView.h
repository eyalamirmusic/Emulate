#pragma once

#include "CrtPresets.h"
#include "CrtShader.h"

#include <Emulate/Machine/MachineInfo.h>
#include <Emulate/Video/Picture.h>
#include <Emulate/Video/Rotation.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Sprites/Sprites.h>

#include <functional>
#include <optional>

namespace Emulate
{
// Shows a machine's picture. Each display refresh it calls onRefresh (which
// asks the emulation thread for the next frame), then takes the newest finished
// picture from takePicture, if there is one, uploads it into a texture at the
// machine's own resolution, and draws that texture turned the way the machine's
// monitor is mounted and fitted into the window, letterboxed in black. With the
// CRT preset off it is drawn with nearest filtering; with any other it goes
// through CrtShader at display resolution. It knows nothing about where
// pictures come from.
class ScreenView final : public eacp::GPU::GPUView
{
public:
    ScreenView();

    void update(eacp::Threads::FrameTime time) override;
    void render(eacp::GPU::Frame& frame) override;

    void setRotation(Rotation rotationToUse);

    void setPreset(CrtPreset presetToUse);
    CrtPreset getPreset() const noexcept { return preset; }

    // Given when the refresh arrived, in seconds on a steady clock.
    std::function<void(double)> onRefresh = [](double) {};

    // Null when nothing new is ready; the last picture stays on screen.
    std::function<const Picture*()> takePicture = []
    { return static_cast<const Picture*>(nullptr); };

private:
    void upload(const Picture& picture);
    eacp::Graphics::Rect screenArea() const;
    void drawScreen();
    void drawCrt(eacp::GPU::RenderPass& pass, const eacp::GPU::Frame& frame);
    CrtShader& getCrtShader();

    std::optional<eacp::GPU::Texture> screen;
    eacp::Sprites::SpriteRenderer sprites;
    Rotation rotation = Rotation::none;

    CrtPreset preset = CrtPreset::off;
    CrtSettings settings;

    // Made the first time a CRT preset is drawn.
    std::optional<CrtShader> crt;
};
} // namespace Emulate
