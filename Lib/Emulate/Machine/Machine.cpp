#include "Machine.h"

#include "../CPU/Processor.h"
#include "../Core/Device.h"
#include "../Sound/SoundDevice.h"

#include <algorithm>
#include <cassert>
#include <exception>
#include <limits>

namespace Emulate
{
namespace
{
// The devices as an object keyed by device name.
struct DeviceTable
{
    void reflect(Miro::Reflector& ref)
    {
        for (auto* device: devices)
            ref[device->getName()](*device);
    }

    eacp::Vector<Device*>& devices;
};

std::int16_t clampToSample(std::int32_t value) noexcept
{
    constexpr auto low = std::numeric_limits<std::int16_t>::min();
    constexpr auto high = std::numeric_limits<std::int16_t>::max();
    return static_cast<std::int16_t>(std::clamp<std::int32_t>(value, low, high));
}

bool isStateOf(const Miro::Json::Value& json, const MachineInfo& info)
{
    if (!json.isObject())
        return false;

    auto& object = json.asObject();
    auto* machine = Miro::Json::find(object, "machine");
    auto* version = Miro::Json::find(object, "version");

    return machine != nullptr && version != nullptr && machine->isString()
           && machine->asString() == info.name && version->isInteger()
           && version->asInteger() == Machine::stateVersion;
}
} // namespace

Machine::Machine(MachineInfo infoToUse)
    : info(std::move(infoToUse))
{
    frame.picture.setSize(info.width, info.height);
    frame.audio.sampleRate = info.sampleRate;
    frame.audio.numChannels = info.numChannels;
}

void Machine::addDevice(Device& device)
{
    for (auto* other: devices)
        assert(other->getName() != device.getName());

    devices.add(&device);
}

void Machine::addProcessor(Processor& processor)
{
    addDevice(processor);
    scheduler.addProcessor(processor);
}

void Machine::addSound(SoundDevice& sound, int gain)
{
    assert(sound.getSampleRate() == info.sampleRate);

    addDevice(sound);
    sounds.add({&sound, gain});
}

void Machine::reset()
{
    for (auto* device: devices)
        device->reset();
}

const Frame& Machine::runFrame()
{
    while (!advanceFrame())
    {
    }

    return frame;
}

bool Machine::advanceFrame()
{
    auto start = info.frameRate.timeOf(frameNumber);
    auto end = info.frameRate.timeOf(frameNumber + 1);

    scheduler.runUntil(end);

    if (scheduler.stoppedAtBreak() && scheduler.getSliceTime() < end) [[unlikely]]
        return false;

    frame.number = frameNumber;
    frame.startTime = start;
    frame.endTime = end;

    mixAudio(start, end);
    renderPicture(frame.picture);

    ++frameNumber;
    return true;
}

void Machine::renderPicture(Picture&) {}

void Machine::mixAudio(Time start, Time end)
{
    auto rate = Clock::fromHz(static_cast<std::uint64_t>(info.sampleRate));
    auto numFrames = static_cast<int>(rate.cyclesAt(end) - rate.cyclesAt(start));

    mixBuffer.clear();
    mixBuffer.resize(numFrames, 0);

    for (auto& input: sounds)
    {
        input.device->updateTo(end);

        auto pending = input.device->getPending();
        auto count = std::min(numFrames, pending.size());

        for (auto i = 0; i < count; ++i)
            mixBuffer[i] += pending[i] * input.gain / 256;

        input.device->discardPending(count);
    }

    auto& samples = frame.audio.samples;
    samples.clear();
    samples.reserve(numFrames * info.numChannels);

    for (auto value: mixBuffer)
        for (auto channel = 0; channel < info.numChannels; ++channel)
            samples.add(clampToSample(value));
}

void Machine::reflect(Miro::Reflector& ref)
{
    auto version = stateVersion;
    auto name = info.name;
    auto table = DeviceTable {devices};

    ref["version"](version);
    ref["machine"](name);
    ref["frameNumber"](frameNumber);
    ref["scheduler"](scheduler);
    ref["devices"](table);
}

std::string Machine::saveState()
{
    return Miro::toJSONString(*this);
}

bool Machine::loadState(std::string_view state)
{
    try
    {
        auto json = Miro::Json::parse(state);

        if (!isStateOf(json, info))
            return false;

        Miro::fromJSON(*this, json);
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}

} // namespace Emulate
