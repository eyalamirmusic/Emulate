// The three chips inside a machine: a timer writes a pseudo-random stream of
// registers to each. Two runs give the same audio, a state saved mid-run and
// loaded back replays the following frames bit for bit, and the audio hashes
// are fixed constants, so every build machine and compiler must produce the
// same samples.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <cstdio>
#include <functional>
#include <string>

namespace SoundMachineTests
{
using namespace nano;
using namespace SoundTestSupport;
using Emulate::AY8910;
using Emulate::Machine;
using Emulate::MachineInfo;
using Emulate::SN76489;
using Emulate::Timer;
using Emulate::Wavetable;

namespace
{
// The register stream's position, saved with the machine.
class Sequence : public Emulate::Device
{
public:
    Sequence()
        : Device("sequence")
    {
    }

    std::uint32_t next() noexcept
    {
        value = value * 1'664'525u + 1'013'904'223u;
        return value;
    }

    void reset() override { value = 12'345; }

    void reflect(Miro::Reflector& ref) override { MIRO_FIELDS(ref, value) }

private:
    std::uint32_t value = 12'345;
};

eacp::Vector<std::uint8_t> makeRamps()
{
    auto prom = eacp::Vector<std::uint8_t> {};

    for (auto wave = 0; wave < 8; ++wave)
        for (auto i = 0; i < 32; ++i)
            prom.add(static_cast<std::uint8_t>((i * (wave + 1) / 2) & 0x0F));

    return prom;
}

MachineInfo makeSoundInfo()
{
    auto info = MachineInfo {};
    info.name = "sound";
    info.width = 4;
    info.height = 4;
    info.frameRate = Clock::fromHz(60'000, 1'001);
    info.sampleRate = sampleRate;
    info.numChannels = 1;
    return info;
}

class SoundMachine : public Machine
{
public:
    SoundMachine()
        : Machine(makeSoundInfo())
    {
        auto prom = makeRamps();
        wavetable.setWaveforms({prom.data(), prom.size()});

        addDevice(sequence);
        addSound(ay, 85);
        addSound(sn, 85);
        addSound(wavetable, 85);

        tick.startPeriodic(Time::fromMicroseconds(100),
                           Time::fromMicroseconds(3'007));
    }

    Sequence sequence;
    AY8910 ay {"ay", getScheduler(), Clock::fromHz(1'789'772), sampleRate};
    SN76489 sn {"sn",
                getScheduler(),
                Clock::fromHz(3'579'545),
                sampleRate,
                SN76489::segaPsg()};
    Wavetable wavetable {
        "wavetable", getScheduler(), Clock::fromHz(3'072'000, 32), sampleRate};

    Timer tick {getScheduler(), "tick", [this] { writeSomething(); }};

private:
    void writeSomething()
    {
        auto bits = sequence.next();

        ay.writeRegister(static_cast<int>(bits >> 28) % 14,
                         static_cast<std::uint8_t>(bits >> 8));
        sn.write(static_cast<std::uint8_t>(bits >> 16));
        wavetable.write(static_cast<int>(bits >> 3) & 0x1F,
                        static_cast<std::uint8_t>(bits >> 12));
    }
};

eacp::Vector<std::uint64_t> runAudio(Machine& machine, int frames)
{
    auto hashes = eacp::Vector<std::uint64_t> {};

    for (auto i = 0; i < frames; ++i)
        hashes.add(machine.runFrame().audio.hash());

    return hashes;
}

std::uint64_t fold(const eacp::Vector<std::uint64_t>& hashes)
{
    auto bytes = std::string {};

    for (auto hash: hashes)
        bytes.append(reinterpret_cast<const char*>(&hash), sizeof(hash));

    return eacp::Hashing::fnv1a64(bytes);
}

auto tDeterminism = test("SoundMachine/twoRunsGiveTheSameAudio") = []
{
    auto first = SoundMachine {};
    auto second = SoundMachine {};

    check(runAudio(first, 60) == runAudio(second, 60));
};

auto tAudible = test("SoundMachine/theChipsMakeSound") = []
{
    auto machine = SoundMachine {};
    auto distinct = 0;

    for (auto i = 0; i < 60; ++i)
    {
        auto& samples = machine.runFrame().audio.samples;

        for (auto j = 1; j < samples.size(); ++j)
            distinct += samples[j] != samples[j - 1] ? 1 : 0;
    }

    check(distinct > 1000);
};

auto tSaveState = test("SoundMachine/loadedStateReplaysTheSameAudio") = []
{
    auto machine = SoundMachine {};
    runAudio(machine, 13);

    auto state = machine.saveState();
    auto expected = runAudio(machine, 40);

    auto restored = SoundMachine {};
    check(restored.loadState(state));
    check(restored.ay.getNoiseShift() != 0u);
    check(runAudio(restored, 40) == expected);

    check(machine.loadState(state));
    check(runAudio(machine, 40) == expected);
};

std::uint64_t chipHash(Emulate::SoundDevice& chip,
                       Scheduler& scheduler,
                       const std::function<void(std::uint32_t)>& write)
{
    auto samples = Samples {};
    auto value = 777u;

    for (auto i = 0; i < 400; ++i)
    {
        value = value * 1'664'525u + 1'013'904'223u;
        write(value);

        for (auto sample: renderFor(scheduler, chip, Time::fromMicroseconds(2'503)))
            samples.add(sample);
    }

    return hashOf(samples);
}

// Fixed hashes: the same on every platform and compiler, or the chips are not
// deterministic. A deliberate change to a chip's output updates them.
constexpr auto expectedAyHash = std::uint64_t {0x23284c719fe13ffc};
constexpr auto expectedSnHash = std::uint64_t {0x32a6ba4cb9058017};
constexpr auto expectedWavetableHash = std::uint64_t {0x22fcdb7819402bd6};
constexpr auto expectedMachineHash = std::uint64_t {0x74c8629ddf3da363};

auto tHashes = test("SoundMachine/audioHashesAreFixed") = []
{
    auto scheduler = Scheduler {};
    auto ay = AY8910 {"ay", scheduler, Clock::fromHz(2'000'000), sampleRate};
    auto ayHash =
        chipHash(ay,
                 scheduler,
                 [&](std::uint32_t bits)
                 {
                     ay.writeRegister(static_cast<int>(bits >> 28) % 14,
                                      static_cast<std::uint8_t>(bits >> 8));
                 });

    auto snScheduler = Scheduler {};
    auto sn = SN76489 {"sn", snScheduler, Clock::fromHz(3'579'545), sampleRate};
    auto snHash = chipHash(sn,
                           snScheduler,
                           [&](std::uint32_t bits)
                           { sn.write(static_cast<std::uint8_t>(bits >> 16)); });

    auto wtScheduler = Scheduler {};
    auto wavetable = Wavetable {
        "wavetable", wtScheduler, Clock::fromHz(3'072'000, 32), sampleRate};
    auto prom = makeRamps();
    wavetable.setWaveforms({prom.data(), prom.size()});
    auto wtHash =
        chipHash(wavetable,
                 wtScheduler,
                 [&](std::uint32_t bits)
                 {
                     wavetable.write(static_cast<int>(bits >> 3) & 0x1F,
                                     static_cast<std::uint8_t>(bits >> 12));
                 });

    auto machine = SoundMachine {};
    auto machineHash = fold(runAudio(machine, 120));

    std::printf(
        "sound hashes: ay %016llx sn %016llx wavetable %016llx machine %016llx\n",
        static_cast<unsigned long long>(ayHash),
        static_cast<unsigned long long>(snHash),
        static_cast<unsigned long long>(wtHash),
        static_cast<unsigned long long>(machineHash));

    check(ayHash == expectedAyHash);
    check(snHash == expectedSnHash);
    check(wtHash == expectedWavetableHash);
    check(machineHash == expectedMachineHash);
};

} // namespace
} // namespace SoundMachineTests
