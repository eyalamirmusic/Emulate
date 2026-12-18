#pragma once

#include "../Core/Time.h"

#include <string>

namespace Emulate
{
// How the monitor sits in the cabinet: the picture is produced unrotated and
// the frontend turns it.
enum class Rotation
{
    none,
    clockwise90,
    upsideDown,
    anticlockwise90
};

// What a frontend needs to know about a machine before running it.
struct MachineInfo
{
    MIRO_REFLECT(name,
                 description,
                 width,
                 height,
                 frameRate,
                 sampleRate,
                 numChannels,
                 rotation)

    std::string name;
    std::string description;
    int width = 256;
    int height = 224;
    Clock frameRate = Clock::fromHz(60);
    int sampleRate = 48000;
    int numChannels = 1;
    Rotation rotation = Rotation::none;
};

} // namespace Emulate
