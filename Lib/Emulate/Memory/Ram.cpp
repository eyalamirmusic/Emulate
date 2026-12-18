#include "Ram.h"

#include <eacp/Core/Utils/Base64.h>

#include <algorithm>
#include <cstring>
#include <string>

namespace Emulate
{
Ram::Ram(std::string_view name, int size, std::uint8_t fillValue)
    : Device(name)
{
    bytes.resize(size, fillValue);
}

void Ram::fill(std::uint8_t value) noexcept
{
    std::fill(bytes.begin(), bytes.end(), value);
}

void Ram::reflect(Miro::Reflector& ref)
{
    reflectBytes(ref, "bytes", getBytes());
}

void reflectBytes(Miro::Reflector& ref,
                  std::string_view key,
                  eacp::Span<std::uint8_t> bytes)
{
    if (ref.isSaving())
    {
        auto view = std::string_view {reinterpret_cast<const char*>(bytes.data()),
                                      static_cast<std::size_t>(bytes.size())};
        auto text = eacp::Base64::encode(view);
        ref[key](text);
        return;
    }

    auto text = std::string {};
    ref[key](text);

    auto decoded = eacp::Base64::decode(text);

    if (!decoded || decoded->size() != static_cast<std::size_t>(bytes.size()))
        return;

    std::memcpy(bytes.data(), decoded->data(), decoded->size());
}

} // namespace Emulate
