#pragma once

#include <Emulate/CPU/M68000/M68000.h>
#include <NanoTest/NanoTest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <vector>

namespace M68000Testing
{
using Emulate::CPU::M68000Fault;
using Emulate::CPU::M68000Flags::carry;
using Emulate::CPU::M68000Flags::extend;
using Emulate::CPU::M68000Flags::negative;
using Emulate::CPU::M68000Flags::overflow;
using Emulate::CPU::M68000Flags::supervisor;
using Emulate::CPU::M68000Flags::zero;

// The whole 24-bit space as flat, big-endian RAM. It remembers what was
// written so a test that reuses it can clear just those bytes.
struct FlatBus
{
    std::uint8_t read8(std::uint32_t address) const { return memory[address]; }

    std::uint16_t read16(std::uint32_t address) const
    {
        return static_cast<std::uint16_t>((memory[address] << 8)
                                          | memory[address + 1]);
    }

    void write8(std::uint32_t address, std::uint8_t value)
    {
        memory[address] = value;
        written.push_back(address);
    }

    void write16(std::uint32_t address, std::uint16_t value)
    {
        write8(address, static_cast<std::uint8_t>(value >> 8));
        write8(address + 1, static_cast<std::uint8_t>(value));
    }

    void load(std::uint32_t address, std::initializer_list<std::uint16_t> words)
    {
        for (auto word: words)
        {
            write16(address, word);
            address += 2;
        }
    }

    void writeLong(std::uint32_t address, std::uint32_t value)
    {
        write16(address, static_cast<std::uint16_t>(value >> 16));
        write16(address + 2, static_cast<std::uint16_t>(value));
    }

    std::uint16_t word(std::uint32_t address) const { return read16(address); }

    std::uint32_t longWord(std::uint32_t address) const
    {
        return (static_cast<std::uint32_t>(read16(address)) << 16)
               | read16(address + 2);
    }

    void clearWritten()
    {
        for (auto address: written)
            memory[address] = 0;

        written.clear();
    }

    std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x1000000);
    std::vector<std::uint32_t> written;
};

using TestCPU = Emulate::CPU::M68000<FlatBus>;

constexpr std::uint32_t programStart = 0x1000;
constexpr std::uint32_t stackTop = 0x8000;

// A program at 0x1000, in supervisor mode with SSP at 0x8000 and USP at
// 0x7000, and the condition codes clear.
struct Machine
{
    explicit Machine(std::initializer_list<std::uint16_t> program)
    {
        bus.load(programStart, program);
        cpu.registers.pc = programStart;
        cpu.registers.sr = supervisor;
        cpu.registers.a[7] = stackTop;
        cpu.registers.otherStackPointer = 0x7000;
    }

    // The CPU holds a reference to the bus beside it.
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    int step() { return cpu.step(); }

    FlatBus bus;
    TestCPU cpu {bus};
};

inline bool hasFlag(const TestCPU& cpu, std::uint16_t mask)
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
} // namespace M68000Testing
