// Tom Harte's SingleStepTests for the 6502 (MIT licence, downloaded at test
// time, never redistributed): per opcode, 10,000 random single instructions
// with the full state before and after and every cycle's bus access. Each
// one must match exactly: registers, memory and the sequence of reads and
// writes, dummy accesses included.
//
// The build defines which opcodes this executable runs (a subset for the
// default run, all 256 for the slow one) and the case group name. A file
// that could not be fetched skips.

#include "Common.h"

#include <Miro/Json.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>

namespace M6502SingleStepTests
{
using namespace nano;
using namespace M6502Testing;
using Miro::Json::Value;

namespace
{
constexpr auto maxReportedFailures = 5;

int toInt(const Value& value)
{
    return static_cast<int>(value.asInteger());
}

void loadState(TestCPU& cpu, RamBus& bus, const Value& state)
{
    cpu.registers = M6502Registers {};
    cpu.registers.pc = static_cast<std::uint16_t>(toInt(state["pc"]));
    cpu.registers.s = static_cast<std::uint8_t>(toInt(state["s"]));
    cpu.registers.a = static_cast<std::uint8_t>(toInt(state["a"]));
    cpu.registers.x = static_cast<std::uint8_t>(toInt(state["x"]));
    cpu.registers.y = static_cast<std::uint8_t>(toInt(state["y"]));
    cpu.registers.p = static_cast<std::uint8_t>(toInt(state["p"]));

    for (auto& entry: state["ram"].asArray())
        bus.memory[static_cast<std::uint16_t>(toInt(entry[0]))] =
            static_cast<std::uint8_t>(toInt(entry[1]));
}

// Describes every difference from the expected result; empty on a match.
std::string compare(const TestCPU& cpu, const RamBus& bus, const Value& scenario)
{
    auto out = std::ostringstream {};
    auto& expected = scenario["final"];
    auto& registers = cpu.registers;

    auto checkRegister = [&](const char* name, int actual)
    {
        auto wanted = toInt(expected[name]);

        if (actual != wanted)
            out << ' ' << name << '=' << actual << " (want " << wanted << ')';
    };

    checkRegister("pc", registers.pc);
    checkRegister("s", registers.s);
    checkRegister("a", registers.a);
    checkRegister("x", registers.x);
    checkRegister("y", registers.y);
    checkRegister("p", registers.p);

    for (auto& entry: expected["ram"].asArray())
    {
        auto address = toInt(entry[0]);
        auto wanted = toInt(entry[1]);
        auto actual =
            static_cast<int>(bus.memory[static_cast<std::uint16_t>(address)]);

        if (actual != wanted)
            out << " ram[" << address << "]=" << actual << " (want " << wanted
                << ')';
    }

    auto& cycles = scenario["cycles"].asArray();
    auto wantedCount = static_cast<std::size_t>(cycles.size());

    if (wantedCount != bus.accesses.size())
        out << " cycles=" << bus.accesses.size() << " (want " << wantedCount << ')';

    auto count = std::min(wantedCount, bus.accesses.size());

    for (auto i = std::size_t {0}; i < count; ++i)
    {
        auto& cycle = scenario["cycles"][i];
        auto& access = bus.accesses[i];
        auto wanted = BusAccess {static_cast<std::uint16_t>(toInt(cycle[0])),
                                 static_cast<std::uint8_t>(toInt(cycle[1])),
                                 cycle[2].asString() == "write"};

        if (!(access == wanted))
        {
            out << " cycle " << i + 1 << ": " << (access.isWrite ? 'W' : 'R') << ' '
                << access.address << '=' << int(access.value) << " (want "
                << (wanted.isWrite ? 'W' : 'R') << ' ' << wanted.address << '='
                << int(wanted.value) << ')';
            break;
        }
    }

    return out.str();
}

void runOpcode(const std::string& opcode)
{
    auto path =
        std::filesystem::path(EMULATE_M6502_SINGLE_STEP_TESTS) / (opcode + ".json");
    auto file = std::ifstream(path, std::ios::binary);

    if (!file)
    {
        std::cout << "  skipped: " << path.string() << " is missing\n";
        return;
    }

    auto text = std::string(std::istreambuf_iterator<char>(file), {});
    auto scenarios = Miro::Json::parse(text);

    auto bus = RamBus {};
    auto cpu = TestCPU {bus};
    auto failures = 0;
    auto total = 0;

    for (auto& scenario: scenarios.asArray())
    {
        ++total;
        loadState(cpu, bus, scenario["initial"]);
        bus.accesses.clear();

        auto expectedCycles =
            static_cast<std::size_t>(scenario["cycles"].asArray().size());
        cpu.step();

        // A JAM opcode keeps the CPU on the bus after it locks up.
        while (cpu.isJammed() && bus.accesses.size() < expectedCycles)
            cpu.step();

        auto differences = compare(cpu, bus, scenario);

        if (differences.empty())
            continue;

        if (++failures <= maxReportedFailures)
            std::cout << "  " << scenario["name"].asString() << ':' << differences
                      << '\n';
    }

    std::cout << "  " << opcode << ": " << total - failures << '/' << total
              << " passed\n";
    check(total > 0);
    check(failures == 0);
}

std::vector<std::string> opcodesToRun()
{
    auto list = std::string(EMULATE_M6502_SINGLE_STEP_OPCODES);
    auto opcodes = std::vector<std::string>();

    if (list == "all")
    {
        constexpr auto digits = "0123456789abcdef";

        for (auto i = 0; i < 256; ++i)
            opcodes.push_back({digits[i >> 4], digits[i & 15]});

        return opcodes;
    }

    auto stream = std::istringstream(list);

    for (auto opcode = std::string(); stream >> opcode;)
        opcodes.push_back(opcode);

    return opcodes;
}
} // namespace

// One case per opcode file.
auto tRegistered = []
{
    for (auto& opcode: opcodesToRun())
    {
        auto name = std::string(EMULATE_M6502_SINGLE_STEP_GROUP) + "/" + opcode;
        test(name, [opcode] { runOpcode(opcode); });
    }

    return true;
}();
} // namespace M6502SingleStepTests
