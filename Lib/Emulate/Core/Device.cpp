#include "Device.h"

namespace Emulate
{
Device::Device(std::string_view nameToUse)
    : name(nameToUse)
{
}

void Device::reflect(Miro::Reflector&) {}

} // namespace Emulate
