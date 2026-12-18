#pragma once

#include <Emulate/CPU/M6809/M6809.h>
#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace M6809Testing
{
using Emulate::CPU::M6809Flags::carry;
using Emulate::CPU::M6809Flags::entire;
using Emulate::CPU::M6809Flags::firqMask;
using Emulate::CPU::M6809Flags::halfCarry;
using Emulate::CPU::M6809Flags::irqMask;
using Emulate::CPU::M6809Flags::negative;
using Emulate::CPU::M6809Flags::overflow;
using Emulate::CPU::M6809Flags::zero;

struct RamBus
{
    std::uint8_t read8(std::uint16_t address) const { return memory[address]; }
    void write8(std::uint16_t address, std::uint8_t value)
    {
        memory[address] = value;
    }

    void load(std::uint16_t address, std::initializer_list<std::uint8_t> bytes)
    {
        for (auto byte: bytes)
            memory[address++] = byte;
    }

    void setVector(std::uint16_t vector, std::uint16_t target)
    {
        memory[vector] = static_cast<std::uint8_t>(target >> 8);
        memory[static_cast<std::uint16_t>(vector + 1)] =
            static_cast<std::uint8_t>(target);
    }

    std::uint16_t read16(std::uint16_t address) const
    {
        return static_cast<std::uint16_t>(
            (memory[address] << 8)
            | memory[static_cast<std::uint16_t>(address + 1)]);
    }

    std::array<std::uint8_t, 0x10000> memory {};
};

using TestCPU = Emulate::CPU::M6809<RamBus>;

constexpr std::uint16_t programStart = 0x1000;
constexpr std::uint16_t stackTop = 0x8000;

// A program at 0x1000 with S at 0x8000 (NMI armed), DP 0 and every interrupt
// unmasked, unless a test changes that.
struct Machine
{
    explicit Machine(std::initializer_list<std::uint8_t> program)
    {
        bus.load(programStart, program);
        cpu.registers.pc = programStart;
        cpu.registers.s = stackTop;
        cpu.registers.u = 0x7000;
        cpu.registers.cc = 0;
        cpu.registers.nmiArmed = true;
    }

    // The CPU holds a reference to the bus beside it.
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    int step() { return cpu.step(); }

    RamBus bus;
    TestCPU cpu {bus};
};

inline bool hasFlag(const TestCPU& cpu, std::uint8_t mask)
{
    return cpu.registers.flag(mask);
}

inline std::optional<std::vector<std::uint8_t>>
    readFile(const std::filesystem::path& path)
{
    auto file = std::ifstream {path, std::ios::binary};

    if (!file)
        return std::nullopt;

    return std::vector<std::uint8_t> {std::istreambuf_iterator<char> {file},
                                      std::istreambuf_iterator<char> {}};
}
} // namespace M6809Testing
