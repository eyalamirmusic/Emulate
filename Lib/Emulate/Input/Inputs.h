#pragma once

#include <array>
#include <cstdint>

namespace Emulate
{
// The logical controls of an arcade cabinet. A frontend maps keys and pads to
// these; a driver reads them when the game reads its input ports and packs
// them into whatever bits (and polarity) its hardware uses.
//
// Up to four players, each with a joystick and six buttons (enough for a
// six-button fighter); a board reads only the ones its cabinet has. Settings
// files name these, so a name, once added, stays.
enum class Button
{
    coin1,
    coin2,
    coin3,
    coin4,
    start1,
    start2,
    start3,
    start4,
    service,
    tilt,
    p1Up,
    p1Down,
    p1Left,
    p1Right,
    p1Button1,
    p1Button2,
    p1Button3,
    p1Button4,
    p1Button5,
    p1Button6,
    p2Up,
    p2Down,
    p2Left,
    p2Right,
    p2Button1,
    p2Button2,
    p2Button3,
    p2Button4,
    p2Button5,
    p2Button6,
    p3Up,
    p3Down,
    p3Left,
    p3Right,
    p3Button1,
    p3Button2,
    p3Button3,
    p3Button4,
    p3Button5,
    p3Button6,
    p4Up,
    p4Down,
    p4Left,
    p4Right,
    p4Button1,
    p4Button2,
    p4Button3,
    p4Button4,
    p4Button5,
    p4Button6,
    count
};

// The state of every control for the frame being run. Set by the frontend (or
// a headless script) between frames, read by the machine during one, so a
// recorded input sequence replays to the same frames.
class Inputs
{
public:
    void set(Button button, bool down) noexcept;
    bool isDown(Button button) const noexcept;
    void clear() noexcept;

    // An active-high byte from eight buttons, bit 0 first. Button::count
    // marks an unused bit, which reads 0.
    std::uint8_t pack(const std::array<Button, 8>& bits) const noexcept;

    bool operator==(const Inputs&) const noexcept = default;

private:
    std::array<bool, static_cast<int>(Button::count)> buttons {};
};

} // namespace Emulate
