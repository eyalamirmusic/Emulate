#pragma once

#include <array>
#include <cstdint>

namespace Emulate
{
// The logical controls of an arcade cabinet. A frontend maps keys and pads to
// these; a driver reads them when the game reads its input ports and packs
// them into whatever bits (and polarity) its hardware uses.
enum class Button
{
    coin1,
    coin2,
    start1,
    start2,
    service,
    tilt,
    p1Up,
    p1Down,
    p1Left,
    p1Right,
    p1Button1,
    p1Button2,
    p1Button3,
    p2Up,
    p2Down,
    p2Left,
    p2Right,
    p2Button1,
    p2Button2,
    p2Button3,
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
