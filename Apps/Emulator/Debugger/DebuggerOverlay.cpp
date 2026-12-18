#include "DebuggerOverlay.h"

#include "DebugBridge.h"

#include <eacp/Graphics/Graphics/Keyboard.h>

namespace Emulate
{
DebuggerOverlay::DebuggerOverlay(eacp::Graphics::View& screenToUse)
    : screen(screenToUse)
{
    // The debugger stays in the tree when hidden, drawing nothing: taking a
    // composited view out and putting it back is the path to avoid.
    addSubview(screen);
    addSubview(debugger);
}

void DebuggerOverlay::connect(DebugBridge& bridgeToUse, const AudioOutput& audio)
{
    bridge = &bridgeToUse;
    debugger.connect(bridgeToUse, audio);
    bridge->setVisible(showing);
}

void DebuggerOverlay::update(const eacp::Graphics::GameInputFrame& frame)
{
    // Shown when the machine has just paused (a breakpoint, a run-to), not
    // while a pause the user hid it from is still being lifted.
    auto isPaused = bridge != nullptr && bridge->isPaused();

    if (frame.wasPressed(eacp::Graphics::KeyCode::F12))
        setShowing(!showing);
    else if (!showing && isPaused && !wasPaused)
        setShowing(true);

    wasPaused = isPaused;
}

void DebuggerOverlay::setShowing(bool shouldShow)
{
    showing = shouldShow;
    debugger.setShowing(showing);

    if (bridge == nullptr)
        return;

    bridge->setVisible(showing);

    if (!showing && bridge->isPaused())
        bridge->resume();
}

bool DebuggerOverlay::wantsKeyboard() const
{
    return showing && debugger.wantsKeyboard();
}

void DebuggerOverlay::resized()
{
    auto bounds = getLocalBounds();
    screen.setBounds(bounds);
    debugger.setBounds(bounds);
}
} // namespace Emulate
