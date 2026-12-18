// Time and Clock: the exact 128-bit rational conversions every device's time is
// built on. What matters is that cycle k maps to the same picosecond however
// far a machine has run (no accumulated rounding), and that cyclesAt is the
// exact inverse the scheduler relies on to bring a device to a time.

#include <Emulate/Core/Time.h>

#include <NanoTest/NanoTest.h>

#include <cstdint>

namespace TimeTests
{
using namespace nano;
using Emulate::Clock;
using Emulate::Time;

namespace
{
constexpr auto maxU64 = UINT64_MAX;

auto tMulDivSmall = test("Time/mulDivRoundsDownAndUp") = []
{
    check(Emulate::mulDivFloor(10, 3, 4) == 7);
    check(Emulate::mulDivCeil(10, 3, 4) == 8);
    check(Emulate::mulDivCeil(12, 3, 4) == 9);
};

auto tMulDivWide = test("Time/mulDivIsExactPast64Bits") = []
{
    check(Emulate::mulDivFloor(maxU64, maxU64, maxU64) == maxU64);
    check(Emulate::mulDivFloor(
              1'000'000'000'000'000'000u, 1'000'000'000'000u, 1'000'000'000'000u)
          == 1'000'000'000'000'000'000u);

    // (2^64 - 1) * 3 / 4 = 13835058055282163711.25
    check(Emulate::mulDivFloor(maxU64, 3, 4) == 13835058055282163711u);
    check(Emulate::mulDivCeil(maxU64, 3, 4) == 13835058055282163712u);
};

auto tClockPeriod = test("Time/integerClockHasExactPeriods") = []
{
    auto clock = Clock::fromHz(1'000'000);

    check(clock.timeOf(0) == Time {});
    check(clock.timeOf(1) == Time::fromMicroseconds(1));
    check(clock.timeOf(1'000'000) == Time::fromSeconds(1));
    check(clock.cyclesAt(Time::fromMicroseconds(5)) == 5);
};

auto tClockNoDrift = test("Time/fractionalPeriodsDoNotDrift") = []
{
    auto thirds = Clock::fromHz(3);
    check(thirds.timeOf(1).getPicoseconds() == 333'333'333'333);
    check(thirds.timeOf(3) == Time::fromSeconds(1));
    check(thirds.timeOf(3 * 86400) == Time::fromSeconds(86400));

    auto ntsc = Clock::fromHz(60'000, 1'001);
    check(ntsc.timeOf(60'000) == Time::fromSeconds(1'001));
};

auto tClockLongRun = test("Time/aHundredDaysOfA4MHzClockIsExact") = []
{
    auto clock = Clock::fromHz(4'000'000);
    auto cycles = std::int64_t {4'000'000} * 86'400 * 100;

    check(clock.timeOf(cycles) == Time::fromSeconds(86'400) * 100);
    check(clock.cyclesAt(clock.timeOf(cycles)) == cycles);
};

auto tClockInverse = test("Time/cyclesAtIsTheInverseOfTimeOf") = []
{
    auto clock = Clock::fromHz(14'318'180, 4);

    for (auto cycle = std::int64_t {0}; cycle < 5000; cycle += 7)
    {
        auto time = clock.timeOf(cycle);
        check(clock.cyclesAt(time) == cycle);
        check(clock.cyclesAt(time + Time::fromPicoseconds(1)) == cycle + 1);
        check(clock.cyclesStartedBy(time) == cycle + 1);
    }

    auto late = std::int64_t {1} << 40;
    check(clock.cyclesAt(clock.timeOf(late)) == late);
};

auto tClockNegative = test("Time/timesBeforeZeroHaveNoCycles") = []
{
    auto clock = Clock::fromHz(1000);
    check(clock.cyclesAt(Time::fromSeconds(-1)) == 0);
    check(clock.cyclesStartedBy(Time::fromSeconds(-1)) == 0);
};

auto tSaturating = test("Time/saturatingAddStopsAtNever") = []
{
    auto late = Time::never() - Time::fromSeconds(1);

    check(Emulate::saturatingAdd(late, Time::fromSeconds(5)).isNever());
    check(Emulate::saturatingAdd(Time {}, Time::never()).isNever());
    check(Emulate::saturatingAdd(Time::fromSeconds(1), Time::fromSeconds(2))
          == Time::fromSeconds(3));
};
} // namespace
} // namespace TimeTests
