#pragma once

#include <Emulate/Input/Inputs.h>

#include <eacp/Core/Utils/Containers.h>
#include <eacp/Graphics/Input/GameInput.h>

#include <Miro/Reflect.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Emulate
{
// A direction of a gamepad's left stick, pushed past halfway.
enum class StickDirection
{
    none,
    up,
    down,
    left,
    right
};

// What drives one cabinet control: any of these keys (eacp KeyCode names,
// "Space", "LeftArrow", "Num5"; see findKeyCode), gamepad buttons or a stick
// direction. The pad ones are read from one gamepad, counted from 0 in the
// order the pads connected, or from every gamepad when it is anyGamepad.
struct ControlBinding
{
    static constexpr int anyGamepad = -1;

    Button button = Button::count;
    eacp::Vector<std::string> keys;
    eacp::Vector<eacp::Graphics::GamepadButton> padButtons;
    StickDirection stick = StickDirection::none;
    int gamepad = anyGamepad;

    MIRO_REFLECT(button, keys, padButtons, stick, gamepad)
};

// The cabinet's controls from the keyboard and gamepads, as kept in the
// settings file. A control with no binding is never pressed.
struct ControlMap
{
    eacp::Vector<ControlBinding> bindings;

    MIRO_REFLECT(bindings)
};

// The controls the Emulator starts with, on the keyboard:
//
//              coin       start          joystick     button 1, 2, 3
//   player 1   5 or C     1 or Return    arrow keys   Space/Z/Control, X, Shift
//   player 2   6          2              W A S D      Q, E
//   player 3   7          3              I J K L      U, Y
//   player 4   8          4              keypad 8456  keypad 0, keypad .
//
// (O, R, Delete and the F keys are the app's own.) The first gamepad to
// connect is player 1, the second player 2, and so on, each the same way:
// Back is coin, Start is start, the d-pad or left stick the joystick, and
// South, East, West, North, LeftShoulder, RightShoulder buttons 1 to 6.
//
// The mapping is the same for every driver: each reads the buttons its
// hardware has (a left/right-only board ignores up and down, a two-player
// one players 3 and 4).
ControlMap getDefaultControls();

// Brings the "controls" of a settings file written before players 3 and 4 had
// controls (settings version 1, where every gamepad drove player 1) up to
// date: its pad bindings become the first gamepad's, and each default binding
// for a control the file leaves unbound is added, less any key or pad input
// the file already uses. A file without a list of bindings is left alone.
void upgradeControlsFromVersion1(Miro::JSON& settings);

// The eacp KeyCode a name stands for ("Space", "a", "F2"), case ignored.
std::optional<std::uint16_t> findKeyCode(std::string_view name);

// A ControlMap ready to read each refresh: key names looked up once. Unknown
// key names are left out.
class Controls
{
public:
    explicit Controls(const ControlMap& map = getDefaultControls());

    Inputs read(const eacp::Graphics::GameInputFrame& frame) const;

private:
    struct Binding
    {
        Button button = Button::count;
        eacp::Vector<std::uint16_t> keys;
        eacp::Vector<eacp::Graphics::GamepadButton> padButtons;
        StickDirection stick = StickDirection::none;
        int gamepad = ControlBinding::anyGamepad;
    };

    bool isHeld(const Binding& binding,
                const eacp::Graphics::GameInputFrame& frame) const;

    eacp::Vector<Binding> bindings;
};
} // namespace Emulate
