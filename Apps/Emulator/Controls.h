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
// direction, on any gamepad.
struct ControlBinding
{
    Button button = Button::count;
    eacp::Vector<std::string> keys;
    eacp::Vector<eacp::Graphics::GamepadButton> padButtons;
    StickDirection stick = StickDirection::none;

    MIRO_REFLECT(button, keys, padButtons, stick)
};

// The cabinet's controls from the keyboard and gamepads, as kept in the
// settings file. A control with no binding is never pressed.
struct ControlMap
{
    eacp::Vector<ControlBinding> bindings;

    MIRO_REFLECT(bindings)
};

// The controls the Emulator starts with:
//
//   coin          5 or C         gamepad Back
//   1P / 2P start 1 / 2 or Return gamepad Start (1P)
//   joystick      arrow keys     d-pad or left stick (up, down, left, right)
//   fire          Space, Z or Control  gamepad South (A / cross)
//
// Every gamepad drives player 1, as an upright cabinet's one set of controls.
// The mapping is the same for every driver: each reads the buttons its
// hardware has (a left/right-only board ignores up and down).
ControlMap getDefaultControls();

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
    };

    bool isHeld(const Binding& binding,
                const eacp::Graphics::GameInputFrame& frame) const;

    eacp::Vector<Binding> bindings;
};
} // namespace Emulate
