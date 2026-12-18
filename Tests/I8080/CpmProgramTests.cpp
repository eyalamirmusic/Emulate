#include "CpmMachine.h"

namespace I8080CpmProgramTests
{
using namespace nano;
using namespace I8080Testing;

constexpr auto programCycleLimit = std::uint64_t {2'000'000'000};

auto tMicrocosm = test("I8080Programs/TST8080 reports the CPU operational") = []
{
    if (auto run = runTestProgram("TST8080.COM", programCycleLimit))
    {
        check(run->finished);
        check(contains(run->output, "CPU IS OPERATIONAL"));
    }
};

auto tPreliminary = test("I8080Programs/8080PRE completes") = []
{
    if (auto run = runTestProgram("8080PRE.COM", programCycleLimit))
    {
        check(run->finished);
        check(contains(run->output, "8080 Preliminary tests complete"));
    }
};

auto tSuperSoft = test("I8080Programs/CPUTEST reports no errors") = []
{
    if (auto run = runTestProgram("CPUTEST.COM", programCycleLimit))
    {
        check(run->finished);
        check(contains(run->output, "CPU TESTS OK"));
        check(!contains(run->output, "CPU FAILED"));
    }
};
} // namespace I8080CpmProgramTests
