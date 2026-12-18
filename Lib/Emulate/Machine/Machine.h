#pragma once

#include "Frame.h"
#include "MachineInfo.h"
#include "../Core/Scheduler.h"
#include "../Input/Inputs.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace Emulate
{
class DebugViews;
class Device;
class Processor;
class SoundDevice;

// A whole emulated system, run one frame at a time on its own clock. A driver
// derives from it, owns its devices as members, registers them in its
// constructor, and draws the picture in renderPicture(). The frontend and the
// headless runner only use the public side: info, inputs, runFrame(), the
// frame it returns, and save states.
class Machine
{
public:
    explicit Machine(MachineInfo infoToUse);
    virtual ~Machine() = default;

    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    const MachineInfo& getInfo() const noexcept { return info; }

    // Resets every registered device, in registration order. Machine time
    // keeps running, as it does when a reset button is pressed.
    void reset();

    // Runs to the end of the next frame (frame n ends at frameRate.timeOf(n +
    // 1)), mixes its audio and renders its picture.
    const Frame& runFrame();
    const Frame& getFrame() const noexcept { return frame; }

    // runFrame() for a debugger: runs toward the end of the next frame and
    // finishes it there, returning true, unless a debugger break (see
    // Scheduler::requestBreak) stops the machine first. Then it returns false
    // with the machine part way into the frame, and the next call carries on
    // to its end. runFrame() runs through any breaks.
    bool advanceFrame();

    // The processors, in the order the scheduler runs them.
    const eacp::Vector<Processor*>& getProcessors() const noexcept
    {
        return scheduler.getProcessors();
    }

    // What a debugger can show of the machine's video hardware; null for a
    // machine that offers nothing (see DebugViews).
    virtual DebugViews* getDebugViews() noexcept { return nullptr; }
    std::int64_t getFrameNumber() const noexcept { return frameNumber; }

    Inputs& getInputs() noexcept { return inputs; }
    Scheduler& getScheduler() noexcept { return scheduler; }

    // The whole machine state as Miro JSON: the frame number, the scheduler's
    // time and timers, and every registered device keyed by name. Taken and
    // restored between frames.
    std::string saveState();

    // False, with the machine possibly half loaded, if the text is not a
    // state of this machine.
    bool loadState(std::string_view state);

    void reflect(Miro::Reflector& ref);

    static constexpr int stateVersion = 1;

protected:
    // Saved and reset with the machine. Names are unique.
    void addDevice(Device& device);

    // A device that is also run by the scheduler, in the order added.
    void addProcessor(Processor& processor);

    // A device whose samples are mixed into the frame's audio, at `gain` /
    // 256. It renders at the machine's sample rate.
    void addSound(SoundDevice& sound, int gain = 256);

    virtual void renderPicture(Picture& picture);

private:
    struct SoundInput
    {
        SoundDevice* device = nullptr;
        int gain = 256;
    };

    void mixAudio(Time start, Time end);

    MachineInfo info;
    Scheduler scheduler;
    Inputs inputs;
    eacp::Vector<Device*> devices;
    eacp::Vector<SoundInput> sounds;
    eacp::Vector<std::int32_t> mixBuffer;
    Frame frame;
    std::int64_t frameNumber = 0;
};

} // namespace Emulate
