#include "AudioOutput.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <cmath>

namespace Emulate
{
namespace
{
constexpr float sampleScale = 1.f / 32768.f;

// The largest frame a push converts at once: a second of audio, far more than
// any machine's frame holds.
int maxFramesPerPush(const MachineInfo& info)
{
    return std::max(info.sampleRate, 1);
}
} // namespace

AudioOutput::AudioOutput(const MachineInfo& info)
{
    pushScratch.setSize(info.numChannels, maxFramesPerPush(info));
    isOpen = open(info);
}

AudioOutput::~AudioOutput()
{
    isOpen = false;
    devices.stop();
}

bool AudioOutput::open(const MachineInfo& info)
{
    auto config = devices.getDefaultOutputConfig();
    auto numChannels = config.getOutputChannels();

    if (numChannels <= 0)
    {
        eacp::Console::printError("No audio output device");
        return false;
    }

    auto requestedRate = config.sampleRate > 0 ? config.sampleRate : info.sampleRate;
    prepare(info, requestedRate, numChannels);

    auto error = devices.start(config, [this](auto& callback) { render(callback); });

    if (error != MakeASound::Error::NoError)
    {
        eacp::Console::printError(eacp::Strings::format(
            "No audio output: {}", MakeASound::getErrorMessage(error)));
        return false;
    }

    // The device may run at another rate than its default config said. Nothing
    // pushes yet, so the stream can be prepared again with the device stopped.
    auto actualRate = devices.getStreamSampleRate();

    if (actualRate > 0 && actualRate != requestedRate)
    {
        devices.stop();
        prepare(info, actualRate, numChannels);
        error = devices.start(config, [this](auto& callback) { render(callback); });
    }

    if (error != MakeASound::Error::NoError)
        return false;

    eacp::Console::printError(eacp::Strings::format(
        "audio: {} Hz from the machine to {} Hz, {} channels on the device",
        info.sampleRate,
        devices.getStreamSampleRate(),
        numChannels));
    return true;
}

void AudioOutput::prepare(const MachineInfo& info, int outputRate, int numChannels)
{
    auto spec = MakeASound::AudioSync::SyncedStream::Spec {};
    spec.inputRate = info.sampleRate;
    spec.outputRate = outputRate;
    spec.numChannels = numChannels;
    spec.dcBlockerHz = 5.0;

    stream.prepare(spec);
}

void AudioOutput::push(const AudioBlock& block) noexcept
{
    if (!isOpen.load(std::memory_order_acquire))
        return;

    auto numFrames = std::min(block.getNumFrames(), pushScratch.getNumSamples());
    auto numChannels = std::min(block.numChannels, pushScratch.getNumChannels());

    if (numFrames <= 0 || numChannels <= 0)
        return;

    auto input = pushScratch.getSubBuffer(0, numFrames);

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        auto destination = input.getChannel(channel);

        for (auto frame = 0; frame < numFrames; ++frame)
            destination[frame] =
                static_cast<float>(
                    block.samples[frame * block.numChannels + channel])
                * sampleScale;
    }

    stream.push(input.getChannelSubset(0, numChannels));
}

void AudioOutput::render(MakeASound::AudioCallbackInfo& info) noexcept
{
    auto output = info.getOutput();
    auto& spec = stream.getSpec();

    if (info.dirty)
        hasMismatch = info.sampleRate != static_cast<int>(spec.outputRate)
                      || output.getNumChannels() != spec.numChannels;

    if (hasMismatch.load(std::memory_order_relaxed))
    {
        output.clear();
        return;
    }

    stream.pull(output);
}

AudioOutput::Status AudioOutput::getStatus() const noexcept
{
    auto status = Status {};
    status.isRunning = isOpen.load() && !hasMismatch.load();

    if (!status.isRunning)
        return status;

    auto limit = stream.getSpec().controller.maxDeviation;

    status.underruns = stream.getUnderruns();
    status.droppedFrames = stream.getDroppedFrames();
    status.ratioAdjust = stream.getRatioAdjust();
    status.isAtRateLimit = std::abs(status.ratioAdjust - 1.0) >= limit * 0.999;
    status.fillLevel = stream.getFillLevel();
    return status;
}

int AudioOutput::getFramesWanted() const noexcept
{
    if (!isOpen.load(std::memory_order_acquire)
        || hasMismatch.load(std::memory_order_relaxed))
        return 0;

    return stream.getTargetFrames() - stream.getNumReady();
}

void AudioOutput::setPacedByAudio(bool isPacedByAudio) noexcept
{
    stream.setRateControlEnabled(!isPacedByAudio);
}
} // namespace Emulate
