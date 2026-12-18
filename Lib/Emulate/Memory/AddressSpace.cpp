#include "AddressSpace.h"

#include "Bank.h"

#include <algorithm>
#include <cassert>
#include <utility>

namespace Emulate
{
namespace
{
// Read only by asserts, as are isValidRange and lengthOf below.
[[maybe_unused]] constexpr int maxAddressBits = 24;

std::uint32_t bitsBelowHighestSet(std::uint32_t value) noexcept
{
    for (auto shift = 1; shift < 32; shift <<= 1)
        value |= value >> shift;

    return value;
}

[[maybe_unused]] bool isValidRange(AddressRange range,
                                   std::uint32_t addressMask) noexcept
{
    if (range.start > range.end || range.end > addressMask)
        return false;

    if ((range.mirror & ~addressMask) != 0)
        return false;

    if (((range.start | range.end) & range.mirror) != 0)
        return false;

    auto varying = bitsBelowHighestSet(range.start ^ range.end);
    return (varying & range.mirror) == 0;
}

[[maybe_unused]] std::uint32_t lengthOf(AddressRange range) noexcept
{
    return range.end - range.start + 1;
}

// Calls function(first, last) for every copy the mirror bits make, starting
// with the range itself.
template <typename Function>
void forEachCopy(AddressRange range, Function&& function)
{
    auto bits = std::uint32_t {0};

    do
    {
        function(range.start | bits, range.end | bits);
        bits = (bits - range.mirror) & range.mirror;
    } while (bits != 0);
}

[[maybe_unused]] bool isWholeWords(AddressRange range) noexcept
{
    return (range.start & 1) == 0 && (range.end & 1) == 1;
}

std::uint16_t wordOf(std::uint8_t high, std::uint8_t low) noexcept
{
    return static_cast<std::uint16_t>((high << 8) | low);
}

// The byte lane an address drives on a 16-bit big-endian bus.
std::uint16_t laneOf(std::uint32_t address) noexcept
{
    return (address & 1) == 0 ? ByteLanes::upper : ByteLanes::lower;
}

std::uint8_t byteInLane(std::uint16_t word, std::uint32_t address) noexcept
{
    return static_cast<std::uint8_t>((address & 1) == 0 ? word >> 8 : word);
}

template <typename Target>
std::uint32_t offsetOf(const Target& target, std::uint32_t address) noexcept
{
    return (address & ~target.mirror) - target.start;
}
} // namespace

AddressSpace::AddressSpace(std::string_view nameToUse, int addressBitsToUse)
    : name(nameToUse)
    , addressBits(addressBitsToUse)
{
    assert(addressBits > 0 && addressBits <= maxAddressBits);

    addressMask = (std::uint32_t {1} << addressBits) - 1;
    pageMask = std::min(addressMask, std::uint32_t {0xFF});
    pageSize = static_cast<int>(pageMask) + 1;

    initialise(reads);
    initialise(writes);

    setUnmappedRead({});
    setUnmappedWrite({});
}

AddressSpace::~AddressSpace()
{
    for (auto* bank: banks)
        bank->detach(*this);
}

template <typename Byte>
void AddressSpace::initialise(Table<Byte>& table)
{
    table.targets.add(Target<Byte> {});
    table.pages.resize(static_cast<int>(addressMask >> pageBits) + 1);
}

void AddressSpace::mapRam(AddressRange range, eacp::Span<std::uint8_t> memory)
{
    assert(static_cast<std::uint32_t>(memory.size()) >= lengthOf(range));

    auto readTarget = Target<const std::uint8_t> {};
    readTarget.kind = TargetKind::memory;
    readTarget.memory = memory.data();
    map(reads, range, readTarget);

    auto writeTarget = Target<std::uint8_t> {};
    writeTarget.kind = TargetKind::memory;
    writeTarget.memory = memory.data();
    map(writes, range, writeTarget);
}

void AddressSpace::mapRom(AddressRange range, eacp::Span<const std::uint8_t> memory)
{
    assert(static_cast<std::uint32_t>(memory.size()) >= lengthOf(range));

    auto readTarget = Target<const std::uint8_t> {};
    readTarget.kind = TargetKind::memory;
    readTarget.memory = memory.data();
    map(reads, range, readTarget);

    ignoreWrites(range);
}

void AddressSpace::mapBank(AddressRange range, Bank& bank, BankAccess access)
{
    assert(bank.getNumEntries() == 0
           || static_cast<std::uint32_t>(bank.getEntrySize()) >= lengthOf(range));

    attachBank(bank);

    auto readTarget = Target<const std::uint8_t> {};
    readTarget.kind = TargetKind::bank;
    readTarget.bank = &bank;
    map(reads, range, readTarget);

    if (access == BankAccess::readOnly)
    {
        ignoreWrites(range);
        return;
    }

    auto writeTarget = Target<std::uint8_t> {};
    writeTarget.kind = TargetKind::bank;
    writeTarget.bank = &bank;
    map(writes, range, writeTarget);
}

void AddressSpace::mapRead(AddressRange range, ReadHandler handler)
{
    auto target = Target<const std::uint8_t> {};
    target.kind = TargetKind::handler;
    target.handler = readHandlers.size();
    readHandlers.add(std::move(handler));
    map(reads, range, target);
}

void AddressSpace::mapWrite(AddressRange range, WriteHandler handler)
{
    auto target = Target<std::uint8_t> {};
    target.kind = TargetKind::handler;
    target.handler = writeHandlers.size();
    writeHandlers.add(std::move(handler));
    map(writes, range, target);
}

void AddressSpace::mapReadWrite(AddressRange range,
                                ReadHandler read,
                                WriteHandler write)
{
    mapRead(range, std::move(read));
    mapWrite(range, std::move(write));
}

void AddressSpace::mapRead16(AddressRange range, Read16Handler handler)
{
    assert(isWholeWords(range));

    auto target = Target<const std::uint8_t> {};
    target.kind = TargetKind::wordHandler;
    target.handler = read16Handlers.size();
    read16Handlers.add(std::move(handler));
    map(reads, range, target);
}

void AddressSpace::mapWrite16(AddressRange range, Write16Handler handler)
{
    assert(isWholeWords(range));

    auto target = Target<std::uint8_t> {};
    target.kind = TargetKind::wordHandler;
    target.handler = write16Handlers.size();
    write16Handlers.add(std::move(handler));
    map(writes, range, target);
}

void AddressSpace::mapReadWrite16(AddressRange range,
                                  Read16Handler read,
                                  Write16Handler write)
{
    mapRead16(range, std::move(read));
    mapWrite16(range, std::move(write));
}

void AddressSpace::ignoreWrites(AddressRange range)
{
    auto target = Target<std::uint8_t> {};
    target.kind = TargetKind::ignored;
    map(writes, range, target);
}

void AddressSpace::unmap(AddressRange range)
{
    map(reads, range, Target<const std::uint8_t> {});
    map(writes, range, Target<std::uint8_t> {});
}

void AddressSpace::setUnmappedRead(ReadHandler handler)
{
    if (!handler)
        handler = [this](std::uint32_t) { return unmappedValue; };

    unmappedRead = std::move(handler);
}

void AddressSpace::setUnmappedWrite(WriteHandler handler)
{
    if (!handler)
        handler = [](std::uint32_t, std::uint8_t) {};

    unmappedWrite = std::move(handler);
}

template <typename Byte>
void AddressSpace::map(Table<Byte>& table, AddressRange range, Target<Byte> target)
{
    assert(isValidRange(range, addressMask));

    target.start = range.start;
    target.mirror = range.mirror;

    auto index = table.targets.size();
    table.targets.add(target);

    forEachCopy(range,
                [&](std::uint32_t first, std::uint32_t last)
                { fill(table, first, last, index); });
}

template <typename Byte>
void AddressSpace::fill(Table<Byte>& table,
                        std::uint32_t first,
                        std::uint32_t last,
                        int target)
{
    for (auto page = first >> pageBits; page <= last >> pageBits; ++page)
    {
        auto pageIndex = static_cast<int>(page);
        auto pageStart = page << pageBits;
        auto pageEnd = pageStart + pageMask;
        auto& entry = table.pages[pageIndex];

        if (first <= pageStart && last >= pageEnd)
        {
            entry.target = target;
            entry.fine = -1;
        }
        else
        {
            if (entry.fine < 0)
            {
                entry.fine = table.fine.size() / pageSize;

                for (auto i = 0; i < pageSize; ++i)
                    table.fine.add(entry.target);
            }

            auto base = entry.fine * pageSize;

            for (auto address = std::max(first, pageStart);
                 address <= std::min(last, pageEnd);
                 ++address)
                table.fine[base + static_cast<int>(address & pageMask)] = target;
        }

        refreshPage(table, pageIndex);
    }
}

template <typename Byte>
void AddressSpace::refreshPage(Table<Byte>& table, int pageIndex) noexcept
{
    auto& entry = table.pages[pageIndex];
    entry.direct = nullptr;

    if (entry.fine >= 0)
        return;

    auto& target = table.targets[entry.target];
    auto offset =
        offsetOf(target, static_cast<std::uint32_t>(pageIndex) << pageBits);

    if (target.kind == TargetKind::memory)
    {
        entry.direct = target.memory + offset;
    }
    else if (target.kind == TargetKind::bank)
    {
        if (auto* current = target.bank->getCurrent())
            entry.direct = current + offset;
    }
}

template <typename Byte>
const AddressSpace::Target<Byte>&
    AddressSpace::targetAt(const Table<Byte>& table,
                           std::uint32_t address) const noexcept
{
    auto& page = table.pages[static_cast<int>(address >> pageBits)];

    if (page.fine < 0)
        return table.targets[page.target];

    auto index =
        table.fine[page.fine * pageSize + static_cast<int>(address & pageMask)];
    return table.targets[index];
}

void AddressSpace::attachBank(Bank& bank)
{
    banks.addIfNotThere(&bank);
    bank.attach(*this);
}

void AddressSpace::refreshBank(Bank& bank) noexcept
{
    auto refreshIn = [this, &bank](auto& table)
    {
        for (auto page = 0; page < table.pages.size(); ++page)
        {
            auto& target = table.targets[table.pages[page].target];

            if (target.kind == TargetKind::bank && target.bank == &bank)
                refreshPage(table, page);
        }
    };

    refreshIn(reads);
    refreshIn(writes);
}

std::uint8_t AddressSpace::readSlow(std::uint32_t address)
{
    auto& target = targetAt(reads, address);
    auto offset = offsetOf(target, address);

    switch (target.kind)
    {
        case TargetKind::memory:
            return target.memory[offset];

        case TargetKind::bank:
            if (auto* current = target.bank->getCurrent())
                return current[offset];
            break;

        case TargetKind::handler:
            return readHandlers[target.handler](offset);

        case TargetKind::wordHandler:
            return byteInLane(read16Handlers[target.handler](offset & ~1u),
                              offset);

        case TargetKind::unmapped:
        case TargetKind::ignored:
            break;
    }

    return unmappedRead(address);
}

std::uint16_t AddressSpace::read16Slow(std::uint32_t address)
{
    if ((address & 1) == 0)
    {
        auto& target = targetAt(reads, address);

        if (target.kind == TargetKind::wordHandler)
            return read16Handlers[target.handler](offsetOf(target, address));
    }

    auto high = read(address);
    return wordOf(high, read(address + 1));
}

void AddressSpace::write16Slow(std::uint32_t address, std::uint16_t value)
{
    if ((address & 1) == 0)
    {
        auto& target = targetAt(writes, address);

        if (target.kind == TargetKind::wordHandler)
        {
            write16Handlers[target.handler](
                offsetOf(target, address), value, ByteLanes::both);
            return;
        }
    }

    write(address, static_cast<std::uint8_t>(value >> 8));
    write(address + 1, static_cast<std::uint8_t>(value));
}

void AddressSpace::mapPeek(AddressRange range, ReadHandler handler)
{
    assert(isValidRange(range, addressMask));
    peekHandlers.add({range, std::move(handler)});
}

std::uint8_t AddressSpace::peek(std::uint32_t address) const
{
    address &= addressMask;

    if (auto* direct = reads.pages[static_cast<int>(address >> pageBits)].direct)
        return direct[address & pageMask];

    auto& target = targetAt(reads, address);
    auto offset = offsetOf(target, address);

    switch (target.kind)
    {
        case TargetKind::memory:
            return target.memory[offset];

        case TargetKind::bank:
            if (auto* current = target.bank->getCurrent())
                return current[offset];
            break;

        case TargetKind::handler:
        case TargetKind::wordHandler:
            for (auto i = peekHandlers.size() - 1; i >= 0; --i)
            {
                auto& peekHandler = peekHandlers[i];
                auto& range = peekHandler.range;
                auto unmirrored = address & ~range.mirror;

                if (unmirrored >= range.start && unmirrored <= range.end)
                    return peekHandler.handler(unmirrored - range.start);
            }
            break;

        case TargetKind::unmapped:
        case TargetKind::ignored:
            break;
    }

    return unmappedValue;
}

std::uint16_t AddressSpace::peek16(std::uint32_t address) const
{
    auto high = peek(address);
    return wordOf(high, peek(address + 1));
}

bool AddressSpace::poke(std::uint32_t address, std::uint8_t value)
{
    address &= addressMask;

    auto& target = targetAt(writes, address);
    auto offset = offsetOf(target, address);

    switch (target.kind)
    {
        case TargetKind::memory:
            target.memory[offset] = value;
            return true;

        case TargetKind::bank:
            if (auto* current = target.bank->getCurrent())
            {
                current[offset] = value;
                return true;
            }
            break;

        case TargetKind::handler:
        case TargetKind::wordHandler:
        case TargetKind::ignored:
        case TargetKind::unmapped:
            break;
    }

    return false;
}

void AddressSpace::writeSlow(std::uint32_t address, std::uint8_t value)
{
    auto& target = targetAt(writes, address);
    auto offset = offsetOf(target, address);

    switch (target.kind)
    {
        case TargetKind::memory:
            target.memory[offset] = value;
            return;

        case TargetKind::bank:
            if (auto* current = target.bank->getCurrent())
            {
                current[offset] = value;
                return;
            }
            break;

        case TargetKind::handler:
            writeHandlers[target.handler](offset, value);
            return;

        case TargetKind::wordHandler:
            write16Handlers[target.handler](
                offset & ~1u, wordOf(value, value), laneOf(offset));
            return;

        case TargetKind::ignored:
            return;

        case TargetKind::unmapped:
            break;
    }

    unmappedWrite(address, value);
}

} // namespace Emulate
