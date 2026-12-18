#pragma once

#include <eacp/GPU/GPU.h>

// The CRT pass, in a header of its own so CrtShaderSet.cpp can hand its graph
// to the build-time compiler while ScreenView draws with it. It depends on
// nothing but eacp-gpu, since the shader tool links nothing else.

namespace Emulate
{
// One corner of the picture's quad, 0 to 1 on each axis.
struct CrtVertex
{
    float corner[2];
};

// Draws the machine's picture into its area of the window as a CRT would show
// it, in one pass at display resolution. Everything is done in the source's
// own pixel grid: each display pixel finds the point of the picture under it,
// spreads the two nearest rows into Gaussian beams (thin when dark, wide when
// bright), each beam a Gaussian blend of four pixels along its row, and
// averages the beams over the display pixel's own height so the scanlines
// neither alias nor vanish at a non-integer scale. Then a wide blur of the
// picture glows on top, a phosphor mask is laid over it in display pixels, and
// the result is darkened toward the corners. All blending is in linear light.
//
// The picture is drawn turned the way the monitor was mounted (uvOrigin and
// the two uvAcross vectors map the screen area onto the picture), so a vertical
// game's scanlines run along its own raster, and the mask turns with them.
struct CrtShader final : eacp::GPU::ShaderProgram
{
    CrtShader();

    void define() override;

    // Where the picture goes, in the view's logical units, and its size in
    // display pixels.
    eacp::GPU::Uniform<eacp::GPU::Float2> viewSize;
    eacp::GPU::Uniform<eacp::GPU::Float2> areaOrigin;
    eacp::GPU::Uniform<eacp::GPU::Float2> areaSize;
    eacp::GPU::Uniform<eacp::GPU::Float2> areaPixels;

    // The picture in its own pixels, and the point of it (0 to 1) at the
    // area's top-left, then where it moves as the area is crossed left to
    // right and top to bottom.
    eacp::GPU::Uniform<eacp::GPU::Float2> sourceSize;
    eacp::GPU::Uniform<eacp::GPU::Float2> uvOrigin;
    eacp::GPU::Uniform<eacp::GPU::Float2> uvAcrossX;
    eacp::GPU::Uniform<eacp::GPU::Float2> uvAcrossY;

    // Display pixels per source row, and 1 when the rows run up the screen
    // rather than across it (the mask turns with them).
    eacp::GPU::Uniform<eacp::GPU::Float> pixelsPerRow;
    eacp::GPU::Uniform<eacp::GPU::Float> isTurned;

    // CrtSettings, field for field; maskType is CrtMask as a number.
    eacp::GPU::Uniform<eacp::GPU::Float> scanlineStrength;
    eacp::GPU::Uniform<eacp::GPU::Float> beamWidthDark;
    eacp::GPU::Uniform<eacp::GPU::Float> beamWidthBright;
    eacp::GPU::Uniform<eacp::GPU::Float> horizontalBlur;
    eacp::GPU::Uniform<eacp::GPU::Float> maskType;
    eacp::GPU::Uniform<eacp::GPU::Float> maskStrength;
    eacp::GPU::Uniform<eacp::GPU::Float> bloom;
    eacp::GPU::Uniform<eacp::GPU::Float> curvature;
    eacp::GPU::Uniform<eacp::GPU::Float> vignette;
    eacp::GPU::Uniform<eacp::GPU::Float> inputGamma;
    eacp::GPU::Uniform<eacp::GPU::Float> outputGamma;
    eacp::GPU::Uniform<eacp::GPU::Float> brightness;

    // The same picture twice: read texel by texel for the beams, and through
    // a linear filter for the glow.
    eacp::GPU::Uniform<eacp::GPU::Texture2D> picture;
    eacp::GPU::Uniform<eacp::GPU::Texture2D> glowPicture;

    EACP_SHADER(viewSize,
                areaOrigin,
                areaSize,
                areaPixels,
                sourceSize,
                uvOrigin,
                uvAcrossX,
                uvAcrossY,
                pixelsPerRow,
                isTurned,
                scanlineStrength,
                beamWidthDark,
                beamWidthBright,
                horizontalBlur,
                maskType,
                maskStrength,
                bloom,
                curvature,
                vignette,
                inputGamma,
                outputGamma,
                brightness,
                picture,
                glowPicture)
};
} // namespace Emulate
