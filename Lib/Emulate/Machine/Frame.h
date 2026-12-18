#pragma once

#include "../Core/Time.h"
#include "../Sound/AudioBlock.h"
#include "../Video/Picture.h"

#include <cstdint>

namespace Emulate
{
// What one call to Machine::runFrame() produces: the picture at the frame's
// end and the audio for the machine time from startTime to endTime.
struct Frame
{
    std::int64_t number = 0;
    Time startTime;
    Time endTime;
    Picture picture;
    AudioBlock audio;
};

} // namespace Emulate
