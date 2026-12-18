// AddressSpace::peek and poke: a debugger reads RAM, ROM and banks as a CPU
// would, but never runs a handler (a read that acknowledges an interrupt or
// resets a watchdog must not happen because a memory window is open); handler
// ranges answer with their peek handler or the unmapped value. Poke changes
// RAM and writable banks only.

#include <Emulate/Memory/AddressSpace.h>
#include <Emulate/Memory/Bank.h>
#include <Emulate/Memory/Ram.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>

namespace PeekTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Bank;
using Emulate::BankAccess;
using Emulate::Ram;

namespace
{
auto tMemory = test("AddressSpace/peekReadsRamRomAndBanks") = []
{
    auto rom = std::array<std::uint8_t, 0x100> {};
    rom[0x10] = 0xAB;

    auto ram = Ram {"ram", 0x100};
    ram[0x20] = 0xCD;

    auto first = std::array<std::uint8_t, 0x100> {};
    auto second = std::array<std::uint8_t, 0x100> {};
    first[5] = 0x11;
    second[5] = 0x22;

    auto bank = Bank {"bank"};
    bank.addEntry(first);
    bank.addEntry(second);

    auto space = AddressSpace {"program", 16};
    space.mapRom({0x0000, 0x00FF}, rom);
    space.mapRam({0x2000, 0x20FF, 0x0100}, ram.getBytes());
    space.mapBank({0x8000, 0x80FF}, bank);

    check(space.peek(0x0010) == 0xAB);
    check(space.peek(0x2020) == 0xCD);
    check(space.peek(0x2120) == 0xCD);
    check(space.peek(0x8005) == 0x11);

    bank.select(1);
    check(space.peek(0x8005) == 0x22);
};

auto tSplitPage = test("AddressSpace/peekReadsMemoryOnASplitPage") = []
{
    auto ram = Ram {"ram", 0x10};
    ram[3] = 0x42;

    auto reads = 0;
    auto space = AddressSpace {"program", 16};
    space.mapRam({0x1000, 0x100F}, ram.getBytes());
    space.mapRead({0x1010, 0x1010},
                  [&](std::uint32_t)
                  {
                      ++reads;
                      return std::uint8_t {0x99};
                  });

    check(space.peek(0x1003) == 0x42);
    check(space.peek(0x1010) == 0xFF);
    check(reads == 0);
};

auto tHandlers = test("AddressSpace/peekNeverRunsAHandler") = []
{
    auto reads = 0;
    auto unmappedReads = 0;

    auto space = AddressSpace {"program", 16};
    space.setUnmappedValue(0x5A);
    space.mapRead({0x5000, 0x50FF},
                  [&](std::uint32_t)
                  {
                      ++reads;
                      return std::uint8_t {0x01};
                  });
    space.setUnmappedRead(
        [&](std::uint32_t)
        {
            ++unmappedReads;
            return std::uint8_t {0x02};
        });

    check(space.peek(0x5000) == 0x5A);
    check(space.peek(0x9000) == 0x5A);
    check(reads == 0);
    check(unmappedReads == 0);

    check(space.read(0x5000) == 0x01);
    check(reads == 1);
};

auto tPeekHandlers = test("AddressSpace/peekHandlersAnswerForHandlerRanges") = []
{
    auto latch = std::uint8_t {0x77};
    auto reads = 0;

    auto space = AddressSpace {"io", 8};
    space.mapRead({0x00, 0x07, 0xF8},
                  [&](std::uint32_t)
                  {
                      ++reads;
                      return latch;
                  });
    space.mapPeek({0x00, 0x07, 0xF8},
                  [&](std::uint32_t offset)
                  { return static_cast<std::uint8_t>(latch + offset); });

    check(space.peek(0x00) == 0x77);
    check(space.peek(0x03) == 0x7A);
    check(space.peek(0x4B) == 0x7A);
    check(reads == 0);
};

auto tLaterPeekHandlersWin = test("AddressSpace/laterPeekHandlersWin") = []
{
    auto space = AddressSpace {"io", 8};
    space.mapRead({0x00, 0x0F}, [](std::uint32_t) { return std::uint8_t {0}; });
    space.mapPeek({0x00, 0x0F}, [](std::uint32_t) { return std::uint8_t {1}; });
    space.mapPeek({0x08, 0x0F}, [](std::uint32_t) { return std::uint8_t {2}; });

    check(space.peek(0x07) == 1);
    check(space.peek(0x08) == 2);
};

auto tPoke = test("AddressSpace/pokeChangesOnlyRamAndWritableBanks") = []
{
    auto rom = std::array<std::uint8_t, 0x100> {};
    auto ram = Ram {"ram", 0x100};
    auto bankMemory = std::array<std::uint8_t, 0x100> {};
    auto writes = 0;

    auto bank = Bank {"bank"};
    bank.addEntry(bankMemory);

    auto space = AddressSpace {"program", 16};
    space.mapRom({0x0000, 0x00FF}, rom);
    space.mapRam({0x2000, 0x20FF}, ram.getBytes());
    space.mapBank({0x8000, 0x80FF}, bank, BankAccess::readWrite);
    space.mapWrite({0x5000, 0x5000},
                   [&](std::uint32_t, std::uint8_t) { ++writes; });

    check(space.poke(0x2010, 0x12));
    check(ram[0x10] == 0x12);

    check(space.poke(0x8001, 0x34));
    check(bankMemory[1] == 0x34);

    check(!space.poke(0x0001, 0x56));
    check(rom[1] == 0);

    check(!space.poke(0x5000, 0x78));
    check(!space.poke(0x9000, 0x78));
    check(writes == 0);
};
} // namespace
} // namespace PeekTests
