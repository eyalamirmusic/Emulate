#include "Controls.h"

#include <eacp/Graphics/Graphics/Keyboard.h>

#include <initializer_list>

namespace Emulate
{
namespace
{
using eacp::Graphics::GameInputFrame;
using eacp::Graphics::GamepadButton;
using eacp::Graphics::GamepadState;

namespace Keys = eacp::Graphics::KeyCode;

constexpr float stickThreshold = 0.5f;

bool anyKeyDown(const GameInputFrame& frame,
                std::initializer_list<std::uint16_t> keys)
{
    for (auto key: keys)
        if (frame.isDown(key))
            return true;

    return false;
}

bool anyPad(const GameInputFrame& frame, bool (*isHeld)(const GamepadState&))
{
    for (auto& pad: frame.gamepads())
        if (isHeld(pad))
            return true;

    return false;
}

bool padButton(const GameInputFrame& frame, GamepadButton button)
{
    for (auto& pad: frame.gamepads())
        if (pad.isDown(button))
            return true;

    return false;
}
} // namespace

Inputs readControls(const GameInputFrame& frame)
{
    auto inputs = Inputs {};

    auto padLeft = anyPad(frame,
                          [](const GamepadState& pad)
                          {
                              return pad.isDown(GamepadButton::DpadLeft)
                                     || pad.leftStick().x < -stickThreshold;
                          });

    auto padRight = anyPad(frame,
                           [](const GamepadState& pad)
                           {
                               return pad.isDown(GamepadButton::DpadRight)
                                      || pad.leftStick().x > stickThreshold;
                           });

    // Stick y runs up.
    auto padUp = anyPad(frame,
                        [](const GamepadState& pad)
                        {
                            return pad.isDown(GamepadButton::DpadUp)
                                   || pad.leftStick().y > stickThreshold;
                        });

    auto padDown = anyPad(frame,
                          [](const GamepadState& pad)
                          {
                              return pad.isDown(GamepadButton::DpadDown)
                                     || pad.leftStick().y < -stickThreshold;
                          });

    inputs.set(Button::p1Up, frame.isDown(Keys::UpArrow) || padUp);
    inputs.set(Button::p1Down, frame.isDown(Keys::DownArrow) || padDown);
    inputs.set(Button::coin1,
               anyKeyDown(frame, {Keys::Num5, Keys::C})
                   || padButton(frame, GamepadButton::Back));
    inputs.set(Button::start1,
               anyKeyDown(frame, {Keys::Num1, Keys::Return})
                   || padButton(frame, GamepadButton::Start));
    inputs.set(Button::start2, frame.isDown(Keys::Num2));
    inputs.set(Button::p1Left, frame.isDown(Keys::LeftArrow) || padLeft);
    inputs.set(Button::p1Right, frame.isDown(Keys::RightArrow) || padRight);
    inputs.set(Button::p1Button1,
               anyKeyDown(frame, {Keys::Space, Keys::Z, Keys::Control})
                   || padButton(frame, GamepadButton::South));

    return inputs;
}
} // namespace Emulate
