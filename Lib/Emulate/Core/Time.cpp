#include "Time.h"

#include <cassert>

namespace Emulate
{
namespace
{
struct UInt128
{
    std::uint64_t high = 0;
    std::uint64_t low = 0;
};

struct Division
{
    std::uint64_t quotient = 0;
    std::uint64_t remainder = 0;
};

constexpr std::uint64_t lowHalf(std::uint64_t value) noexcept
{
    return value & 0xFFFF'FFFFu;
}

constexpr std::uint64_t highHalf(std::uint64_t value) noexcept
{
    return value >> 32;
}

UInt128 multiply(std::uint64_t a, std::uint64_t b) noexcept
{
    auto lowLow = lowHalf(a) * lowHalf(b);
    auto lowHigh = lowHalf(a) * highHalf(b);
    auto highLow = highHalf(a) * lowHalf(b);
    auto highHigh = highHalf(a) * highHalf(b);

    auto middle = highHalf(lowLow) + lowHalf(lowHigh) + lowHalf(highLow);

    auto result = UInt128 {};
    result.low = (middle << 32) | lowHalf(lowLow);
    result.high =
        highHigh + highHalf(lowHigh) + highHalf(highLow) + highHalf(middle);
    return result;
}

// Binary long division of a 128-bit numerator by a 64-bit divisor whose
// quotient fits in 64 bits (numerator.high < divisor).
Division divide(UInt128 numerator, std::uint64_t divisor) noexcept
{
    assert(divisor != 0);
    assert(numerator.high < divisor);

    if (numerator.high == 0)
        return {numerator.low / divisor, numerator.low % divisor};

    auto result = Division {};
    result.remainder = numerator.high;

    for (auto bit = 63; bit >= 0; --bit)
    {
        auto overflowed = (result.remainder >> 63) != 0;
        result.remainder = (result.remainder << 1) | ((numerator.low >> bit) & 1u);
        result.quotient <<= 1;

        if (overflowed || result.remainder >= divisor)
        {
            result.remainder -= divisor;
            result.quotient |= 1u;
        }
    }

    return result;
}

std::uint64_t checkedHz(const Clock& clock) noexcept
{
    assert(clock.hz != 0 && clock.divider != 0);
    return clock.hz;
}

std::uint64_t scaledDivider(const Clock& clock) noexcept
{
    constexpr auto perSecond =
        static_cast<std::uint64_t>(Time::picosecondsPerSecond);
    assert(clock.divider <= UINT64_MAX / perSecond);
    return clock.divider * perSecond;
}
} // namespace

std::uint64_t
    mulDivFloor(std::uint64_t a, std::uint64_t b, std::uint64_t divisor) noexcept
{
    return divide(multiply(a, b), divisor).quotient;
}

std::uint64_t
    mulDivCeil(std::uint64_t a, std::uint64_t b, std::uint64_t divisor) noexcept
{
    auto result = divide(multiply(a, b), divisor);
    return result.quotient + (result.remainder != 0 ? 1u : 0u);
}

double Time::toSeconds() const noexcept
{
    return static_cast<double>(picoseconds)
           / static_cast<double>(picosecondsPerSecond);
}

Time saturatingAdd(Time time, Time duration) noexcept
{
    auto limit = Time::never() - time;
    return duration >= limit ? Time::never() : time + duration;
}

// timeOf(k) = floor(k * divider * 10^12 / hz)
Time Clock::timeOf(std::int64_t cycles) const noexcept
{
    assert(cycles >= 0);
    auto picoseconds = mulDivFloor(
        static_cast<std::uint64_t>(cycles), scaledDivider(*this), checkedHz(*this));
    return Time::fromPicoseconds(static_cast<std::int64_t>(picoseconds));
}

// cyclesAt(t) = ceil(t * hz / (divider * 10^12))
std::int64_t Clock::cyclesAt(Time time) const noexcept
{
    if (time.getPicoseconds() <= 0)
        return 0;

    auto cycles = mulDivCeil(static_cast<std::uint64_t>(time.getPicoseconds()),
                             checkedHz(*this),
                             scaledDivider(*this));
    return static_cast<std::int64_t>(cycles);
}

std::int64_t Clock::cyclesStartedBy(Time time) const noexcept
{
    if (time.getPicoseconds() < 0)
        return 0;

    return cyclesAt(time + Time::fromPicoseconds(1));
}

double Clock::toHz() const noexcept
{
    return static_cast<double>(hz) / static_cast<double>(divider);
}

} // namespace Emulate
