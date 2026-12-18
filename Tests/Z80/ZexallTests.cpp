#include "CpmMachine.h"

namespace Z80ZexallTests
{
using namespace nano;
using namespace Z80Testing;

constexpr auto exerciserCycleLimit = std::uint64_t {200'000'000'000};
constexpr auto exerciserTestCount = 67;

auto tZexall = test("Z80Zexall/CRCs all match") = []
{
    if (auto run = runTestProgram("ZEXALL.COM", exerciserCycleLimit, true))
    {
        check(run->finished);
        check(contains(run->output, "Tests complete"));
        check(!contains(run->output, "ERROR"));
        check(countOccurrences(run->output, "  OK") == exerciserTestCount);
    }
};
} // namespace Z80ZexallTests
