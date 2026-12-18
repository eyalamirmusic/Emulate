#pragma once

#include "Common.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

namespace Z80Testing
{
// Just enough CP/M to run the classic Z80 test programs: the program loads at
// 0100h, a CALL 5 is the BDOS (console output functions 2 and 9 only), the
// word at 0006h gives the top of memory for the stack, and a jump to 0 ends
// the run.
struct CpmRun
{
    std::string output;
    bool finished = false;
    std::uint64_t cycles = 0;
};

inline std::optional<std::vector<std::uint8_t>>
    readTestProgram(std::string_view name)
{
    auto path = std::filesystem::path {EMULATE_Z80_TEST_PROGRAMS} / name;
    auto file = std::ifstream {path, std::ios::binary};

    if (!file)
        return std::nullopt;

    return std::vector<std::uint8_t> {std::istreambuf_iterator<char> {file},
                                      std::istreambuf_iterator<char> {}};
}

class CpmMachine
{
public:
    explicit CpmMachine(const std::vector<std::uint8_t>& program)
    {
        for (auto offset = std::size_t {0}; offset < program.size(); ++offset)
            bus.memory[programStart + offset] = program[offset];

        bus.memory[warmBoot] = 0x76;
        bus.memory[bdosEntry] = 0xC9;
        bus.memory[bdosEntry + 1] = 0x00;
        bus.memory[bdosEntry + 2] = 0xFE;

        cpu.registers.pc = programStart;
        cpu.registers.sp = 0xFE00;
    }

    CpmRun run(std::uint64_t cycleLimit, bool echo)
    {
        auto result = CpmRun {};

        while (result.cycles < cycleLimit)
        {
            if (cpu.registers.pc == warmBoot)
            {
                result.finished = true;
                break;
            }

            if (cpu.registers.pc == bdosEntry)
                callBdos(result.output, echo);

            result.cycles += static_cast<std::uint64_t>(cpu.step());
        }

        return result;
    }

private:
    static constexpr std::uint16_t warmBoot = 0x0000;
    static constexpr std::uint16_t bdosEntry = 0x0005;
    static constexpr std::uint16_t programStart = 0x0100;

    void callBdos(std::string& output, bool echo)
    {
        auto print = [&](char character)
        {
            output += character;

            if (echo)
                std::fputc(character, stdout);
        };

        switch (cpu.registers.c)
        {
            case 2:
                print(static_cast<char>(cpu.registers.e));
                break;
            case 9:
                for (auto address = cpu.registers.de(); bus.memory[address] != '$';
                     ++address)
                    print(static_cast<char>(bus.memory[address]));
                break;
            default:
                break;
        }

        if (echo)
            std::fflush(stdout);
    }

    RamBus bus;
    TestCPU cpu {bus};
};

inline std::optional<CpmRun> runTestProgram(std::string_view name,
                                            std::uint64_t cycleLimit,
                                            bool echo = false)
{
    auto program = readTestProgram(name);

    if (!program)
    {
        std::printf("%.*s not downloaded, skipping\n",
                    static_cast<int>(name.size()),
                    name.data());
        return std::nullopt;
    }

    return CpmMachine {*program}.run(cycleLimit, echo);
}

inline bool contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

inline int countOccurrences(const std::string& text, std::string_view part)
{
    auto count = 0;

    for (auto at = text.find(part); at != std::string::npos;
         at = text.find(part, at + part.size()))
        ++count;

    return count;
}
} // namespace Z80Testing
