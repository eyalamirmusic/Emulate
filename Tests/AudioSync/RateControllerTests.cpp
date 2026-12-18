// Tests for AudioSync::RateController against a model of the FIFO it steers:
// frames in at the producer's rate, out at the consumer's times the adjustment.
// It must learn a steady drift and settle the fill on the target, keep to its
// clamp, and recover promptly when a drift beyond the clamp goes away.

#include <AudioSync/RateController.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>

namespace RateControllerTests
{
using namespace nano;
using MakeASound::AudioSync::RateController;

// Tests live in an anonymous namespace: NanoTest registers a case by
// constructing a namespace-scope variable, so two files naming one the same way
// would otherwise collide at link time.
namespace
{
constexpr auto rate = 48000.0;
constexpr auto capacity = 4800;
constexpr auto blockSeconds = 512.0 / rate;

// A FIFO with continuous flow: the producer is `drift` faster than nominal, the
// consumer takes nominal times the adjustment, and the fill stays in [0, capacity].
struct Plant
{
    Plant() { controller.prepare({}, rate, capacity); }

    void run(double seconds, double drift)
    {
        for (auto t = 0.0; t < seconds; t += blockSeconds)
        {
            auto adjust = controller.update(fill / capacity, blockSeconds);
            fill += rate * ((1.0 + drift) - adjust) * blockSeconds;
            fill = std::clamp(fill, 0.0, static_cast<double>(capacity));

            lowest = std::min(lowest, fill);
            highest = std::max(highest, fill);
        }
    }

    RateController controller;
    double fill = capacity / 2.0;
    double lowest = fill;
    double highest = fill;
};

auto tGains = test("RateController/gainsFollowFromResponseTimeAndBufferSize") = []
{
    auto controller = RateController {};
    controller.prepare({}, rate, capacity);

    // plant = 48000 / 4800 = 10 per second; w = 1 / 1 s; zeta = 1.
    check(std::abs(controller.getProportionalGain() - 0.2) < 1e-12);
    check(std::abs(controller.getIntegralGain() - 0.1) < 1e-12);
};

auto tAtTarget =
    test("RateController/atTheTargetWithNoDriftItLeavesTheRateAlone") = []
{
    auto plant = Plant {};
    plant.run(10.0, 0.0);

    check(plant.controller.getRatioAdjust() == 1.0);
    check(plant.fill == capacity / 2.0);
};

auto tDrift = test("RateController/learnsASteadyDriftAndSettlesOnTheTarget") = []
{
    for (auto drift: {0.005, -0.005, 0.009, -0.002})
    {
        auto plant = Plant {};
        plant.run(30.0, drift);

        check(std::abs(plant.fill / capacity - 0.5) < 0.002);
        check(std::abs(plant.controller.getRatioAdjust() - (1.0 + drift)) < 1e-4);

        // On the way there, nowhere near either end.
        check(plant.lowest > 0.4 * capacity);
        check(plant.highest < 0.6 * capacity);
    }
};

auto tFromEmpty =
    test("RateController/pullsAnOffTargetFillBackWithoutOvershoot") = []
{
    auto plant = Plant {};
    plant.fill = 0.2 * capacity;
    plant.highest = plant.fill;
    plant.run(20.0, 0.0);

    check(std::abs(plant.fill / capacity - 0.5) < 0.005);

    // Critically damped: the fill rises to the target without passing it by more
    // than the smoother's lag lets it.
    check(plant.highest < 0.52 * capacity);
};

auto tClamp = test("RateController/neverStraysBeyondItsDeviation") = []
{
    auto plant = Plant {};
    auto largest = 0.0;

    for (auto i = 0; i < 2000; ++i)
    {
        auto adjust = plant.controller.update(i % 2 ? 1.0 : 0.0, blockSeconds);
        largest = std::max(largest, std::abs(adjust - 1.0));
    }

    check(largest <= 0.01 + 1e-15);
};

auto tWindup =
    test("RateController/recoversPromptlyOnceADriftBeyondTheClampEnds") = []
{
    auto plant = Plant {};

    // 3 % fast is more than 1 % can follow: the FIFO fills up and stays full.
    plant.run(15.0, 0.03);
    check(plant.fill == capacity);
    check(plant.controller.getRatioAdjust() == 1.01);

    // With the integral held while clamped, it comes back down at the full 1 %
    // (2400 frames at 480 a second) and settles, rather than unwinding first.
    plant.run(15.0, 0.0);
    check(std::abs(plant.fill / capacity - 0.5) < 0.01);
    check(std::abs(plant.controller.getRatioAdjust() - 1.0) < 1e-3);
};

auto tSettings = test("RateController/aNarrowerClampAndOtherTargetAreHonoured") = []
{
    auto settings = RateController::Settings {};
    settings.targetFill = 0.3;
    settings.maxDeviation = 0.002;

    auto controller = RateController {};
    controller.prepare(settings, rate, capacity);

    auto fill = 0.3 * capacity;

    for (auto t = 0.0; t < 40.0; t += blockSeconds)
    {
        auto adjust = controller.update(fill / capacity, blockSeconds);
        check(std::abs(adjust - 1.0) <= 0.002 + 1e-15);
        fill += rate * (1.001 - adjust) * blockSeconds;
    }

    check(std::abs(fill / capacity - 0.3) < 0.005);
};

auto tReset = test("RateController/resetForgetsTheLearnedDrift") = []
{
    auto plant = Plant {};
    plant.run(20.0, 0.005);
    check(plant.controller.getRatioAdjust() > 1.004);

    plant.controller.reset();
    check(plant.controller.getRatioAdjust() == 1.0);
    check(plant.controller.update(0.5, blockSeconds) == 1.0);
};

} // namespace
} // namespace RateControllerTests
