#pragma once

// A small whole machine for the save state and rewind suites: a timer that
// stirs RAM with a pseudo-random sequence kept in the RAM itself, so every
// frame differs and the whole state is in one device. Optional `extraRam`
// makes the state larger.

#include <Emulate/Emulate.h>

#include <cstdint>
#include <string>

namespace EmulateTestSupport
{
class CounterMachine : public Emulate::Machine
{
public:
    explicit CounterMachine(std::string name = "counter", int extraRam = 0)
        : Machine(makeInfo(std::move(name)))
        , ram("ram", 256 + extraRam)
    {
        addDevice(ram);
        stir.startPeriodic(Emulate::Time::fromMicroseconds(100),
                           Emulate::Time::fromMicroseconds(100));
    }

    Emulate::Ram ram;
    Emulate::Timer stir {getScheduler(), "stir", [this] { step(); }};

    static Emulate::MachineInfo makeInfo(std::string name)
    {
        auto info = Emulate::MachineInfo {};
        info.name = std::move(name);
        info.width = 16;
        info.height = 16;
        info.sampleRate = 48'000;
        return info;
    }

protected:
    void renderPicture(Emulate::Picture& picture) override
    {
        for (auto y = 0; y < 16; ++y)
            for (auto x = 0; x < 16; ++x)
            {
                auto value = ram[y * 16 + x];
                picture.setPixel(x, y, Emulate::Rgba {value, value, value});
            }
    }

private:
    void step()
    {
        auto seed = static_cast<std::uint32_t>(ram[0] | ram[1] << 8 | ram[2] << 16
                                               | ram[3] << 24);
        seed = seed * 1'103'515'245u + 12'345u;

        for (auto i = 0; i < 4; ++i)
            ram[i] = static_cast<std::uint8_t>(seed >> (8 * i));

        auto index = 4 + static_cast<int>((seed >> 16) % (ram.size() - 4));
        ram[index] = static_cast<std::uint8_t>(ram[index] + (seed >> 24));
    }
};

} // namespace EmulateTestSupport
