#pragma once

#include "../Core/Device.h"

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>

namespace Emulate
{
class AddressSpace;

// A window that shows one of several equally sized blocks of memory, chosen at
// run time: banked ROM, paged RAM. Map it with AddressSpace::mapBank(); each
// select() repoints the mapped pages, so reads and writes through a bank stay
// on the address space's fast path. The selection is saved; the blocks are
// not (they are ROM, or RAM saved as its own device).
//
// A bank outlives every address space it is mapped into.
class Bank : public Device
{
public:
    explicit Bank(std::string_view name);

    // Adds a block and returns its index. Every block is at least as large
    // as the ranges the bank is mapped over.
    int addEntry(eacp::Span<std::uint8_t> memory);

    void select(int index);
    int getSelected() const noexcept { return selected; }
    int getNumEntries() const noexcept { return entries.size(); }

    std::uint8_t* getCurrent() const noexcept;
    int getEntrySize() const noexcept;

    void reflect(Miro::Reflector& ref) override;

private:
    friend class AddressSpace;

    void attach(AddressSpace& space);
    void detach(AddressSpace& space) noexcept;
    void notifySpaces();

    eacp::Vector<eacp::Span<std::uint8_t>> entries;
    eacp::Vector<AddressSpace*> spaces;
    int selected = 0;
};

} // namespace Emulate
