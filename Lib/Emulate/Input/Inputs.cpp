#include "Inputs.h"

namespace Emulate
{
namespace
{
bool isButton(Button button) noexcept
{
    return button >= Button::coin1 && button < Button::count;
}
} // namespace

void Inputs::set(Button button, bool down) noexcept
{
    if (isButton(button))
        buttons[static_cast<std::size_t>(button)] = down;
}

bool Inputs::isDown(Button button) const noexcept
{
    return isButton(button) && buttons[static_cast<std::size_t>(button)];
}

void Inputs::clear() noexcept
{
    buttons.fill(false);
}

std::uint8_t Inputs::pack(const std::array<Button, 8>& bits) const noexcept
{
    auto value = 0;

    for (auto bit = 0; bit < 8; ++bit)
        if (isDown(bits[static_cast<std::size_t>(bit)]))
            value |= 1 << bit;

    return static_cast<std::uint8_t>(value);
}

} // namespace Emulate
