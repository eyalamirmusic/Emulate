#pragma once

#include <Emulate/Input/Inputs.h>

#include <eacp/Graphics/Input/GameInput.h>

namespace Emulate
{
// The cabinet's controls from the keyboard and any gamepad:
//
//   coin          5 or C         gamepad Back
//   1P / 2P start 1 / 2 or Return gamepad Start (1P)
//   joystick      arrow keys     d-pad or left stick (up, down, left, right)
//   fire          Space, Z or Control  gamepad South (A / cross)
//
// Every gamepad drives player 1, as an upright cabinet's one set of controls.
// The mapping is the same for every driver: each reads the buttons its
// hardware has (a left/right-only board ignores up and down).
Inputs readControls(const eacp::Graphics::GameInputFrame& frame);
} // namespace Emulate
