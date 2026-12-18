// Klaus Dormann's 6502 test programs (GNU GPL v3, downloaded at configure
// time, never redistributed): the functional test of every documented
// instruction and addressing mode, and the decimal test of ADC and SBC in
// decimal mode, all flags included, over every operand pair and carry.
// Each skips when its binary could not be fetched.

#include "Common.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>

namespace M6502DormannTests
{
using namespace nano;
using namespace M6502Testing;

namespace
{
std::optional<std::vector<std::uint8_t>> loadProgram(std::string_view name)
{
    auto path = std::filesystem::path(EMULATE_M6502_TEST_PROGRAMS) / name;
    auto file = std::ifstream(path, std::ios::binary);

    if (!file)
    {
        std::cout << "  skipped: " << path.string() << " is missing\n";
        return std::nullopt;
    }

    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file), {});
}

struct ProgramRun
{
    std::uint16_t stoppedAt = 0;
    std::int64_t cycles = 0;
};

// Runs from `start` until the CPU stops at `endAddress` or traps (an
// instruction that jumps to itself), or the cycle limit runs out.
ProgramRun runProgram(RamBus& bus,
                      std::uint16_t start,
                      std::uint16_t endAddress,
                      std::int64_t cycleLimit)
{
    bus.logging = false;

    auto cpu = TestCPU {bus};
    cpu.registers.pc = start;

    auto run = ProgramRun {};

    while (run.cycles < cycleLimit && cpu.registers.pc != endAddress)
    {
        auto before = cpu.registers.pc;
        run.cycles += cpu.step();

        if (cpu.registers.pc == before)
            break;
    }

    run.stoppedAt = cpu.registers.pc;
    return run;
}
} // namespace

auto tFunctional = test("M6502Dormann/6502_functional_test passes") = []
{
    auto program = loadProgram("6502_functional_test.bin");

    if (!program)
        return;

    check(program->size() == 0x10000);

    auto bus = RamBus {};
    std::copy(program->begin(), program->end(), bus.memory.begin());

    // The published binary starts at 0400 and loops at 3469 on success;
    // every failure is a branch or jump to itself somewhere else.
    constexpr auto successTrap = std::uint16_t {0x3469};
    auto run = runProgram(bus, 0x0400, successTrap, 200'000'000);

    std::cout << "  stopped at " << std::hex << run.stoppedAt << std::dec
              << " after " << run.cycles << " cycles\n";
    check(run.stoppedAt == successTrap);
};

auto tDecimal = test("M6502Dormann/6502_decimal_test passes") = []
{
    auto program = loadProgram("6502_decimal_test.bin");

    if (!program)
        return;

    // Assembled at 0200 with every flag checked; it ends at 024B with the
    // result in ERROR (000B), 0 for a pass.
    constexpr auto loadAddress = std::uint16_t {0x0200};
    constexpr auto done = std::uint16_t {0x024B};
    constexpr auto errorFlag = std::uint16_t {0x000B};

    auto bus = RamBus {};
    std::copy(program->begin(), program->end(), bus.memory.begin() + loadAddress);

    auto run = runProgram(bus, loadAddress, done, 500'000'000);

    std::cout << "  stopped at " << std::hex << run.stoppedAt << std::dec
              << " after " << run.cycles << " cycles\n";
    check(run.stoppedAt == done);
    check(bus.memory[errorFlag] == 0);
};
} // namespace M6502DormannTests
