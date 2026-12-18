#include "CrtPresets.h"

#include <eacp/Core/Utils/Strings.h>

namespace Emulate
{
namespace
{
// Flat rows softened only by thin dark gaps: the picture stays crisp and
// bright, with no mask or distortion.
CrtSettings makeCleanScanlines() noexcept
{
    auto settings = CrtSettings {};
    settings.scanlineStrength = 0.8f;
    settings.beamWidthDark = 0.2f;
    settings.beamWidthBright = 0.3f;
    settings.horizontalBlur = 0.3f;
    settings.brightness = 1.1f;
    return settings;
}

// An arcade monitor: thin beams that swell when bright, a soft horizontal
// spread, a slot mask, some glow, a gently curved tube and darker corners.
CrtSettings makeArcadeCrt() noexcept
{
    auto settings = CrtSettings {};
    settings.scanlineStrength = 1.f;
    settings.beamWidthDark = 0.16f;
    settings.beamWidthBright = 0.32f;
    settings.horizontalBlur = 0.42f;
    settings.mask = CrtMask::shadowMask;
    settings.maskStrength = 0.3f;
    settings.bloom = 0.1f;
    settings.curvature = 0.04f;
    settings.vignette = 0.3f;
    settings.inputGamma = 2.4f;
    settings.outputGamma = 2.2f;
    settings.brightness = 1.25f;
    return settings;
}
} // namespace

CrtSettings getCrtSettings(CrtPreset preset) noexcept
{
    switch (preset)
    {
        case CrtPreset::off:
            break;
        case CrtPreset::cleanScanlines:
            return makeCleanScanlines();
        case CrtPreset::arcadeCrt:
            return makeArcadeCrt();
    }

    return {};
}

std::string_view getName(CrtPreset preset) noexcept
{
    switch (preset)
    {
        case CrtPreset::off:
            break;
        case CrtPreset::cleanScanlines:
            return "Clean scanlines";
        case CrtPreset::arcadeCrt:
            return "Arcade CRT";
    }

    return "Off";
}

CrtPreset getNextPreset(CrtPreset preset) noexcept
{
    switch (preset)
    {
        case CrtPreset::off:
            return CrtPreset::cleanScanlines;
        case CrtPreset::cleanScanlines:
            return CrtPreset::arcadeCrt;
        case CrtPreset::arcadeCrt:
            break;
    }

    return CrtPreset::off;
}

std::optional<CrtPreset> parseCrtPreset(std::string_view name)
{
    using eacp::Strings::equalsCaseInsensitive;

    if (equalsCaseInsensitive(name, "off"))
        return CrtPreset::off;

    if (equalsCaseInsensitive(name, "clean"))
        return CrtPreset::cleanScanlines;

    if (equalsCaseInsensitive(name, "arcade"))
        return CrtPreset::arcadeCrt;

    return std::nullopt;
}
} // namespace Emulate
