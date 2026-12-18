#include "CrtShader.h"

#include <cmath>
#include <numbers>

namespace Emulate
{
using namespace eacp::GPU;

namespace
{
constexpr float sqrtTwo = std::numbers::sqrt2_v<float>;
constexpr float twoPi = 2.f * std::numbers::pi_v<float>;

Float3 splat(const Float& value)
{
    return float3(value, value, value);
}

// The glow's taps, in source pixels: an inner ring and a wider one turned
// half a step from it, the inner one weighted more.
constexpr int glowTapsPerRing = 6;
constexpr float innerGlowRadius = 1.25f;
constexpr float outerGlowRadius = 2.75f;
constexpr float innerGlowWeight = 0.6f;
} // namespace

CrtShader::CrtShader()
{
    picture.sampling.filter = TextureFilter::Nearest;
    picture.sampling.addressMode = TextureAddressMode::Clamp;
    glowPicture.sampling.filter = TextureFilter::Linear;
    glowPicture.sampling.addressMode = TextureAddressMode::Clamp;
    compile();
}

void CrtShader::define()
{
    auto corner = vertexInput(&CrtVertex::corner);

    auto position = areaOrigin + corner * areaSize;
    auto ndcX = position.x() / viewSize.x() * 2.f - 1.f;
    auto ndcY = 1.f - position.y() / viewSize.y() * 2.f;
    setPosition(float4(ndcX, ndcY, 0.f, 1.f));

    // The screen area from -1 to 1, bent outward into a barrel: the edges'
    // middles stay put and the corners fall off the picture.
    auto centred = varying(corner) * 2.f - 1.f;
    auto across = centred.yx() * centred.yx();
    auto bent = centred * (across * curvature + 1.f);
    auto screen = bent * 0.5f + 0.5f;

    // 1 inside the bent picture, 0 outside, blended over one display pixel.
    auto inside = min(min(screen.x(), 1.f - screen.x()) * areaPixels.x(),
                      min(screen.y(), 1.f - screen.y()) * areaPixels.y());
    auto edge = clamp(inside + 0.5f, 0.f, 1.f);

    auto uv = uvOrigin + screen.x() * uvAcrossX + screen.y() * uvAcrossY;

    // Positions in the picture's pixel grid, measured from texel centres.
    auto point = uv * sourceSize - 0.5f;
    auto row = floor(point.y());
    auto rowOffset = point.y() - row;
    auto column = floor(point.x());
    auto columnOffset = point.x() - column;

    auto gamma = splat(inputGamma);
    auto toLinear = [&](const Float4& colour)
    { return pow(max(colour.xyz(), 0.f), gamma); };

    // One row as the beam draws it: four texels around the point, each
    // weighted by a Gaussian of its distance along the row.
    auto spread = 2.f * horizontalBlur * horizontalBlur;

    auto drawRow = [&](const Float& rowIndex)
    {
        auto sum = splat(constant(0.f));
        auto total = constant(0.f);

        for (auto tap = -1; tap <= 2; ++tap)
        {
            auto distance = columnOffset - static_cast<float>(tap);
            auto weight = exp(-(distance * distance) / spread);
            auto texel =
                float2(column + (static_cast<float>(tap) + 0.5f), rowIndex + 0.5f);

            sum = sum + toLinear(sample(picture, texel / sourceSize)) * weight;
            total = total + weight;
        }

        return sum / total;
    };

    auto upper = drawRow(row);
    auto lower = drawRow(row + 1.f);

    // A beam's brightness averaged over this display pixel's height: the
    // Gaussian's integral across the pixel, through erf, over the pixel's
    // height in rows. Whatever the scale, a flat field sums to its own colour
    // across the rows, so the scanlines only move light, never lose it.
    auto halfPixel = 0.5f / pixelsPerRow;

    auto beam = [&](const Float3& colour, const Float& distance)
    {
        auto width =
            splat(beamWidthDark) + sqrt(colour) * (beamWidthBright - beamWidthDark);
        auto scale = width * sqrtTwo;
        auto above = erf(splat(distance + halfPixel) / scale);
        auto below = erf(splat(distance - halfPixel) / scale);
        return (above - below) * (0.5f / (2.f * halfPixel));
    };

    auto beams =
        upper * beam(upper, rowOffset) + lower * beam(lower, 1.f - rowOffset);
    auto flat = select(rowOffset < 0.5f, upper, lower);

    // Below about two display pixels a row has no room for a gap, so the
    // lines fade out rather than beat against the pixel grid.
    auto lineAmount = scanlineStrength * smoothstep(1.5f, 3.f, pixelsPerRow);
    auto colour = flat + (beams - flat) * lineAmount;

    // The glow: a wide, soft average of the picture around the point.
    auto glow = splat(constant(0.f));

    auto offset = [&](float angle, float radius)
    {
        return float2(constant(std::cos(angle) * radius),
                      constant(std::sin(angle) * radius));
    };

    for (auto tap = 0; tap < glowTapsPerRing; ++tap)
    {
        auto angle = twoPi * static_cast<float>(tap) / glowTapsPerRing;
        auto turned = angle + twoPi * 0.5f / glowTapsPerRing;
        auto inner = offset(angle, innerGlowRadius);
        auto outer = offset(turned, outerGlowRadius);
        auto innerTap = toLinear(sample(glowPicture, uv + inner / sourceSize));
        auto outerTap = toLinear(sample(glowPicture, uv + outer / sourceSize));

        glow = glow + innerTap * (innerGlowWeight / glowTapsPerRing)
               + outerTap * ((1.f - innerGlowWeight) / glowTapsPerRing);
    }

    colour = colour + glow * bloom;

    // The phosphor mask, in display pixels, across the scanlines: stripes of
    // red, green and blue, and for the shadow mask the same triads cut into
    // slots, neighbouring columns of slots staggered by half a slot.
    auto fragment = fragmentCoordinate();
    auto maskPoint = mix(fragment.xy(), fragment.yx(), isTurned);
    auto phase = mod(floor(maskPoint.x()), 3.f);
    auto stripe = float3(1.f - step(0.5f, phase),
                         step(0.5f, phase) - step(1.5f, phase),
                         step(1.5f, phase));
    auto grille = splat(1.f - maskStrength) + stripe * maskStrength;

    auto triad = floor(maskPoint.x() / 3.f);
    auto slotRow = floor(maskPoint.y()) + mod(triad, 2.f) * 2.f;
    auto isGap = 1.f - step(0.5f, mod(slotRow, 4.f));
    auto slots = grille * (1.f - isGap * maskStrength);

    auto isGrille = step(0.5f, maskType) - step(1.5f, maskType);
    auto isSlots = step(1.5f, maskType);
    auto mask =
        splat(1.f - isGrille - isSlots) + grille * isGrille + slots * isSlots;

    // Darker toward the corners, by the square of the distance squared.
    auto distanceSquared = dot(bent, bent) * 0.5f;
    auto shade = max(1.f - vignette * distanceSquared * distanceSquared, 0.f);

    auto light = colour * mask * (shade * brightness * edge);
    auto encoded = pow(clamp(light, 0.f, 1.f), splat(1.f / outputGamma));

    setFragment(float4(encoded, 1.f));
}
} // namespace Emulate
