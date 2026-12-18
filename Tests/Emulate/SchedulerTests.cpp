// The scheduler: timers fire in time order (ties in arming order), processors
// on different clocks interleave in slices no longer than the quantum, ending
// a slice early brings every other processor to the stopping one's time, and
// the same setup always produces the same slice log.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <cstdint>
#include <string>

namespace SchedulerTests
{
using namespace nano;
using namespace EmulateTestSupport;
using Emulate::InterruptLine;
using Emulate::Scheduler;
using Emulate::Timer;

namespace
{
Time us(std::int64_t value)
{
    return Time::fromMicroseconds(value);
}

struct FiredEvent
{
    bool operator==(const FiredEvent&) const = default;

    std::string name;
    Time time;
};

auto tTimerOrder = test("Scheduler/timersFireInTimeOrderThenArmingOrder") = []
{
    auto scheduler = Scheduler {};
    auto fired = eacp::Vector<FiredEvent> {};
    auto record = [&](std::string name)
    { return [&, name] { fired.add({name, scheduler.getCurrentTime()}); }; };

    auto late = Timer {scheduler, "late", record("late")};
    auto early = Timer {scheduler, "early", record("early")};
    auto tieFirst = Timer {scheduler, "tieFirst", record("tieFirst")};
    auto tieSecond = Timer {scheduler, "tieSecond", record("tieSecond")};

    late.start(us(30));
    tieFirst.start(us(20));
    early.start(us(10));
    tieSecond.start(us(20));

    scheduler.runUntil(us(100));

    check(fired.size() == 4);
    check(fired[0] == FiredEvent {"early", us(10)});
    check(fired[1] == FiredEvent {"tieFirst", us(20)});
    check(fired[2] == FiredEvent {"tieSecond", us(20)});
    check(fired[3] == FiredEvent {"late", us(30)});
    check(scheduler.getCurrentTime() == us(100));
    check(!late.isArmed());
};

auto tPeriodic = test("Scheduler/periodicTimerFiresEveryPeriod") = []
{
    auto scheduler = Scheduler {};
    auto times = eacp::Vector<Time> {};
    auto ticker =
        Timer {scheduler, "ticker", [&] { times.add(scheduler.getCurrentTime()); }};

    ticker.startPeriodic(us(5), us(10));
    scheduler.runUntil(us(50));

    check(times.size() == 5);

    for (auto i = 0; i < times.size(); ++i)
        check(times[i] == us(5 + 10 * i));

    ticker.stop();
    scheduler.runUntil(us(100));
    check(times.size() == 5);
};

auto tTimerAtTarget = test("Scheduler/timerDueAtTheTargetFiresInThatRun") = []
{
    auto scheduler = Scheduler {};
    auto count = 0;
    auto timer = Timer {scheduler, "edge", [&] { ++count; }};

    timer.startAt(us(10));
    scheduler.runUntil(us(10));
    check(count == 1);
};

auto tRearm = test("Scheduler/callbackCanRearmForTheSameTime") = []
{
    auto scheduler = Scheduler {};
    auto count = 0;
    auto self = static_cast<Timer*>(nullptr);
    auto timer = Timer {scheduler,
                        "again",
                        [&]
                        {
                            if (++count < 3)
                                self->start({});
                        }};
    self = &timer;

    timer.start(us(1));
    scheduler.runUntil(us(2));
    check(count == 3);
};

auto tInterleave = test("Scheduler/processorsInterleaveWithinTheQuantum") = []
{
    auto log = SliceLog {};
    auto scheduler = Scheduler {};
    auto fast = TestProcessor {"fast", Clock::fromHz(4'000'000), log, 4};
    auto slow = TestProcessor {"slow", Clock::fromHz(1'000'000), log, 3};

    scheduler.addProcessor(fast);
    scheduler.addProcessor(slow);
    scheduler.setQuantum(us(10));
    scheduler.runUntil(us(100));

    check(log.size() == 20);

    for (auto i = 0; i < log.size(); ++i)
    {
        auto& slice = log[i];
        check(slice.name == (i % 2 == 0 ? "fast" : "slow"));
    }

    // Each processor ends at or just past the target, overshooting by less
    // than one of its instructions.
    check(fast.getLocalTime() >= us(100));
    check(fast.getLocalTime() < us(101));
    check(slow.getLocalTime() >= us(100));
    check(slow.getLocalTime() < us(103));

    // Never more than a quantum plus one instruction ahead of the other.
    for (auto& slice: log)
        check(slice.used <= slice.budget + 3);
};

auto tEndSlice = test("Scheduler/endSliceBringsLaterProcessorsToThatTime") = []
{
    auto log = SliceLog {};
    auto scheduler = Scheduler {};
    auto writer = TestProcessor {"writer", Clock::fromHz(1'000'000), log, 2};
    auto reader = TestProcessor {"reader", Clock::fromHz(1'000'000), log, 1};

    writer.onInstruction = [&]
    {
        if (writer.instructions == 5)
            scheduler.endSlice();
    };

    scheduler.addProcessor(writer);
    scheduler.addProcessor(reader);
    scheduler.runUntil(us(100));

    check(log.size() >= 3);
    check(log[0].name == "writer");
    check(log[0].used == 10);
    check(log[1].name == "reader");
    check(log[1].budget == 10);
    check(log[1].used == 10);
    check(writer.getLocalTime() == us(100));
    check(reader.getLocalTime() == us(100));
};

auto tTimerInsideSlice = test("Scheduler/timerArmedInASliceFiresAtItsTime") = []
{
    auto log = SliceLog {};
    auto scheduler = Scheduler {};
    auto cpu = TestProcessor {"cpu", Clock::fromHz(1'000'000), log, 2};
    auto other = TestProcessor {"other", Clock::fromHz(1'000'000), log, 1};
    auto firedAt = Time::never();
    auto otherAtFire = Time::never();

    auto timer = Timer {scheduler,
                        "soon",
                        [&]
                        {
                            firedAt = scheduler.getCurrentTime();
                            otherAtFire = other.getLocalTime();
                        }};

    cpu.onInstruction = [&]
    {
        if (cpu.instructions == 10)
            timer.start(us(4));
    };

    scheduler.addProcessor(cpu);
    scheduler.addProcessor(other);
    scheduler.runUntil(us(1000));

    // The arming cut the slice at the arming time (20 us), and the next one
    // ran everyone exactly to the fire time.
    check(firedAt == us(24));
    check(otherAtFire == us(24));
    check(log[1].name == "other");
    check(log[1].budget == 20);
};

auto tSynchronize = test("Scheduler/synchronizeRunsOnceEveryoneCaughtUp") = []
{
    auto log = SliceLog {};
    auto scheduler = Scheduler {};
    auto first = TestProcessor {"first", Clock::fromHz(1'000'000), log, 1};
    auto second = TestProcessor {"second", Clock::fromHz(2'000'000), log, 1};
    auto ranAt = Time::never();
    auto secondAt = Time::never();

    first.onInstruction = [&]
    {
        if (first.instructions == 7)
        {
            scheduler.synchronize(
                [&]
                {
                    ranAt = scheduler.getCurrentTime();
                    secondAt = second.getLocalTime();
                });
        }
    };

    scheduler.addProcessor(first);
    scheduler.addProcessor(second);
    scheduler.runUntil(us(50));

    check(ranAt == us(7));
    check(secondAt == us(7));
};

auto tInterruptLine = test("Scheduler/crossProcessorInterruptArrivesOnTime") = []
{
    auto log = SliceLog {};
    auto scheduler = Scheduler {};
    auto source = TestProcessor {"source", Clock::fromHz(1'000'000), log, 1};
    auto target = TestProcessor {"target", Clock::fromHz(1'000'000), log, 1};
    auto irq = InterruptLine {scheduler, target, 2};

    source.onInstruction = [&]
    {
        if (source.instructions == 30)
            irq.raise();
    };

    scheduler.addProcessor(source);
    scheduler.addProcessor(target);
    scheduler.runUntil(us(100));

    check(irq.isRaised());
    check(target.lastLine == 2);
    check(target.lineAsserted);
    check(target.lineChangedAt == us(30));
};

auto tSuspended = test("Scheduler/suspendedProcessorKeepsTimeButDoesNotRun") = []
{
    auto log = SliceLog {};
    auto scheduler = Scheduler {};
    auto cpu = TestProcessor {"cpu", Clock::fromHz(1'000'000), log, 1};

    scheduler.addProcessor(cpu);
    cpu.setSuspended(true);
    scheduler.runUntil(us(40));

    check(log.empty());
    check(cpu.getTotalCycles() == 40);

    cpu.setSuspended(false);
    scheduler.runUntil(us(50));
    check(cpu.instructions == 10);
};

auto tSetClock = test("Scheduler/changingClockKeepsTheTimeAlreadyRun") = []
{
    auto log = SliceLog {};
    auto scheduler = Scheduler {};
    auto cpu = TestProcessor {"cpu", Clock::fromHz(1'000'000), log, 1};

    scheduler.addProcessor(cpu);
    scheduler.runUntil(us(10));
    check(cpu.getTotalCycles() == 10);

    cpu.setClock(Clock::fromHz(2'000'000));
    check(cpu.getLocalTime() == us(10));

    scheduler.runUntil(us(20));
    check(cpu.getTotalCycles() == 30);
    check(cpu.getLocalTime() == us(20));
};

// Three processors on awkward clocks, a periodic timer, and slice ends driven
// by a fixed pseudo-random sequence: two runs give identical logs.
SliceLog runBusyMachine()
{
    auto log = SliceLog {};
    auto scheduler = Scheduler {};
    auto a = TestProcessor {"a", Clock::fromHz(3'579'545), log, 4};
    auto b = TestProcessor {"b", Clock::fromHz(14'318'180, 6), log, 3};
    auto c = TestProcessor {"c", Clock::fromHz(1'789'772), log, 7};
    auto seed = std::uint32_t {12345};

    auto next = [&seed]
    {
        seed = seed * 1103515245u + 12345u;
        return (seed >> 16) & 0x7FFF;
    };

    auto timerCount = 0;
    auto timer = Timer {scheduler, "tick", [&] { ++timerCount; }};
    timer.startPeriodic(Time::fromNanoseconds(777), Time::fromNanoseconds(16'683));

    a.onInstruction = [&]
    {
        if (next() % 97 == 0)
            scheduler.endSlice();
    };

    b.onInstruction = [&]
    {
        if (next() % 131 == 0)
            scheduler.synchronize([&] { ++timerCount; });
    };

    scheduler.addProcessor(a);
    scheduler.addProcessor(b);
    scheduler.addProcessor(c);
    scheduler.setQuantum(Time::fromMicroseconds(7));
    scheduler.runUntil(Time::fromMilliseconds(5));

    log.add({"timers", Time {}, timerCount, 0});
    return log;
}

auto tDeterminism = test("Scheduler/sameSetupGivesTheSameSlices") = []
{
    auto first = runBusyMachine();
    auto second = runBusyMachine();

    check(first.size() > 100);
    check(first == second);
};
} // namespace
} // namespace SchedulerTests
