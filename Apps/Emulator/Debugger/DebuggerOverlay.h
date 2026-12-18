#pragma once

#include "DebuggerView.h"

#include <eacp/Graphics/Graphics.h>
#include <eacp/Graphics/Input/GameInput.h>

namespace Emulate
{
class DebugBridge;

// The window's content: the machine's screen, with the debugger's windows
// over it when shown. F12 shows and hides them; a breakpoint hit while they
// are hidden shows them. Hiding them lets a paused machine run on (its
// breakpoints stay set).
class DebuggerOverlay final : public eacp::Graphics::View
{
public:
    explicit DebuggerOverlay(eacp::Graphics::View& screenToUse);

    // The running machine's bridge and audio, again whenever it is replaced.
    void connect(DebugBridge& bridgeToUse, const AudioOutput& audio);

    // Each display refresh, with that refresh's input: handles F12.
    void update(const eacp::Graphics::GameInputFrame& frame);

    void setShowing(bool shouldShow);
    bool isShowing() const noexcept { return showing; }

    // Whether a debugger window has the keyboard (an address or value being
    // typed), so the app's own keys should leave it alone.
    bool wantsKeyboard() const;

    void resized() override;

private:
    eacp::Graphics::View& screen;
    DebuggerView debugger;
    DebugBridge* bridge = nullptr;
    bool showing = false;
    bool wasPaused = false;
};
} // namespace Emulate
