#include "Bank.h"

#include "AddressSpace.h"

#include <cassert>

namespace Emulate
{
Bank::Bank(std::string_view name)
    : Device(name)
{
}

int Bank::addEntry(eacp::Span<std::uint8_t> memory)
{
    assert(entries.empty() || memory.size() >= getEntrySize());
    entries.add(memory);
    notifySpaces();
    return entries.size() - 1;
}

void Bank::select(int index)
{
    assert(index >= 0 && index < entries.size());

    if (index == selected)
        return;

    selected = index;
    notifySpaces();
}

std::uint8_t* Bank::getCurrent() const noexcept
{
    if (entries.empty())
        return nullptr;

    return entries[selected].data();
}

int Bank::getEntrySize() const noexcept
{
    if (entries.empty())
        return 0;

    return entries[0].size();
}

void Bank::reflect(Miro::Reflector& ref)
{
    auto index = selected;
    ref["selected"](index);

    if (ref.isLoading() && index >= 0 && index < entries.size())
    {
        selected = index;
        notifySpaces();
    }
}

void Bank::attach(AddressSpace& space)
{
    spaces.addIfNotThere(&space);
}

void Bank::detach(AddressSpace& space) noexcept
{
    spaces.removeAllMatches(&space);
}

void Bank::notifySpaces()
{
    for (auto* space: spaces)
        space->refreshBank(*this);
}

} // namespace Emulate
