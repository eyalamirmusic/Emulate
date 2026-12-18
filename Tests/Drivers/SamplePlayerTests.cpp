// SamplePlayer: a rising trigger starts a sample at the machine time of the
// write, a one-shot plays to its end, a looping voice repeats while held and
// stops when released, the amplifier enable mutes, empty voices stay silent,
// and voice positions survive a save state.

#include "Common.h"

#include <NanoTest/NanoTest.h>

namespace SamplePlayerTests
{
using namespace nano;
using namespace DriversTestSupport;
using Emulate::SamplePlayer;
using Emulate::Scheduler;
using Emulate::Time;

namespace
{
constexpr int rate = 1'000;

// Samples 1..length, so each output value says where in the sample it came from.
Emulate::Sample makeRamp(int length)
{
    auto sample = Emulate::Sample {};
    sample.sampleRate = rate;

    for (auto i = 1; i <= length; ++i)
        sample.data.add(static_cast<std::int16_t>(i));

    return sample;
}

eacp::Vector<std::int16_t> takeUpTo(SamplePlayer& player, int milliseconds)
{
    player.updateTo(Time::fromMilliseconds(milliseconds));

    auto pending = player.getPending();
    auto values = eacp::Vector<std::int16_t> {};

    for (auto value: pending)
        values.add(value);

    player.discardPending(pending.size());
    return values;
}

auto tOneShot = test("SamplePlayer/oneShotPlaysToItsEnd") = []
{
    auto scheduler = Scheduler {};
    auto player = SamplePlayer {"samples", scheduler, rate, 2};
    player.setSample(0, makeRamp(4));

    check(takeUpTo(player, 2) == eacp::Vector<std::int16_t> {0, 0});

    player.setTriggers(0x1);
    player.setTriggers(0x0);
    check(takeUpTo(player, 8) == eacp::Vector<std::int16_t> {1, 2, 3, 4, 0, 0});
    check(!player.isPlaying(0));
};

auto tLooping = test("SamplePlayer/loopingVoiceRepeatsWhileHeld") = []
{
    auto scheduler = Scheduler {};
    auto player = SamplePlayer {"samples", scheduler, rate, 2};
    player.setSample(1, makeRamp(3));
    player.setLooping(1, true);

    player.setTriggers(0x2);
    check(takeUpTo(player, 7) == eacp::Vector<std::int16_t> {1, 2, 3, 1, 2, 3, 1});

    player.setTriggers(0x0);
    check(takeUpTo(player, 9) == eacp::Vector<std::int16_t> {0, 0});
    check(!player.isPlaying(1));
};

auto tMix = test("SamplePlayer/voicesMixAndAmplifierMutes") = []
{
    auto scheduler = Scheduler {};
    auto player = SamplePlayer {"samples", scheduler, rate, 3};
    player.setSample(0, makeRamp(8));
    player.setSample(1, makeRamp(8));

    // Voice 2 has no sample: its trigger changes nothing.
    player.setTriggers(0x7);
    check(!player.isPlaying(2));
    check(takeUpTo(player, 2) == eacp::Vector<std::int16_t> {2, 4});

    // Muted, the voices run on: unmuted, they carry on from further along.
    player.setEnabled(false);
    check(takeUpTo(player, 4) == eacp::Vector<std::int16_t> {0, 0});
    check(player.isPlaying(0));

    player.setEnabled(true);
    check(takeUpTo(player, 5) == eacp::Vector<std::int16_t> {10});
};

auto tResampled = test("SamplePlayer/samplesAreResampledToItsRate") = []
{
    auto scheduler = Scheduler {};
    auto player = SamplePlayer {"samples", scheduler, rate * 2, 1};
    player.setSample(0, makeRamp(2));

    player.setTriggers(0x1);
    player.updateTo(Time::fromMilliseconds(3));
    check(player.getPending().size() == 6);
    check(player.getPending()[1] != 0);
};

auto tSaveState = test("SamplePlayer/positionsRoundTripThroughMiro") = []
{
    auto scheduler = Scheduler {};
    auto player = SamplePlayer {"samples", scheduler, rate, 1};
    player.setSample(0, makeRamp(10));
    player.setTriggers(0x1);
    takeUpTo(player, 4);

    auto text = Miro::toJSONString(player);

    auto otherScheduler = Scheduler {};
    auto other = SamplePlayer {"samples", otherScheduler, rate, 1};
    other.setSample(0, makeRamp(10));
    Miro::fromJSONString(other, text);

    check(other.getTriggers() == 0x1);
    check(takeUpTo(other, 7) == eacp::Vector<std::int16_t> {5, 6, 7});
};
} // namespace
} // namespace SamplePlayerTests
