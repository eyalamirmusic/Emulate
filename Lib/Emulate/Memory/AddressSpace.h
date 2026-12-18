#pragma once

#include <eacp/Core/Utils/Containers.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace Emulate
{
class Bank;

// An inclusive address range, plus the address lines the hardware does not
// decode there. Each combination of the `mirror` bits is another copy of the
// range: {0x2000, 0x3FFF, 0x4000} also answers at 0x6000-0x7FFF. Mirror bits
// lie outside the range's own varying bits, and start and end have none set.
struct AddressRange
{
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::uint32_t mirror = 0;
};

// Handlers get the offset into their range (mirror bits removed), so one
// handler body serves every copy. An unmapped handler gets the full address.
using ReadHandler = std::function<std::uint8_t(std::uint32_t offset)>;
using WriteHandler = std::function<void(std::uint32_t offset, std::uint8_t value)>;

// Which byte lanes of a 16-bit bus a write drives. The upper lane is the byte
// at the even address (big-endian). Lane masks are also the bits of the word
// that carry data: keep a register with `reg = (reg & ~mask) | (value & mask)`.
namespace ByteLanes
{
constexpr std::uint16_t upper = 0xFF00;
constexpr std::uint16_t lower = 0x00FF;
constexpr std::uint16_t both = 0xFFFF;
} // namespace ByteLanes

// Word handlers get the byte offset of the word into their range; it is always
// even. A write handler gets the lanes written: a byte write reaches it as
// one lane, with the byte copied into both halves of `value`, as a 68000 bus
// does it.
using Read16Handler = std::function<std::uint16_t(std::uint32_t offset)>;
using Write16Handler = std::function<void(
    std::uint32_t offset, std::uint16_t value, std::uint16_t laneMask)>;

enum class BankAccess
{
    readOnly,
    readWrite
};

// One bus as a CPU sees it, 8 bits wide: a program/data space, or the separate
// I/O port space of an 8080 or Z80. Ranges map to RAM, ROM, banks or handlers;
// a later mapping over the same addresses replaces the earlier one there.
//
// Lookups go through 256-byte pages. A page wholly backed by one block of
// memory (RAM, ROM, the selected entry of a bank) keeps a direct pointer, so
// such reads and writes are an index and a load. Everything else (handlers,
// unmapped space, a page split between mappings) takes a second lookup.
//
// Mapping is for setup and the rare remap; run-time switching goes through
// Bank::select(), which only repoints pages.
//
// A 16-bit CPU (the 68000) uses read16()/write16() as well: big-endian words,
// the even address holding the high byte, memory kept in bus byte order. A
// word within one direct page is two loads. Word handlers (mapRead16 and
// friends) serve board registers; a byte access there reaches them as one
// lane, and a word access over byte handlers, or one that is odd or crosses
// a page, becomes two byte accesses.
class AddressSpace
{
public:
    AddressSpace(std::string_view nameToUse, int addressBits);
    ~AddressSpace();

    AddressSpace(const AddressSpace&) = delete;
    AddressSpace& operator=(const AddressSpace&) = delete;

    void mapRam(AddressRange range, eacp::Span<std::uint8_t> memory);

    // Reads come from `memory`; writes are ignored.
    void mapRom(AddressRange range, eacp::Span<const std::uint8_t> memory);

    void mapBank(AddressRange range,
                 Bank& bank,
                 BankAccess access = BankAccess::readOnly);

    void mapRead(AddressRange range, ReadHandler handler);
    void mapWrite(AddressRange range, WriteHandler handler);
    void mapReadWrite(AddressRange range, ReadHandler read, WriteHandler write);

    // Word handlers. The range starts on an even address and ends on an odd
    // one, so every word in it is whole.
    void mapRead16(AddressRange range, Read16Handler handler);
    void mapWrite16(AddressRange range, Write16Handler handler);
    void mapReadWrite16(AddressRange range,
                        Read16Handler read,
                        Write16Handler write);

    // Writes here do nothing and are not reported as unmapped.
    void ignoreWrites(AddressRange range);

    // Back to unmapped, both ways.
    void unmap(AddressRange range);

    // What an unmapped read returns and what an unmapped write does. By
    // default reads return getUnmappedValue() and writes are dropped.
    void setUnmappedRead(ReadHandler handler);
    void setUnmappedWrite(WriteHandler handler);
    void setUnmappedValue(std::uint8_t value) noexcept { unmappedValue = value; }
    std::uint8_t getUnmappedValue() const noexcept { return unmappedValue; }

    std::uint8_t read(std::uint32_t address)
    {
        address &= addressMask;
        auto& page = reads.pages[static_cast<int>(address >> pageBits)];

        if (page.direct != nullptr)
            return page.direct[address & pageMask];

        return readSlow(address);
    }

    void write(std::uint32_t address, std::uint8_t value)
    {
        address &= addressMask;
        auto& page = writes.pages[static_cast<int>(address >> pageBits)];

        if (page.direct != nullptr)
        {
            page.direct[address & pageMask] = value;
            return;
        }

        writeSlow(address, value);
    }

    // A big-endian word: the byte at `address` is the high one.
    std::uint16_t read16(std::uint32_t address)
    {
        address &= addressMask;
        auto& page = reads.pages[static_cast<int>(address >> pageBits)];
        auto inPage = address & pageMask;

        if (page.direct != nullptr && inPage != pageMask)
            return static_cast<std::uint16_t>((page.direct[inPage] << 8)
                                              | page.direct[inPage + 1]);

        return read16Slow(address);
    }

    void write16(std::uint32_t address, std::uint16_t value)
    {
        address &= addressMask;
        auto& page = writes.pages[static_cast<int>(address >> pageBits)];
        auto inPage = address & pageMask;

        if (page.direct != nullptr && inPage != pageMask)
        {
            page.direct[inPage] = static_cast<std::uint8_t>(value >> 8);
            page.direct[inPage + 1] = static_cast<std::uint8_t>(value);
            return;
        }

        write16Slow(address, value);
    }

    // A debugger's read: the byte a read would see, with no side effects. RAM,
    // ROM and the selected entry of a bank are read directly; no handler runs.
    // Over handlers, the peek handler covering the address answers if one was
    // mapped (mapPeek), and the unmapped value otherwise, as it does for
    // unmapped space.
    std::uint8_t peek(std::uint32_t address) const;

    // A debugger's write: changes RAM, or a bank mapped for writing, directly.
    // ROM, handlers and unmapped space are left alone, and it returns false.
    bool poke(std::uint32_t address, std::uint8_t value);

    // peek() of the two bytes of a big-endian word.
    std::uint16_t peek16(std::uint32_t address) const;

    // What peek() returns over a range of handlers: the latch or register a
    // read there would show. It must not change anything. Ranges map as
    // mapRead's do, the handler gets the offset into its range, and a later
    // one wins where they overlap.
    void mapPeek(AddressRange range, ReadHandler handler);

    const std::string& getName() const noexcept { return name; }
    int getAddressBits() const noexcept { return addressBits; }
    std::uint32_t getAddressMask() const noexcept { return addressMask; }

    static constexpr int pageBits = 8;

private:
    friend class Bank;

    enum class TargetKind
    {
        unmapped,
        ignored,
        memory,
        bank,
        handler,
        wordHandler
    };

    template <typename Byte>
    struct Target
    {
        TargetKind kind = TargetKind::unmapped;
        std::uint32_t start = 0;
        std::uint32_t mirror = 0;
        Byte* memory = nullptr;
        Bank* bank = nullptr;
        int handler = -1;
    };

    template <typename Byte>
    struct Page
    {
        Byte* direct = nullptr;
        int target = 0;
        int fine = -1;
    };

    // Pages for one direction. A page is either uniform (`target`) or split,
    // with a per-byte target index in `fine`. Target 0 is unmapped.
    template <typename Byte>
    struct Table
    {
        eacp::Vector<Target<Byte>> targets;
        eacp::Vector<Page<Byte>> pages;
        eacp::Vector<int> fine;
    };

    template <typename Byte>
    void map(Table<Byte>& table, AddressRange range, Target<Byte> target);

    template <typename Byte>
    void fill(Table<Byte>& table,
              std::uint32_t first,
              std::uint32_t last,
              int target);

    template <typename Byte>
    void refreshPage(Table<Byte>& table, int pageIndex) noexcept;

    template <typename Byte>
    const Target<Byte>& targetAt(const Table<Byte>& table,
                                 std::uint32_t address) const noexcept;

    template <typename Byte>
    void initialise(Table<Byte>& table);

    void attachBank(Bank& bank);
    void refreshBank(Bank& bank) noexcept;

    std::uint8_t readSlow(std::uint32_t address);
    void writeSlow(std::uint32_t address, std::uint8_t value);
    std::uint16_t read16Slow(std::uint32_t address);
    void write16Slow(std::uint32_t address, std::uint16_t value);

    std::string name;
    int addressBits = 16;
    std::uint32_t addressMask = 0xFFFF;
    std::uint32_t pageMask = 0xFF;
    int pageSize = 256;
    std::uint8_t unmappedValue = 0xFF;

    Table<const std::uint8_t> reads;
    Table<std::uint8_t> writes;

    eacp::Vector<ReadHandler> readHandlers;
    eacp::Vector<WriteHandler> writeHandlers;
    eacp::Vector<Read16Handler> read16Handlers;
    eacp::Vector<Write16Handler> write16Handlers;
    ReadHandler unmappedRead;
    WriteHandler unmappedWrite;

    eacp::Vector<Bank*> banks;

    struct PeekHandler
    {
        AddressRange range;
        ReadHandler handler;
    };

    eacp::Vector<PeekHandler> peekHandlers;
};

} // namespace Emulate
