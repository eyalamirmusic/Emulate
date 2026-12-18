#pragma once

#include "TestTone.h"

#include <Emulate/Machine/Machine.h>

#include <cstdint>

namespace Emulate
{
// The smallest whole machine: no CPU, one sound device and a picture worked out
// from the frame number. Each frame shows colour bars, a scrolling checkerboard
// and a bouncing box, with a quiet tone underneath. It runs through the same
// Machine API a board driver does (runFrame, save states, inputs), so the apps
// and the headless runner are proven before a real board exists, and it stays
// as the machine their smoke tests run. Integer arithmetic throughout, so its
// hashes match on every build machine.
class TestPatternMachine final : public Machine
{
public:
    static constexpr auto name = "testpattern";

    TestPatternMachine();

    static MachineInfo makeInfo();

protected:
    void renderPicture(Picture& picture) override;

private:
    TestTone tone {getScheduler(), 440, makeInfo().sampleRate};
};
} // namespace Emulate
