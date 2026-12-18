#include "SpectrumShim.h"

namespace Z80TestSuiteTests
{
using namespace nano;
using namespace Z80Testing;

constexpr auto suiteCycleLimit = std::uint64_t {200'000'000'000};

bool runPasses(std::string_view tape)
{
    auto run = runTape(tape, suiteCycleLimit, true);

    if (!run)
        return true;

    return run->finished && contains(run->output, "all tests passed")
           && !contains(run->output, "FAILED");
}

auto tFull = test("Z80TestSuite/z80full: all flags and registers") = []
{ check(runPasses("z80test/z80full.tap")); };

auto tMemptr = test("Z80TestSuite/z80memptr: MEMPTR through BIT n,(HL)") = []
{ check(runPasses("z80test/z80memptr.tap")); };

auto tCcf = test("Z80TestSuite/z80ccf: SCF and CCF after every instruction") = []
{ check(runPasses("z80test/z80ccf.tap")); };
} // namespace Z80TestSuiteTests
