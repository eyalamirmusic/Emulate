#pragma once

#include <Emulate/CPU/Z80/Z80.h>
#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace Z80Testing
{
struct PortWrite
{
    std::uint16_t port = 0;
    std::uint8_t value = 0;

    bool operator==(const PortWrite&) const = default;
};

struct RamBus
{
    std::uint8_t read8(std::uint16_t address) const { return memory[address]; }
    void write8(std::uint16_t address, std::uint8_t value)
    {
        memory[address] = value;
    }

    std::uint8_t in(std::uint16_t port)
    {
        inputPorts.push_back(port);
        return inputs[port & 0xFF];
    }

    void out(std::uint16_t port, std::uint8_t value)
    {
        outputs.push_back({port, value});
    }

    void load(std::uint16_t address, std::initializer_list<std::uint8_t> bytes)
    {
        for (auto byte: bytes)
            memory[address++] = byte;
    }

    std::array<std::uint8_t, 0x10000> memory {};
    std::array<std::uint8_t, 0x100> inputs {};
    std::vector<std::uint16_t> inputPorts;
    std::vector<PortWrite> outputs;
};

using TestCPU = Emulate::CPU::Z80<RamBus>;

struct Machine
{
    explicit Machine(std::initializer_list<std::uint8_t> program)
    {
        bus.load(0, program);
        cpu.registers.sp = 0xF000;
        cpu.registers.f = 0;
        cpu.registers.a = 0;
    }

    RamBus bus;
    TestCPU cpu {bus};
};

inline bool hasFlag(const TestCPU& cpu, std::uint8_t mask)
{
    return cpu.registers.flag(mask);
}
} // namespace Z80Testing
