#pragma once

#include <Miro/Reflect.h>

#include <compare>
#include <cstdint>
#include <limits>

namespace Emulate
{
// A point or a span of machine time: a signed count of picoseconds. Every
// device in a machine shares this one base, so comparing two devices' times is
// one integer compare. 2^63 picoseconds is about 106 days of emulated time.
//
// Clocks never step time by a rounded period. A device's time is always worked
// out from its absolute cycle count (Clock::timeOf), so the rounding to a
// picosecond never accumulates, however long a machine runs.
class Time
{
public:
    static constexpr std::int64_t picosecondsPerSecond = 1'000'000'000'000;

    constexpr Time() = default;

    static constexpr Time fromPicoseconds(std::int64_t value) noexcept
    {
        auto time = Time {};
        time.picoseconds = value;
        return time;
    }

    static constexpr Time fromNanoseconds(std::int64_t value) noexcept
    {
        return fromPicoseconds(value * 1'000);
    }

    static constexpr Time fromMicroseconds(std::int64_t value) noexcept
    {
        return fromPicoseconds(value * 1'000'000);
    }

    static constexpr Time fromMilliseconds(std::int64_t value) noexcept
    {
        return fromPicoseconds(value * 1'000'000'000);
    }

    static constexpr Time fromSeconds(std::int64_t value) noexcept
    {
        return fromPicoseconds(value * picosecondsPerSecond);
    }

    static constexpr Time never() noexcept
    {
        return fromPicoseconds(std::numeric_limits<std::int64_t>::max());
    }

    constexpr std::int64_t getPicoseconds() const noexcept { return picoseconds; }
    constexpr bool isNever() const noexcept { return *this == never(); }
    double toSeconds() const noexcept;

    constexpr auto operator<=>(const Time&) const noexcept = default;

    constexpr Time operator+(Time other) const noexcept
    {
        return fromPicoseconds(picoseconds + other.picoseconds);
    }

    constexpr Time operator-(Time other) const noexcept
    {
        return fromPicoseconds(picoseconds - other.picoseconds);
    }

    constexpr Time operator*(std::int64_t factor) const noexcept
    {
        return fromPicoseconds(picoseconds * factor);
    }

    constexpr Time& operator+=(Time other) noexcept
    {
        picoseconds += other.picoseconds;
        return *this;
    }

    constexpr Time& operator-=(Time other) noexcept
    {
        picoseconds -= other.picoseconds;
        return *this;
    }

    MIRO_REFLECT(picoseconds)

private:
    std::int64_t picoseconds = 0;
};

// Adds without passing Time::never(), for "now + quantum" style sums.
Time saturatingAdd(Time time, Time duration) noexcept;

// A clock as a rational frequency: hz / divider cycles a second, so a 14.31818
// MHz crystal divided by 4 is {14'318'180, 4} with no rounding. Cycle k of the
// clock starts at timeOf(k), counted from the clock's origin.
struct Clock
{
    static constexpr Clock fromHz(std::uint64_t hz,
                                  std::uint64_t divider = 1) noexcept
    {
        return {hz, divider};
    }

    // When cycle k starts: floor(k * divider / hz) seconds, in picoseconds.
    Time timeOf(std::int64_t cycles) const noexcept;

    // The first cycle that starts at or after time: the smallest k with
    // timeOf(k) >= time. Running a device to cyclesAt(t) brings it to t.
    std::int64_t cyclesAt(Time time) const noexcept;

    // The cycles that have started by time: the largest k with timeOf(k) <=
    // time, plus one. For "which line is the beam on" questions.
    std::int64_t cyclesStartedBy(Time time) const noexcept;

    // One cycle, rounded down to a picosecond. For display and rough maths
    // only; use timeOf for anything that accumulates.
    Time getPeriod() const noexcept { return timeOf(1); }

    double toHz() const noexcept;

    bool operator==(const Clock&) const noexcept = default;

    MIRO_REFLECT(hz, divider)

    std::uint64_t hz = 1;
    std::uint64_t divider = 1;
};

// floor(a * b / divisor) and its ceiling, exactly, through a 128-bit product.
// The result must fit in 64 bits. Exposed for tests and for other rate maths.
std::uint64_t
    mulDivFloor(std::uint64_t a, std::uint64_t b, std::uint64_t divisor) noexcept;
std::uint64_t
    mulDivCeil(std::uint64_t a, std::uint64_t b, std::uint64_t divisor) noexcept;

} // namespace Emulate
