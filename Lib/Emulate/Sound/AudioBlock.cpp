#include "AudioBlock.h"

#include <eacp/Core/Utils/Hash.h>

namespace Emulate
{
std::uint64_t AudioBlock::hash() const noexcept
{
    return eacp::Hashing::fnv1a64({reinterpret_cast<const char*>(samples.data()),
                                   samples.getSize() * sizeof(std::int16_t)});
}

} // namespace Emulate
