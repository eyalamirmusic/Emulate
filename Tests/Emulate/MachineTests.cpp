// Machine: frame boundaries on the machine clock, audio sample counts that vary
// per frame but sum exactly, the picture handed out each frame, and save
// states: a state saved mid-run and loaded back replays the following frames
// bit for bit, and a state of another machine or garbage is refused.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <string>

namespace MachineTests
{
using namespace nano;
using namespace EmulateTestSupport;
using Emulate::Bank;
using Emulate::Frame;
using Emulate::Machine;
using Emulate::MachineInfo;
using Emulate::Picture;
using Emulate::Ram;
using Emulate::Rgba;
using Emulate::Scheduler;
using Emulate::SoundDevice;
using Emulate::Timer;

namespace
{
// A sawtooth whose step is set by the machine, so state changes show in audio.
class Saw : public SoundDevice
{
public:
    Saw(Scheduler& scheduler, int sampleRate)
        : SoundDevice("saw", scheduler, sampleRate)
    {
    }

    void setStep(int newStep)
    {
        update();
        step = newStep;
    }

    void reflect(Miro::Reflector& ref) override
    {
        SoundDevice::reflect(ref);
        MIRO_FIELDS(ref, phase, step)
    }

protected:
    void render(eacp::Span<std::int16_t> output) override
    {
        for (auto& sample: output)
        {
            phase = (phase + step) & 0xFFFF;
            sample = static_cast<std::int16_t>(phase - 0x8000);
        }
    }

private:
    int phase = 0;
    int step = 100;
};

MachineInfo makeInfo(std::string name)
{
    auto info = MachineInfo {};
    info.name = std::move(name);
    info.width = 16;
    info.height = 8;
    info.frameRate = Clock::fromHz(60'000, 1'001);
    info.sampleRate = 48'000;
    info.numChannels = 2;
    return info;
}

// A CPU that writes a counter through RAM each instruction, a bank flipped by a
// periodic timer, and a saw whose pitch follows the RAM.
class TestMachine : public Machine
{
public:
    explicit TestMachine(std::string name = "test")
        : Machine(makeInfo(std::move(name)))
    {
        bank.addEntry(bankA);
        bank.addEntry(bankB);

        addProcessor(cpu);
        addDevice(ram);
        addDevice(bank);
        addSound(saw);

        cpu.onInstruction = [this]
        {
            auto index = static_cast<int>(cpu.instructions % ram.size());
            ram[index] =
                static_cast<std::uint8_t>(ram[index] + bank.getCurrent()[0]);

            if (cpu.instructions % 1000 == 0)
                saw.setStep(50 + ram[index]);
        };

        flip.startPeriodic(Time::fromMicroseconds(250), Time::fromMicroseconds(700));
    }

    SliceLog log;
    TestProcessor cpu {"cpu", Clock::fromHz(2'000'000), log, 5};
    Ram ram {"ram", 64};
    std::array<std::uint8_t, 1> bankA {1};
    std::array<std::uint8_t, 1> bankB {3};
    Bank bank {"bank"};
    Saw saw {getScheduler(), 48'000};
    Timer flip {
        getScheduler(), "flip", [this] { bank.select(1 - bank.getSelected()); }};

protected:
    void renderPicture(Picture& picture) override
    {
        for (auto y = 0; y < picture.getHeight(); ++y)
            for (auto x = 0; x < picture.getWidth(); ++x)
            {
                auto value = ram[(y * picture.getWidth() + x) % ram.size()];
                picture.setPixel(
                    x, y, Rgba {value, static_cast<std::uint8_t>(x), 0});
            }
    }
};

struct FrameHashes
{
    bool operator==(const FrameHashes&) const = default;

    std::uint64_t picture = 0;
    std::uint64_t audio = 0;
};

eacp::Vector<FrameHashes> runFrames(Machine& machine, int count)
{
    auto hashes = eacp::Vector<FrameHashes> {};

    for (auto i = 0; i < count; ++i)
    {
        auto& frame = machine.runFrame();
        hashes.add({frame.picture.hash(), frame.audio.hash()});
    }

    return hashes;
}

auto tFrameTimes = test("Machine/framesEndOnTheMachineClock") = []
{
    auto machine = TestMachine {};

    auto& first = machine.runFrame();
    check(first.number == 0);
    check(first.startTime == Time {});
    check(first.endTime == Clock::fromHz(60'000, 1'001).timeOf(1));
    check(machine.getScheduler().getCurrentTime() == first.endTime);
    check(machine.getFrameNumber() == 1);
};

auto tAudioCounts = test("Machine/audioFrameCountsSumExactly") = []
{
    auto machine = TestMachine {};
    auto total = 0;
    auto sawShort = false;
    auto sawLong = false;

    for (auto i = 0; i < 1000; ++i)
    {
        auto& frame = machine.runFrame();
        auto count = frame.audio.getNumFrames();

        check(frame.audio.numChannels == 2);
        check(frame.audio.samples.size() == count * 2);
        check(count == 800 || count == 801);

        sawShort = sawShort || count == 800;
        sawLong = sawLong || count == 801;
        total += count;
    }

    // 1000 frames at 60000/1001 Hz are 16.6833... s: 800800 samples.
    check(total == 800'800);
    check(sawShort && sawLong);
};

auto tPicture = test("Machine/pictureHasTheMachineSize") = []
{
    auto machine = TestMachine {};
    auto& frame = machine.runFrame();

    check(frame.picture.getWidth() == 16);
    check(frame.picture.getHeight() == 8);
    check(frame.picture.getPixels().size() == 16 * 8 * 4);
    check(frame.picture.getPixel(3, 0).g == 3);
    check(frame.picture.getPixel(3, 0).a == 255);
};

auto tDeterminism = test("Machine/twoRunsGiveTheSameFrames") = []
{
    auto first = TestMachine {};
    auto second = TestMachine {};

    check(runFrames(first, 30) == runFrames(second, 30));
};

auto tSaveState = test("Machine/loadedStateReplaysTheSameFrames") = []
{
    auto machine = TestMachine {};
    runFrames(machine, 7);

    auto state = machine.saveState();
    auto expected = runFrames(machine, 20);

    auto restored = TestMachine {};
    check(restored.loadState(state));
    check(restored.getFrameNumber() == 7);
    check(restored.cpu.getTotalCycles() > 0);
    check(runFrames(restored, 20) == expected);

    check(machine.loadState(state));
    check(runFrames(machine, 20) == expected);
};

auto tSaveStateContents = test("Machine/stateCarriesRamTimersAndTime") = []
{
    auto machine = TestMachine {};
    runFrames(machine, 3);

    auto restored = TestMachine {};
    check(restored.loadState(machine.saveState()));

    for (auto i = 0; i < machine.ram.size(); ++i)
        check(restored.ram[i] == machine.ram[i]);

    check(restored.bank.getSelected() == machine.bank.getSelected());
    check(restored.flip.getFireTime() == machine.flip.getFireTime());
    check(restored.getScheduler().getCurrentTime()
          == machine.getScheduler().getCurrentTime());
    check(restored.cpu.instructions == machine.cpu.instructions);
};

auto tRefuseOther = test("Machine/refusesAnotherMachinesStateAndGarbage") = []
{
    auto machine = TestMachine {"one"};
    auto other = TestMachine {"two"};

    runFrames(machine, 2);
    auto state = machine.saveState();

    check(!other.loadState(state));
    check(other.getFrameNumber() == 0);
    check(!other.loadState("not json"));
    check(!other.loadState("[1, 2]"));
};
} // namespace
} // namespace MachineTests
