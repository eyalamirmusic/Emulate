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

constexpr int numPlayers = 4;

// A player's joystick and buttons run in the same order for every player.
constexpr int controlsPerPlayer =
    static_cast<int>(Button::p2Up) - static_cast<int>(Button::p1Up);
constexpr int buttonsPerPlayer = controlsPerPlayer - 4;

static_assert(static_cast<int>(Button::p1Button1) == static_cast<int>(Button::p1Up) + 4);
static_assert(static_cast<int>(Button::p4Up)
              == static_cast<int>(Button::p1Up) + 3 * controlsPerPlayer);
static_assert(static_cast<int>(Button::count)
              == static_cast<int>(Button::p1Up) + numPlayers * controlsPerPlayer);

// Player `player`'s (from 0) control `control`: up, down, left, right, then
// button 1 onwards.
Button playerControl(int player, int control)
{
    return static_cast<Button>(static_cast<int>(Button::p1Up)
                               + player * controlsPerPlayer + control);
}

Button coin(int player)
{
    return static_cast<Button>(static_cast<int>(Button::coin1) + player);
}

Button start(int player)
{
    return static_cast<Button>(static_cast<int>(Button::start1) + player);
}

// One player's keys on the keyboard, in playerControl's order after coin and
// start. A player has keys for as many buttons as `buttons` lists.
struct PlayerKeys
{
    eacp::Vector<std::string> coin;
    eacp::Vector<std::string> start;
    std::array<eacp::Vector<std::string>, 4> joystick;
    eacp::Vector<eacp::Vector<std::string>> buttons;
};

constexpr auto joystickPad =
    std::array {GamepadButton::DpadUp,
                GamepadButton::DpadDown,
                GamepadButton::DpadLeft,
                GamepadButton::DpadRight};

constexpr auto joystickStick = std::array {
    StickDirection::up, StickDirection::down, StickDirection::left, StickDirection::right};

constexpr auto buttonPad = std::array {GamepadButton::South,
                                       GamepadButton::East,
                                       GamepadButton::West,
                                       GamepadButton::North,
                                       GamepadButton::LeftShoulder,
                                       GamepadButton::RightShoulder};

static_assert(static_cast<int>(buttonPad.size()) == buttonsPerPlayer);

ControlBinding bind(Button button,
                    eacp::Vector<std::string> keys,
                    int gamepad,
                    eacp::Vector<GamepadButton> padButtons,
                    StickDirection stick = StickDirection::none)
{
    auto binding = ControlBinding {};
    binding.button = button;
    binding.keys = std::move(keys);
    binding.padButtons = std::move(padButtons);
    binding.stick = stick;
    binding.gamepad = gamepad;
    return binding;
}

void addPlayer(ControlMap& map, int player, const PlayerKeys& keys)
{
    map.bindings.add(bind(coin(player), keys.coin, player, {GamepadButton::Back}));
    map.bindings.add(bind(start(player), keys.start, player, {GamepadButton::Start}));

    for (auto i = 0; i < 4; ++i)
    {
        auto index = static_cast<std::size_t>(i);
        map.bindings.add(bind(playerControl(player, i),
                              keys.joystick[index],
                              player,
                              {joystickPad[index]},
                              joystickStick[index]));
    }

    for (auto i = 0; i < buttonsPerPlayer; ++i)
    {
        auto index = static_cast<std::size_t>(i);
        auto buttonKeys =
            i < keys.buttons.size() ? keys.buttons[i] : eacp::Vector<std::string> {};

        map.bindings.add(bind(
            playerControl(player, 4 + i), std::move(buttonKeys), player, {buttonPad[index]}));
    }
}

using JsonStrings = eacp::Vector<std::string>;

const Miro::JSON* findIn(const Miro::JSON& object, std::string_view key)
{
    return object.isObject() ? Miro::Json::find(object.asObject(), key) : nullptr;
}

std::string stringAt(const Miro::JSON& object, std::string_view key)
{
    auto* found = findIn(object, key);
    return found != nullptr && found->isString() ? found->asString() : std::string {};
}

JsonStrings stringsAt(const Miro::JSON& object, std::string_view key)
{
    auto strings = JsonStrings {};

    if (auto* found = findIn(object, key); found != nullptr && found->isArray())
        for (auto& item: found->asArray())
            if (item.isString())
                strings.add(item.asString());

    return strings;
}

bool containsName(const JsonStrings& names, const std::string& name)
{
    return names.findIf([&](auto& used)
                        { return eacp::Strings::equalsCaseInsensitive(used, name); })
           != nullptr;
}

// `names` as a JSON list, less the ones already in `used`.
Miro::JSON unusedOf(const JsonStrings& names, const JsonStrings& used)
{
    auto list = Miro::Json::Array {};

    for (auto& name: names)
        if (!containsName(used, name))
            list.add(Miro::JSON {name});

    return Miro::JSON {std::move(list)};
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
    auto players = std::array {
        PlayerKeys {{"Num5", "C"},
                    {"Num1", "Return"},
                    {{{"UpArrow"}, {"DownArrow"}, {"LeftArrow"}, {"RightArrow"}}},
                    {{"Space", "Z", "Control"}, {"X"}, {"Shift"}}},
        PlayerKeys {{"Num6"}, {"Num2"}, {{{"W"}, {"S"}, {"A"}, {"D"}}}, {{"Q"}, {"E"}}},
        PlayerKeys {{"Num7"}, {"Num3"}, {{{"I"}, {"K"}, {"J"}, {"L"}}}, {{"U"}, {"Y"}}},
        PlayerKeys {{"Num8"},
                    {"Num4"},
                    {{{"Keypad8"}, {"Keypad5"}, {"Keypad4"}, {"Keypad6"}}},
                    {{"Keypad0"}, {"KeypadDecimal"}}},
    };

    static_assert(players.size() == numPlayers);

    auto map = ControlMap {};

    for (auto player = 0; player < numPlayers; ++player)
        addPlayer(map, player, players[static_cast<std::size_t>(player)]);

    return map;
}

void upgradeControlsFromVersion1(Miro::JSON& settings)
{
    if (!settings.isObject())
        return;

    auto* controls = Miro::Json::find(settings.asObject(), "controls");

    if (controls == nullptr || !controls->isObject())
        return;

    auto* found = Miro::Json::find(controls->asObject(), "bindings");

    if (found == nullptr || !found->isArray())
        return;

    auto bindings = found->asArray();
    auto bound = JsonStrings {};
    auto keys = JsonStrings {};
    auto padButtons = JsonStrings {};
    auto sticks = JsonStrings {};

    // Version 1 read every gamepad as player 1's: the first one keeps that.
    for (auto& binding: bindings)
    {
        if (!binding.isObject())
            continue;

        bound.add(stringAt(binding, "button"));
        keys.addFrom(stringsAt(binding, "keys"));
        padButtons.addFrom(stringsAt(binding, "padButtons"));
        sticks.add(stringAt(binding, "stick"));

        auto& object = binding.asObject();

        if (Miro::Json::find(object, "gamepad") == nullptr)
            object["gamepad"] = 0;
    }

    for (auto& binding: getDefaultControls().bindings)
    {
        auto added = Miro::toJSON(binding);

        if (containsName(bound, stringAt(added, "button")))
            continue;

        auto& object = added.asObject();
        object["keys"] = unusedOf(stringsAt(added, "keys"), keys);

        // The file's pad inputs are now the first gamepad's.
        if (binding.gamepad == 0)
        {
            object["padButtons"] = unusedOf(stringsAt(added, "padButtons"), padButtons);

            if (containsName(sticks, stringAt(added, "stick")))
                object["stick"] = Miro::toJSON(StickDirection::none);
        }

        bindings.add(std::move(added));
    }

    *found = Miro::JSON {std::move(bindings)};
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
        resolved.gamepad = binding.gamepad;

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

    auto& pads = frame.gamepads();

    for (auto index = 0; index < static_cast<int>(pads.size()); ++index)
    {
        if (binding.gamepad != ControlBinding::anyGamepad && binding.gamepad != index)
            continue;

        auto& pad = pads[static_cast<std::size_t>(index)];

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
