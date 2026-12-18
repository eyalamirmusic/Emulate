#include "ScreenView.h"

namespace Emulate
{
using namespace eacp;

namespace
{
// The picture's quad, as two triangles over the unit square.
constexpr CrtVertex crtQuad[] = {
    {{0.f, 0.f}},
    {{1.f, 0.f}},
    {{1.f, 1.f}},
    {{0.f, 0.f}},
    {{1.f, 1.f}},
    {{0.f, 1.f}},
};

// The point of the picture (0 to 1) at the screen area's top-left, and how it
// moves as the area is crossed left to right and top to bottom: the inverse of
// the edges ScreenView::drawScreen hands drawTextureQuad.
struct PictureMapping
{
    Array<float, 2> origin;
    Array<float, 2> acrossX;
    Array<float, 2> acrossY;
};

PictureMapping getPictureMapping(Rotation rotation) noexcept
{
    switch (rotation)
    {
        case Rotation::none:
            break;
        case Rotation::clockwise90:
            return {{0.f, 1.f}, {0.f, -1.f}, {1.f, 0.f}};
        case Rotation::upsideDown:
            return {{1.f, 1.f}, {-1.f, 0.f}, {0.f, -1.f}};
        case Rotation::anticlockwise90:
            return {{1.f, 0.f}, {0.f, 1.f}, {-1.f, 0.f}};
    }

    return {{0.f, 0.f}, {1.f, 0.f}, {0.f, 1.f}};
}

bool isTurnedQuarter(Rotation rotation) noexcept
{
    return rotation == Rotation::clockwise90
           || rotation == Rotation::anticlockwise90;
}
} // namespace

ScreenView::ScreenView()
{
    setSampleCount(1);
    setContinuous(true);
}

void ScreenView::update(Threads::FrameTime time)
{
    onRefresh(time.time);

    if (auto* picture = takePicture())
        upload(*picture);
}

void ScreenView::upload(const Picture& picture)
{
    auto width = picture.getWidth();
    auto height = picture.getHeight();
    auto pixels = picture.getPixels();

    if (width <= 0 || height <= 0
        || pixels.size() < width * height * Picture::bytesPerPixel)
        return;

    if (!screen || screen->width() != width || screen->height() != height)
    {
        auto descriptor = GPU::TextureDescriptor {};
        descriptor.width = width;
        descriptor.height = height;
        descriptor.format = GPU::TextureFormat::RGBA8Unorm;

        screen.emplace(GPU::Device::shared().makeTexture(descriptor, pixels.data()));
        return;
    }

    screen->update(pixels.data());
}

void ScreenView::setRotation(Rotation rotationToUse)
{
    rotation = rotationToUse;
}

void ScreenView::setPreset(CrtPreset presetToUse)
{
    preset = presetToUse;
    settings = getCrtSettings(preset);
}

Graphics::Rect ScreenView::screenArea() const
{
    auto bounds = getLocalBounds();
    auto size = getRotatedSize(screen->width(), screen->height(), rotation);

    return Sprites::fitRect(
        bounds.w, bounds.h, size.width, size.height, Sprites::Fit::Contain);
}

void ScreenView::drawScreen()
{
    auto area = screenArea();
    auto left = area.x;
    auto top = area.y;
    auto right = area.x + area.w;
    auto bottom = area.y + area.h;

    // Where the picture's top-left lands, and where its rows (+u) and columns
    // (+v) run on screen: the GPU form of the core's rotatePicture(), with its
    // convention (clockwise90 puts the top-left at the top right,
    // anticlockwise90 at the bottom left).
    switch (rotation)
    {
        case Rotation::none:
            sprites.drawTextureQuad(
                *screen, {left, top}, {area.w, 0.f}, {0.f, area.h});
            break;
        case Rotation::clockwise90:
            sprites.drawTextureQuad(
                *screen, {right, top}, {0.f, area.h}, {-area.w, 0.f});
            break;
        case Rotation::upsideDown:
            sprites.drawTextureQuad(
                *screen, {right, bottom}, {-area.w, 0.f}, {0.f, -area.h});
            break;
        case Rotation::anticlockwise90:
            sprites.drawTextureQuad(
                *screen, {left, bottom}, {0.f, -area.h}, {area.w, 0.f});
            break;
    }
}

CrtShader& ScreenView::getCrtShader()
{
    if (!crt)
    {
        crt.emplace();
        crt->setVertices(crtQuad);
        crt->prepare(sampleCount());
    }

    return *crt;
}

void ScreenView::drawCrt(GPU::RenderPass& pass, const GPU::Frame& frame)
{
    auto& shader = getCrtShader();

    auto area = screenArea();
    auto logicalSize = frame.logicalSize();
    auto pixelSize = frame.pixelSize();
    auto scaleX = pixelSize.x / logicalSize.x;
    auto scaleY = pixelSize.y / logicalSize.y;
    auto areaWidth = area.w * scaleX;
    auto areaHeight = area.h * scaleY;

    auto sourceWidth = static_cast<float>(screen->width());
    auto sourceHeight = static_cast<float>(screen->height());
    auto isTurned = isTurnedQuarter(rotation);
    auto mapping = getPictureMapping(rotation);

    shader.viewSize = Array {logicalSize.x, logicalSize.y};
    shader.areaOrigin = Array {area.x, area.y};
    shader.areaSize = Array {area.w, area.h};
    shader.areaPixels = Array {areaWidth, areaHeight};
    shader.sourceSize = Array {sourceWidth, sourceHeight};
    shader.uvOrigin = mapping.origin;
    shader.uvAcrossX = mapping.acrossX;
    shader.uvAcrossY = mapping.acrossY;
    shader.pixelsPerRow = (isTurned ? areaWidth : areaHeight) / sourceHeight;
    shader.isTurned = isTurned ? 1.f : 0.f;

    shader.scanlineStrength = settings.scanlineStrength;
    shader.beamWidthDark = settings.beamWidthDark;
    shader.beamWidthBright = settings.beamWidthBright;
    shader.horizontalBlur = settings.horizontalBlur;
    shader.maskType = static_cast<float>(settings.mask);
    shader.maskStrength = settings.maskStrength;
    shader.bloom = settings.bloom;
    shader.curvature = settings.curvature;
    shader.vignette = settings.vignette;
    shader.inputGamma = settings.inputGamma;
    shader.outputGamma = settings.outputGamma;
    shader.brightness = settings.brightness;

    shader.picture = *screen;
    shader.glowPicture = *screen;

    pass.draw(shader);
}

void ScreenView::render(GPU::Frame& frame)
{
    sprites.ensure(frame.logicalSize(), sampleCount());

    auto pass = frame.beginPass({Graphics::Color::black()});

    if (!screen)
        return;

    if (preset != CrtPreset::off)
    {
        drawCrt(pass, frame);
        return;
    }

    sprites.begin(pass);
    drawScreen();
}
} // namespace Emulate
