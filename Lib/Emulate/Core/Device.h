#pragma once

#include <Miro/Reflect.h>

#include <string>
#include <string_view>

namespace Emulate
{
// Anything in a machine with state: a CPU, a sound chip, video hardware, a RAM
// block, a bank, an I/O latch. The name keys the device's part of a save
// state, so it is unique within a machine and stable across releases.
//
// reflect() writes and reads the device's state through Miro. It is virtual
// and hand-written (MIRO_FIELDS inside), since a template reflect cannot be
// overridden; a subclass calls its base's reflect first.
class Device
{
public:
    explicit Device(std::string_view nameToUse);
    virtual ~Device() = default;

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    const std::string& getName() const noexcept { return name; }

    // Power-on or reset-button state. Machine::reset() calls it on every
    // registered device, in registration order.
    virtual void reset() {}

    virtual void reflect(Miro::Reflector& ref);

private:
    std::string name;
};

} // namespace Emulate
