#include "CpmMachine.h"

namespace I8080ExerciserTests
{
using namespace nano;
using namespace I8080Testing;

constexpr auto exerciserCycleLimit = std::uint64_t {100'000'000'000};
constexpr auto exerciserTestCount = 25;

int countOccurrences(const std::string& text, std::string_view part)
{
    auto count = 0;

    for (auto at = text.find(part); at != std::string::npos;
         at = text.find(part, at + part.size()))
        ++count;

    return count;
}

auto tExerciser = test("I8080Exerciser/8080EXM CRCs all match") = []
{
    if (auto run = runTestProgram("8080EXM.COM", exerciserCycleLimit, true))
    {
        check(run->finished);
        check(contains(run->output, "Tests complete"));
        check(!contains(run->output, "ERROR"));
        check(countOccurrences(run->output, "PASS!") == exerciserTestCount);
    }
};
} // namespace I8080ExerciserTests
