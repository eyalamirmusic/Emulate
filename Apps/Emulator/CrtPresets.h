#pragma once

#include <optional>
#include <string_view>

namespace Emulate
{
// How the screen is drawn. Off is the sharp picture: nearest filtering, fitted
// to the window. The others go through CrtShader.
enum class CrtPreset
{
    off,
    cleanScanlines,
    arcadeCrt
};

// The phosphor pattern a CRT preset lays over the picture, in display pixels.
enum class CrtMask
{
    none,
    apertureGrille, // red, green and blue stripes across the scanlines
    shadowMask // the same triads in staggered slots
};

// The look of one CRT preset. Beam widths are in source rows and the
// horizontal spread in source pixels, so a preset looks the same at any size.
struct CrtSettings
{
    // 0 draws the rows flat, 1 as fully separated beams.
    float scanlineStrength = 0.f;

    // The beam's Gaussian width in rows: dark pixels draw a thin beam, bright
    // ones a wide one, the way a real beam blooms with its current.
    float beamWidthDark = 0.3f;
    float beamWidthBright = 0.45f;

    // How far the beam smears along a row, in source pixels: small is sharp.
    float horizontalBlur = 0.3f;

    CrtMask mask = CrtMask::none;
    float maskStrength = 0.f;

    // How much of a wide blur of the picture glows on top of it.
    float bloom = 0.f;

    // Barrel distortion; 0 is a flat screen.
    float curvature = 0.f;

    // How far the corners darken, 0 to 1.
    float vignette = 0.f;

    // The picture is decoded with inputGamma, blended in linear light, and
    // encoded with outputGamma; a higher input gamma is a CRT's deeper blacks.
    float inputGamma = 2.2f;
    float outputGamma = 2.2f;

    // Linear gain before encoding, to win back what the mask and gaps take.
    float brightness = 1.f;
};

CrtSettings getCrtSettings(CrtPreset preset) noexcept;

std::string_view getName(CrtPreset preset) noexcept;

// Off, Clean scanlines, Arcade CRT, then Off again.
CrtPreset getNextPreset(CrtPreset preset) noexcept;

// The preset a short name (off, clean, arcade) stands for, case ignored.
std::optional<CrtPreset> parseCrtPreset(std::string_view name);
} // namespace Emulate
