#pragma once

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>

namespace Emulate
{
struct Rgba
{
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;

    bool operator==(const Rgba&) const noexcept = default;
};

// One finished picture: RGBA8, four bytes a pixel in R, G, B, A order, rows top
// to bottom with no padding, so a frontend uploads getPixels() as it is. Sized
// to the machine's visible area, unrotated; MachineInfo says how the monitor
// was mounted.
class Picture
{
public:
    static constexpr int bytesPerPixel = 4;

    Picture() = default;
    Picture(int width, int height);

    void setSize(int newWidth, int newHeight);

    int getWidth() const noexcept { return width; }
    int getHeight() const noexcept { return height; }
    int getRowBytes() const noexcept { return width * bytesPerPixel; }

    eacp::Span<std::uint8_t> getPixels() noexcept { return pixels; }
    eacp::Span<const std::uint8_t> getPixels() const noexcept { return pixels; }

    std::uint8_t* getRow(int y) noexcept
    {
        return pixels.data() + y * getRowBytes();
    }

    void setPixel(int x, int y, Rgba colour) noexcept;
    Rgba getPixel(int x, int y) const noexcept;
    void fill(Rgba colour) noexcept;

    // FNV-1a over the pixel bytes: the same on every platform, for the
    // headless runner's regression hashes.
    std::uint64_t hash() const noexcept;

private:
    eacp::Vector<std::uint8_t> pixels;
    int width = 0;
    int height = 0;
};

} // namespace Emulate
