// AddressSpace and Bank: RAM and ROM on the direct-pointer path, handlers
// with range offsets, mirroring, ranges that split a page, later mappings
// replacing earlier ones, bank switching, and what unmapped addresses do.

#include <Emulate/Memory/AddressSpace.h>
#include <Emulate/Memory/Bank.h>
#include <Emulate/Memory/Ram.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>

namespace AddressSpaceTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Bank;
using Emulate::BankAccess;
using Emulate::Ram;

namespace
{
struct Access
{
    bool operator==(const Access&) const = default;

    std::uint32_t address = 0;
    std::uint8_t value = 0;
};

auto tRam = test("AddressSpace/ramReadsBackWhatWasWritten") = []
{
    auto space = AddressSpace {"program", 16};
    auto ram = Ram {"ram", 0x400};

    space.mapRam({0x2000, 0x23FF}, ram.getBytes());
    space.write(0x2000, 0x11);
    space.write(0x23FF, 0x22);

    check(space.read(0x2000) == 0x11);
    check(space.read(0x23FF) == 0x22);
    check(ram[0] == 0x11);
    check(ram[0x3FF] == 0x22);
};

auto tRom = test("AddressSpace/romIgnoresWrites") = []
{
    auto rom = std::array<std::uint8_t, 256> {};
    rom[5] = 0xAB;

    auto space = AddressSpace {"program", 16};
    space.mapRom({0x0000, 0x00FF}, rom);
    space.write(0x0005, 0x00);

    check(space.read(0x0005) == 0xAB);
    check(rom[5] == 0xAB);
};

auto tHandlers = test("AddressSpace/handlersGetTheOffsetIntoTheirRange") = []
{
    auto space = AddressSpace {"program", 16};
    auto writes = eacp::Vector<Access> {};

    space.mapReadWrite(
        {0x5000, 0x5003},
        [](std::uint32_t offset)
        { return static_cast<std::uint8_t>(0x40 + offset); },
        [&](std::uint32_t offset, std::uint8_t value)
        { writes.add({offset, value}); });

    check(space.read(0x5000) == 0x40);
    check(space.read(0x5003) == 0x43);

    space.write(0x5002, 0x99);
    check(writes.size() == 1);
    check(writes[0] == Access {2, 0x99});
};

auto tSplitPage = test("AddressSpace/smallRangesShareAPageWithMemory") = []
{
    auto space = AddressSpace {"program", 16};
    auto ram = Ram {"ram", 0x100};

    space.mapRam({0x5000, 0x50FF}, ram.getBytes());
    space.mapRead({0x5010, 0x5011},
                  [](std::uint32_t offset)
                  { return static_cast<std::uint8_t>(0xE0 + offset); });

    space.write(0x500F, 0x12);
    space.write(0x5012, 0x34);
    space.write(0x5010, 0x56);

    check(space.read(0x500F) == 0x12);
    check(space.read(0x5012) == 0x34);
    check(space.read(0x5010) == 0xE0);
    check(space.read(0x5011) == 0xE1);
    check(ram[0x10] == 0x56);
};

auto tMirrorRam = test("AddressSpace/mirroredRamIsOneBlock") = []
{
    auto space = AddressSpace {"program", 16};
    auto ram = Ram {"ram", 0x400};

    space.mapRam({0x2000, 0x23FF, 0xC000}, ram.getBytes());
    space.write(0x2001, 0x77);

    check(space.read(0x6001) == 0x77);
    check(space.read(0xA001) == 0x77);
    check(space.read(0xE001) == 0x77);
    check(space.read(0x3001) == 0xFF);

    space.write(0xE3FF, 0x55);
    check(ram[0x3FF] == 0x55);
};

auto tMirrorHandler = test("AddressSpace/mirroredHandlerSeesTheSameOffsets") = []
{
    auto space = AddressSpace {"program", 16};
    auto offsets = eacp::Vector<std::uint32_t> {};

    space.mapRead({0x4000, 0x4003, 0x00F0},
                  [&](std::uint32_t offset)
                  {
                      offsets.add(offset);
                      return std::uint8_t {0};
                  });

    space.read(0x4001);
    space.read(0x4011);
    space.read(0x40F3);

    check(offsets.size() == 3);
    check(offsets[0] == 1);
    check(offsets[1] == 1);
    check(offsets[2] == 3);
    check(space.read(0x4004) == 0xFF);
};

auto tOverride = test("AddressSpace/laterMappingsReplaceEarlierOnes") = []
{
    auto space = AddressSpace {"program", 16};
    auto ram = Ram {"ram", 0x1000};

    space.mapRam({0x0000, 0x0FFF}, ram.getBytes());
    space.mapRead({0x0800, 0x08FF},
                  [](std::uint32_t) { return std::uint8_t {0x5A}; });

    ram[0x0800] = 0x01;
    ram[0x0900] = 0x02;

    check(space.read(0x0800) == 0x5A);
    check(space.read(0x0900) == 0x02);

    space.unmap({0x0900, 0x09FF});
    check(space.read(0x0900) == 0xFF);
};

auto tUnmapped = test("AddressSpace/unmappedAccessesGoToTheirHandlers") = []
{
    auto space = AddressSpace {"program", 16};
    auto writes = eacp::Vector<Access> {};

    check(space.read(0x1234) == 0xFF);

    space.setUnmappedValue(0x00);
    check(space.read(0x1234) == 0x00);

    space.setUnmappedRead([](std::uint32_t address)
                          { return static_cast<std::uint8_t>(address >> 8); });
    space.setUnmappedWrite([&](std::uint32_t address, std::uint8_t value)
                           { writes.add({address, value}); });

    check(space.read(0x1234) == 0x12);

    space.ignoreWrites({0x8000, 0x8FFF});
    space.write(0x8000, 1);
    space.write(0x9000, 2);

    check(writes.size() == 1);
    check(writes[0] == Access {0x9000, 2});
};

auto tWrap = test("AddressSpace/addressesWrapAtTheBusWidth") = []
{
    auto space = AddressSpace {"program", 16};
    auto ram = Ram {"ram", 0x100};

    space.mapRam({0x0000, 0x00FF}, ram.getBytes());
    space.write(0x10005, 0x42);

    check(ram[5] == 0x42);
    check(space.read(0x5) == 0x42);
};

auto tPorts = test("AddressSpace/eightBitPortSpaceWorks") = []
{
    auto ports = AddressSpace {"io", 8};
    auto latch = std::uint8_t {0};

    ports.mapWrite({0x03, 0x03},
                   [&](std::uint32_t, std::uint8_t value) { latch = value; });
    ports.mapRead({0x01, 0x01}, [](std::uint32_t) { return std::uint8_t {0x81}; });

    ports.write(0x03, 0x2C);
    check(latch == 0x2C);
    check(ports.read(0x01) == 0x81);
    check(ports.read(0x02) == 0xFF);
    check(ports.getAddressMask() == 0xFF);
};

auto tBank = test("AddressSpace/bankSelectSwitchesWhatIsMapped") = []
{
    auto romA = std::array<std::uint8_t, 0x2000> {};
    auto romB = std::array<std::uint8_t, 0x2000> {};
    romA[0x10] = 0xAA;
    romB[0x10] = 0xBB;

    auto bank = Bank {"bank"};
    bank.addEntry(romA);
    bank.addEntry(romB);

    auto space = AddressSpace {"program", 16};
    space.mapBank({0x8000, 0x9FFF}, bank);

    check(space.read(0x8010) == 0xAA);

    bank.select(1);
    check(space.read(0x8010) == 0xBB);

    space.write(0x8010, 0x00);
    check(romB[0x10] == 0xBB);

    bank.select(0);
    check(space.read(0x8010) == 0xAA);
};

auto tBankWritable = test("AddressSpace/writableBankWritesTheSelectedEntry") = []
{
    auto pageA = Ram {"pageA", 0x100};
    auto pageB = Ram {"pageB", 0x100};

    auto bank = Bank {"pages"};
    bank.addEntry(pageA.getBytes());
    bank.addEntry(pageB.getBytes());

    auto space = AddressSpace {"program", 16};
    space.mapBank({0xC000, 0xC0FF, 0x0F00}, bank, BankAccess::readWrite);

    space.write(0xC001, 0x11);
    bank.select(1);
    space.write(0xC101, 0x22);

    check(pageA[1] == 0x11);
    check(pageB[1] == 0x22);
    check(space.read(0xCF01) == 0x22);
};

auto tBankOutlivesSpace = test("AddressSpace/bankSurvivesItsSpace") = []
{
    auto rom = std::array<std::uint8_t, 0x100> {};
    auto bank = Bank {"bank"};
    bank.addEntry(rom);
    bank.addEntry(rom);

    {
        auto space = AddressSpace {"program", 16};
        space.mapBank({0x0000, 0x00FF}, bank);
    }

    bank.select(1);
    check(bank.getSelected() == 1);
};
} // namespace
} // namespace AddressSpaceTests
