#pragma once

#include <Emulate/CPU/M6502/M6502.h>
#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <vector>

namespace M6502Testing
{
using Emulate::CPU::M6502Registers;
namespace Flags = Emulate::CPU::M6502Flags;

struct BusAccess
{
    std::uint16_t address = 0;
    std::uint8_t value = 0;
    bool isWrite = false;

    bool operator==(const BusAccess&) const = default;
};

inline BusAccess readOf(std::uint16_t address, std::uint8_t value)
{
    return {address, value, false};
}

inline BusAccess writeOf(std::uint16_t address, std::uint8_t value)
{
    return {address, value, true};
}

// 64 KB of RAM that records every access when asked to, and can run a hook
// on each one (to raise an interrupt line mid-instruction).
struct RamBus
{
    std::uint8_t read8(std::uint16_t address)
    {
        auto value = memory[address];
        record({address, value, false});
        return value;
    }

    void write8(std::uint16_t address, std::uint8_t value)
    {
        memory[address] = value;
        record({address, value, true});
    }

    void record(const BusAccess& access)
    {
        if (logging)
            accesses.push_back(access);

        ++accessCount;

        if (onAccess)
            onAccess(accessCount);
    }

    void load(std::uint16_t address, std::initializer_list<std::uint8_t> bytes)
    {
        for (auto byte: bytes)
            memory[address++] = byte;
    }

    void setVector(std::uint16_t vector, std::uint16_t target)
    {
        memory[vector] = static_cast<std::uint8_t>(target);
        memory[static_cast<std::uint16_t>(vector + 1)] =
            static_cast<std::uint8_t>(target >> 8);
    }

    std::array<std::uint8_t, 0x10000> memory {};
    std::vector<BusAccess> accesses;
    bool logging = true;
    std::int64_t accessCount = 0;
    std::function<void(std::int64_t)> onAccess;
};

using TestCPU = Emulate::CPU::M6502<RamBus>;

// A CPU with a program at 0200 and PC there, S at FD, I clear.
struct Machine
{
    explicit Machine(std::initializer_list<std::uint8_t> program)
    {
        bus.load(programStart, program);
        cpu.registers.pc = programStart;
        cpu.registers.p = Flags::unused;
    }

    // Runs one step and returns the cycles it took, with the log cleared
    // first so it holds that step's accesses only.
    int step()
    {
        bus.accesses.clear();
        return cpu.step();
    }

    static constexpr std::uint16_t programStart = 0x0200;

    RamBus bus;
    TestCPU cpu {bus};
};

inline bool hasFlag(const TestCPU& cpu, std::uint8_t mask)
{
    return cpu.registers.flag(mask);
}
} // namespace M6502Testing
