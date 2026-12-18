// Self-checking 6809 programs (see DownloadTestPrograms.cmake), run on the
// core with the small test device they expect at FF00-FF0F: interrupt lines
// the program drives itself (now, or after a delay in cycles), a cycle
// counter it latches around the code it times, a console and an exit port. A
// failing check branches to itself, so a program that stops moving has
// failed, and its test number is at 0100.

#include "Common.h"

#include <cstdio>
#include <functional>
#include <string>
#include <string_view>

namespace M6809ProgramTests
{
using namespace nano;
using namespace M6809Testing;

class DeviceBus
{
public:
    static constexpr std::uint16_t deviceBase = 0xFF00;
    static constexpr std::uint16_t testCase = 0x0100;
    static constexpr std::uint16_t testStep = 0x0101;

    std::uint8_t read8(std::uint16_t address)
    {
        if ((address & 0xFFF0) != deviceBase)
            return memory[address];

        auto elapsed = static_cast<std::uint16_t>(endMark - startMark);

        switch (address & 0x0F)
        {
            case 0x0:
                return lines;
            case 0x1:
                return delayedLines;
            case 0x6:
                return static_cast<std::uint8_t>(elapsed >> 8);
            case 0x7:
                return static_cast<std::uint8_t>(elapsed);
            default:
                return memory[address];
        }
    }

    void write8(std::uint16_t address, std::uint8_t value)
    {
        memory[address] = value;

        if ((address & 0xFFF0) != deviceBase)
            return;

        switch (address & 0x0F)
        {
            case 0x0:
                setLines(value);
                break;
            case 0x1:
                delayedLines = value;
                break;
            case 0x2:
                delay = static_cast<std::uint16_t>((delay & 0x00FF) | (value << 8));
                break;
            case 0x3:
                delay = static_cast<std::uint16_t>((delay & 0xFF00) | value);
                deadline = now + delay;
                delayArmed = true;
                break;
            case 0x4:
                startMark = now;
                break;
            case 0x5:
                endMark = now;
                break;
            case 0x8:
                console += static_cast<char>(value);
                break;
            case 0xF:
                exitCode = value;
                break;
            default:
                break;
        }
    }

    void setLines(std::uint8_t value)
    {
        lines = static_cast<std::uint8_t>(value & 0x07);
        onLinesChanged(lines);
    }

    // Applies a delayed line change once its cycle has come.
    void advanceTo(std::uint64_t cycle)
    {
        now = cycle;

        if (delayArmed && now >= deadline)
        {
            delayArmed = false;
            setLines(delayedLines);
        }
    }

    bool loadSRecords(std::string_view text)
    {
        auto loaded = false;

        while (!text.empty())
        {
            auto end = text.find_first_of("\r\n");
            auto line = text.substr(0, end);
            text = end == std::string_view::npos ? std::string_view {}
                                                 : text.substr(end + 1);

            if (line.size() < 10 || line[0] != 'S' || line[1] != '1')
                continue;

            auto count = hexByte(line, 2);
            auto address = static_cast<std::uint16_t>((hexByte(line, 4) << 8)
                                                      | hexByte(line, 6));

            for (auto i = 0; i < count - 3; ++i)
                memory[static_cast<std::uint16_t>(address + i)] =
                    static_cast<std::uint8_t>(hexByte(line, 8 + 2 * i));

            loaded = true;
        }

        return loaded;
    }

    std::array<std::uint8_t, 0x10000> memory {};
    // Bit 0 IRQ, bit 1 FIRQ, bit 2 NMI.
    std::function<void(std::uint8_t)> onLinesChanged = [](std::uint8_t) {};

    std::uint8_t lines = 0;
    std::uint8_t delayedLines = 0;
    std::uint16_t delay = 0;
    bool delayArmed = false;
    std::uint64_t deadline = 0;
    std::uint64_t now = 0;
    std::uint64_t startMark = 0;
    std::uint64_t endMark = 0;
    int exitCode = -1;
    std::string console;

private:
    static int hexDigit(char digit)
    {
        if (digit >= '0' && digit <= '9')
            return digit - '0';

        if (digit >= 'A' && digit <= 'F')
            return digit - 'A' + 10;

        if (digit >= 'a' && digit <= 'f')
            return digit - 'a' + 10;

        return 0;
    }

    static int hexByte(std::string_view line, std::size_t at)
    {
        if (at + 1 >= line.size())
            return 0;

        return (hexDigit(line[at]) << 4) | hexDigit(line[at + 1]);
    }
};

struct ProgramRun
{
    bool passed = false;
    std::string reason;
    std::uint16_t pc = 0;
    int testCase = 0;
    int testStep = 0;
    std::uint64_t cycles = 0;
    std::string console;
};

// Runs a program until it writes the exit port, stops moving, waits with
// nothing to wake it, or overruns the cycle limit.
std::optional<ProgramRun> runProgram(std::string_view name, std::uint64_t cycleLimit)
{
    auto path = std::filesystem::path {EMULATE_M6809_TEST_PROGRAMS} / name;
    auto bytes = readFile(path);

    if (!bytes)
    {
        std::printf("%.*s not downloaded, skipping\n",
                    static_cast<int>(name.size()),
                    name.data());
        return std::nullopt;
    }

    auto bus = std::make_unique<DeviceBus>();
    auto cpu = Emulate::CPU::M6809<DeviceBus> {*bus};
    bus->onLinesChanged = [&cpu](std::uint8_t lines)
    {
        cpu.setIrqLine((lines & 0x01) != 0);
        cpu.setFirqLine((lines & 0x02) != 0);
        cpu.setNmiLine((lines & 0x04) != 0);
    };

    auto text = std::string {bytes->begin(), bytes->end()};
    auto run = ProgramRun {};

    if (!bus->loadSRecords(text))
    {
        run.reason = "no S-records";
        return run;
    }

    constexpr auto hangLimit = std::uint64_t {200'000};
    auto cycles = std::uint64_t {0};
    auto waitStart = std::uint64_t {0};
    auto wasWaiting = false;

    cpu.reset();
    auto previous = cpu.registers.pc;

    while (true)
    {
        // Leaving SYNC or CWAI is a step of its own that may not move PC.
        auto wasStopped =
            cpu.registers.synchronizing || cpu.registers.waitingForInterrupt;
        cycles += static_cast<std::uint64_t>(cpu.step());
        auto waiting = cpu.isWaiting() || wasStopped;
        bus->advanceTo(cycles);
        auto pc = cpu.registers.pc;

        if (bus->exitCode >= 0)
        {
            run.passed = bus->exitCode == 0;
            run.reason = run.passed ? "passed" : "reported a failure";
            break;
        }

        if (waiting)
        {
            if (!wasWaiting)
                waitStart = cycles;

            wasWaiting = true;

            if (!bus->delayArmed && cycles - waitStart > hangLimit)
            {
                run.reason = "hung waiting for an interrupt";
                break;
            }
        }
        else
        {
            wasWaiting = false;

            if (pc == previous)
            {
                run.reason = "trapped";
                break;
            }
        }

        if (cycles > cycleLimit)
        {
            run.reason = "timed out";
            break;
        }

        previous = pc;
    }

    run.pc = cpu.registers.pc;
    run.testCase = bus->memory[DeviceBus::testCase];
    run.testStep = bus->memory[DeviceBus::testStep];
    run.cycles = cycles;
    run.console = bus->console;
    return run;
}

void checkProgram(std::string_view name)
{
    constexpr auto cycleLimit = std::uint64_t {200'000'000};

    if (auto run = runProgram(name, cycleLimit))
    {
        if (!run->passed)
            std::printf("%.*s: %s at PC=%04X, test %02X step %02X after %llu "
                        "cycles\n%s\n",
                        static_cast<int>(name.size()),
                        name.data(),
                        run->reason.c_str(),
                        run->pc,
                        run->testCase,
                        run->testStep,
                        static_cast<unsigned long long>(run->cycles),
                        run->console.c_str());

        check(run->passed);
    }
}

auto tFunctional = test("M6809Programs/functional test passes") = []
{ checkProgram("6809_functional_test.s19"); };

auto tInterrupts = test("M6809Programs/interrupt test passes") = []
{ checkProgram("6809_interrupt_test.s19"); };

auto tCycles = test("M6809Programs/cycle test passes") = []
{ checkProgram("6809_cycle_test.s19"); };
} // namespace M6809ProgramTests
