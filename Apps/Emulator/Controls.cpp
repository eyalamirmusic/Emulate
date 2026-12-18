#include "Controls.h"

#include <eacp/Core/Utils/Strings.h>
#include <eacp/Graphics/Graphics/Keyboard.h>

#include <array>
#include <utility>

namespace Emulate
{
namespace
{
using eacp::Graphics::GameInputFrame;
using eacp::Graphics::GamepadButton;
using eacp::Graphics::GamepadState;

namespace Keys = eacp::Graphics::KeyCode;

constexpr float stickThreshold = 0.5f;

struct KeyName
{
    std::string_view name;
    std::uint16_t code = 0;
};

// eacp's KeyCode constants by their own names, so the settings file reads the
// way the code does.
constexpr auto keyNames = std::array {
    KeyName {"A", Keys::A},
    KeyName {"B", Keys::B},
    KeyName {"C", Keys::C},
    KeyName {"D", Keys::D},
    KeyName {"E", Keys::E},
    KeyName {"F", Keys::F},
    KeyName {"G", Keys::G},
    KeyName {"H", Keys::H},
    KeyName {"I", Keys::I},
    KeyName {"J", Keys::J},
    KeyName {"K", Keys::K},
    KeyName {"L", Keys::L},
    KeyName {"M", Keys::M},
    KeyName {"N", Keys::N},
    KeyName {"O", Keys::O},
    KeyName {"P", Keys::P},
    KeyName {"Q", Keys::Q},
    KeyName {"R", Keys::R},
    KeyName {"S", Keys::S},
    KeyName {"T", Keys::T},
    KeyName {"U", Keys::U},
    KeyName {"V", Keys::V},
    KeyName {"W", Keys::W},
    KeyName {"X", Keys::X},
    KeyName {"Y", Keys::Y},
    KeyName {"Z", Keys::Z},
    KeyName {"Num0", Keys::Num0},
    KeyName {"Num1", Keys::Num1},
    KeyName {"Num2", Keys::Num2},
    KeyName {"Num3", Keys::Num3},
    KeyName {"Num4", Keys::Num4},
    KeyName {"Num5", Keys::Num5},
    KeyName {"Num6", Keys::Num6},
    KeyName {"Num7", Keys::Num7},
    KeyName {"Num8", Keys::Num8},
    KeyName {"Num9", Keys::Num9},
    KeyName {"Space", Keys::Space},
    KeyName {"Return", Keys::Return},
    KeyName {"Tab", Keys::Tab},
    KeyName {"Delete", Keys::Delete},
    KeyName {"Escape", Keys::Escape},
    KeyName {"LeftArrow", Keys::LeftArrow},
    KeyName {"RightArrow", Keys::RightArrow},
    KeyName {"DownArrow", Keys::DownArrow},
    KeyName {"UpArrow", Keys::UpArrow},
    KeyName {"F1", Keys::F1},
    KeyName {"F2", Keys::F2},
    KeyName {"F3", Keys::F3},
    KeyName {"F4", Keys::F4},
    KeyName {"F5", Keys::F5},
    KeyName {"F6", Keys::F6},
    KeyName {"F7", Keys::F7},
    KeyName {"F8", Keys::F8},
    KeyName {"F9", Keys::F9},
    KeyName {"F10", Keys::F10},
    KeyName {"F11", Keys::F11},
    KeyName {"F12", Keys::F12},
    KeyName {"Minus", Keys::Minus},
    KeyName {"Equals", Keys::Equals},
    KeyName {"LeftBracket", Keys::LeftBracket},
    KeyName {"RightBracket", Keys::RightBracket},
    KeyName {"Backslash", Keys::Backslash},
    KeyName {"Semicolon", Keys::Semicolon},
    KeyName {"Quote", Keys::Quote},
    KeyName {"Comma", Keys::Comma},
    KeyName {"Period", Keys::Period},
    KeyName {"Slash", Keys::Slash},
    KeyName {"Grave", Keys::Grave},
    KeyName {"Home", Keys::Home},
    KeyName {"End", Keys::End},
    KeyName {"PageUp", Keys::PageUp},
    KeyName {"PageDown", Keys::PageDown},
    KeyName {"ForwardDelete", Keys::ForwardDelete},
    KeyName {"CapsLock", Keys::CapsLock},
    KeyName {"Shift", Keys::Shift},
    KeyName {"RightShift", Keys::RightShift},
    KeyName {"Control", Keys::Control},
    KeyName {"RightControl", Keys::RightControl},
    KeyName {"Option", Keys::Option},
    KeyName {"RightOption", Keys::RightOption},
    KeyName {"Alt", Keys::Alt},
    KeyName {"RightAlt", Keys::RightAlt},
    KeyName {"Command", Keys::Command},
    KeyName {"RightCommand", Keys::RightCommand},
    KeyName {"KeypadEnter", Keys::KeypadEnter},
    KeyName {"Keypad0", Keys::Keypad0},
    KeyName {"Keypad1", Keys::Keypad1},
    KeyName {"Keypad2", Keys::Keypad2},
    KeyName {"Keypad3", Keys::Keypad3},
    KeyName {"Keypad4", Keys::Keypad4},
    KeyName {"Keypad5", Keys::Keypad5},
    KeyName {"Keypad6", Keys::Keypad6},
    KeyName {"Keypad7", Keys::Keypad7},
    KeyName {"Keypad8", Keys::Keypad8},
    KeyName {"Keypad9", Keys::Keypad9},
    KeyName {"KeypadDecimal", Keys::KeypadDecimal},
    KeyName {"KeypadPlus", Keys::KeypadPlus},
    KeyName {"KeypadMinus", Keys::KeypadMinus},
    KeyName {"KeypadMultiply", Keys::KeypadMultiply},
    KeyName {"KeypadDivide", Keys::KeypadDivide},
    KeyName {"KeypadClear", Keys::KeypadClear},
    KeyName {"KeypadEquals", Keys::KeypadEquals},
};

ControlBinding bind(Button button,
                    eacp::Vector<std::string> keys,
                    eacp::Vector<GamepadButton> padButtons = {},
                    StickDirection stick = StickDirection::none)
{
    auto binding = ControlBinding {};
    binding.button = button;
    binding.keys = std::move(keys);
    binding.padButtons = std::move(padButtons);
    binding.stick = stick;
    return binding;
}

// Stick y runs up.
bool isPushed(const GamepadState& pad, StickDirection direction)
{
    auto stick = pad.leftStick();

    switch (direction)
    {
        case StickDirection::up:
            return stick.y > stickThreshold;
        case StickDirection::down:
            return stick.y < -stickThreshold;
        case StickDirection::left:
            return stick.x < -stickThreshold;
        case StickDirection::right:
            return stick.x > stickThreshold;
        case StickDirection::none:
            break;
    }

    return false;
}
} // namespace

ControlMap getDefaultControls()
{
    using enum GamepadButton;

    auto map = ControlMap {};
    map.bindings = {
        bind(Button::coin1, {"Num5", "C"}, {Back}),
        bind(Button::start1, {"Num1", "Return"}, {Start}),
        bind(Button::start2, {"Num2"}),
        bind(Button::p1Up, {"UpArrow"}, {DpadUp}, StickDirection::up),
        bind(Button::p1Down, {"DownArrow"}, {DpadDown}, StickDirection::down),
        bind(Button::p1Left, {"LeftArrow"}, {DpadLeft}, StickDirection::left),
        bind(Button::p1Right, {"RightArrow"}, {DpadRight}, StickDirection::right),
        bind(Button::p1Button1, {"Space", "Z", "Control"}, {South}),
    };

    return map;
}

std::optional<std::uint16_t> findKeyCode(std::string_view name)
{
    for (auto& key: keyNames)
        if (eacp::Strings::equalsCaseInsensitive(name, key.name))
            return key.code;

    return std::nullopt;
}

Controls::Controls(const ControlMap& map)
{
    for (auto& binding: map.bindings)
    {
        if (binding.button == Button::count)
            continue;

        auto resolved = Binding {};
        resolved.button = binding.button;
        resolved.padButtons = binding.padButtons;
        resolved.stick = binding.stick;

        for (auto& name: binding.keys)
            if (auto code = findKeyCode(name))
                resolved.keys.add(*code);

        bindings.add(std::move(resolved));
    }
}

bool Controls::isHeld(const Binding& binding, const GameInputFrame& frame) const
{
    for (auto key: binding.keys)
        if (frame.isDown(key))
            return true;

    for (auto& pad: frame.gamepads())
    {
        for (auto button: binding.padButtons)
            if (pad.isDown(button))
                return true;

        if (isPushed(pad, binding.stick))
            return true;
    }

    return false;
}

Inputs Controls::read(const GameInputFrame& frame) const
{
    auto inputs = Inputs {};

    // Several bindings may name one control: it is down if any of them is.
    for (auto& binding: bindings)
        if (isHeld(binding, frame))
            inputs.set(binding.button, true);

    return inputs;
}
} // namespace Emulate
