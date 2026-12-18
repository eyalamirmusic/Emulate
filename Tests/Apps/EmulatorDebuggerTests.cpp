// The debugger's emulation side and address handling, without its windows:
// addresses at each space's width, the go-to boxes' parsing, listing starts on
// the 68000's word boundaries, and snapshots of a 24-bit space (copied only
// where it is looked at) beside a 16-bit one (copied whole, as before).

#include <Debugger/DebugAddresses.h>
#include <Debugger/DebugBridge.h>

#include <Emulate/CPU/I8080Processor.h>
#include <Emulate/CPU/M68000Processor.h>
#include <Emulate/Emulate.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace EmulatorDebuggerTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Clock;
using Emulate::DebugBridge;
using Emulate::DebugSnapshot;
using Emulate::DebugViewedAddresses;
using Emulate::disassembleI8080;
using Emulate::disassembleM68000;

namespace DebugAddresses = Emulate::DebugAddresses;

namespace
{
constexpr std::uint32_t ramBase = 0xFF0000;
constexpr std::uint16_t nop = 0x4E71;

// An 8080 on a 16-bit space and a 68000 on a 24-bit one, with ROM from 0 and
// RAM at the top, as on the Technos boards.
class TwoCpuMachine : public Emulate::Machine
{
public:
    TwoCpuMachine()
        : Machine(makeInfo())
    {
        program8.mapRam({0x0000, 0xFFFF}, ram8.getBytes());
        program68.mapRom({0x000000, 0x00FFFF}, rom68);
        program68.mapRam({ramBase, 0xFFFFFF}, ram68.getBytes());

        addDevice(ram8);
        addDevice(ram68);
        addProcessor(cpu8);
        addProcessor(cpu68);
    }

    static Emulate::MachineInfo makeInfo()
    {
        auto info = Emulate::MachineInfo {};
        info.name = "twocpu";
        info.width = 16;
        info.height = 16;
        info.sampleRate = 48'000;
        return info;
    }

    void loadRam68(std::uint32_t address, std::initializer_list<std::uint16_t> words)
    {
        for (auto word: words)
        {
            ram68[static_cast<int>(address++ - ramBase)] = static_cast<std::uint8_t>(word >> 8);
            ram68[static_cast<int>(address++ - ramBase)] = static_cast<std::uint8_t>(word);
        }
    }

    void setPc(Emulate::Processor& cpu, std::uint32_t pc)
    {
        auto registers = cpu.getDebugRegisters();

        for (auto i = 0; i < registers.size(); ++i)
            if (registers[i].name == "PC")
                cpu.setDebugRegister(i, pc);
    }

    Emulate::Ram ram8 {"ram8", 0x10000};
    std::array<std::uint8_t, 0x10000> rom68 {};
    Emulate::Ram ram68 {"ram68", 0x10000};

    AddressSpace program8 {"program8", 16};
    AddressSpace io8 {"io8", 8};
    AddressSpace program68 {"program68", 24};

    Emulate::I8080Processor cpu8 {"cpu8", Clock::fromHz(2'000'000), program8, io8};
    Emulate::M68000Processor cpu68 {"cpu68", Clock::fromHz(8'000'000), program68};
};

const DebugSnapshot& snapshotOf(DebugBridge& bridge)
{
    bridge.runCommands();
    bridge.publishSnapshot();
    auto* snapshot = bridge.takeSnapshot();
    check(snapshot != nullptr);
    return *snapshot;
}

const DebugSnapshot::Space& programSpaceOf(const DebugSnapshot& snapshot, int cpu)
{
    return snapshot.spaces[snapshot.cpus[cpu].programSpace];
}

int copiedBytes(const DebugSnapshot::Space& space)
{
    auto total = 0;

    for (auto& window: space.windows)
        total += window.bytes.size();

    return total;
}
} // namespace

auto tFormat = test("EmulatorDebugger/formatsAddressesAtTheSpaceWidth") = []
{
    check(DebugAddresses::digitsFor(8) == 4);
    check(DebugAddresses::digitsFor(16) == 4);
    check(DebugAddresses::digitsFor(24) == 6);
    check(DebugAddresses::digitsFor(32) == 8);

    check(DebugAddresses::format(0x1234, 16) == "1234");
    check(DebugAddresses::format(0x12, 8) == "0012");
    check(DebugAddresses::format(0xFF0000, 24) == "FF0000");
    check(DebugAddresses::format(0x10, 24) == "000010");
    check(DebugAddresses::format(0xDEADBEEF, 32) == "DEADBEEF");

    check(DebugAddresses::maskFor(16) == 0xFFFF);
    check(DebugAddresses::maskFor(24) == 0xFFFFFF);
    check(DebugAddresses::maskFor(32) == 0xFFFFFFFF);
};

auto tParse = test("EmulatorDebugger/parsesGotoAddresses") = []
{
    check(DebugAddresses::parse("FF0000", 24) == 0xFF0000u);
    check(DebugAddresses::parse("$ff0000", 24) == 0xFF0000u);
    check(DebugAddresses::parse("0x10000", 24) == 0x10000u);
    check(DebugAddresses::parse(" 1234h ", 16) == 0x1234u);
    check(DebugAddresses::parse("c000", 16) == 0xC000u);

    // Past the top of the space, or not an address.
    check(!DebugAddresses::parse("10000", 16));
    check(!DebugAddresses::parse("1000000", 24));
    check(!DebugAddresses::parse("", 24));
    check(!DebugAddresses::parse("$", 24));
    check(!DebugAddresses::parse("12G4", 16));
    check(!DebugAddresses::parse("123456789", 32));
};

auto tAlignment = test("EmulatorDebugger/68000ListingStartsOnWords") = []
{
    // NOPs everywhere: six lines back from FF0020 is FF0014, whether the
    // address asked for is even or odd.
    auto peek = [](std::uint32_t address) -> std::uint8_t
    { return (address & 1) == 0 ? 0x4E : 0x71; };
    auto peekFunction = Emulate::PeekFunction {peek};

    check(DebugAddresses::findListingStart(
              &disassembleM68000, peekFunction, 0xFF0020, 0xFFFFFF, 2)
          == 0xFF0014);
    check(DebugAddresses::findListingStart(
              &disassembleM68000, peekFunction, 0xFF0021, 0xFFFFFF, 2)
          == 0xFF0014);

    // Byte-aligned 8080 code: six NOPs (00) back, as before.
    auto zeros = Emulate::PeekFunction {[](std::uint32_t) -> std::uint8_t { return 0; }};
    check(DebugAddresses::findListingStart(&disassembleI8080, zeros, 0x1000, 0xFFFF, 1)
          == 0x0FFA);
    check(DebugAddresses::findListingStart(&disassembleI8080, zeros, 0x0003, 0xFFFF, 1)
          == 0x0000);
};

auto tSnapshot24 = test("EmulatorDebugger/snapshotsA24BitSpaceWhereLooked") = []
{
    auto machine = TwoCpuMachine {};
    machine.loadRam68(ramBase, {nop, nop, 0x23F9, 0x0012, 0x3456, 0x00FF, 0x8000, nop});
    machine.ram68[0x8000] = 0xA5;
    machine.rom68[0x4000] = 0x5A;
    machine.setPc(machine.cpu68, ramBase);

    auto bridge = DebugBridge {machine};
    bridge.setVisible(true);

    auto& snapshot = snapshotOf(bridge);
    check(snapshot.cpus.size() == 2);
    check(snapshot.cpus[1].pc == ramBase);
    check(snapshot.cpus[1].instructionAlignment == 2);

    auto& space = programSpaceOf(snapshot, 1);
    check(space.addressBits == 24);
    check(space.addressMask == 0xFFFFFF);
    check(!space.isCopiedWhole());

    // Around the PC only, not 16 MB.
    check(space.find(ramBase) == std::uint8_t {0x4E});
    check(space.find(ramBase + 4) == std::uint8_t {0x23});
    check(!space.find(ramBase + 0x8000));
    check(!space.find(0x004000));
    check(copiedBytes(space) < 0x1000, std::to_string(copiedBytes(space)));

    // The listing's address and the memory view's rows, once asked for.
    auto viewed = DebugViewedAddresses {};
    viewed.listingCpu = 1;
    viewed.listingAddress = 0x004000;
    viewed.memorySpace = snapshot.cpus[1].programSpace;
    viewed.memoryStart = ramBase + 0x7F00;
    viewed.memoryLength = 0x200;
    bridge.setViewedAddresses(viewed);

    auto& next = snapshotOf(bridge);
    auto& looked = programSpaceOf(next, 1);
    check(looked.find(0x004000) == std::uint8_t {0x5A});
    check(looked.find(ramBase + 0x8000) == std::uint8_t {0xA5});
    check(looked.find(ramBase + 0x80FF) == std::uint8_t {0x00});
    check(!looked.find(ramBase + 0x8100));
    check(copiedBytes(looked) < 0x2000, std::to_string(copiedBytes(looked)));

    // Readback through peekInto, as the listing decodes it.
    auto peek = Emulate::peekInto(looked);
    check(peek(ramBase + 0x8000) == 0xA5);
    check(peek(0x800000) == 0xFF);
};

auto tListing24 = test("EmulatorDebugger/lists68000CodeAtFF0000") = []
{
    auto machine = TwoCpuMachine {};
    machine.loadRam68(ramBase, {nop, nop, 0x23F9, 0x0012, 0x3456, 0x00FF, 0x8000, nop});
    machine.setPc(machine.cpu68, ramBase + 4);

    auto bridge = DebugBridge {machine};
    bridge.setVisible(true);

    auto& snapshot = snapshotOf(bridge);
    auto& cpu = snapshot.cpus[1];
    auto& space = programSpaceOf(snapshot, 1);
    auto peek = Emulate::peekInto(space);

    // On a word, and decoding from it lands on the PC within the lines
    // shown before it.
    auto start = DebugAddresses::findListingStart(
        cpu.disassembler, peek, cpu.pc, space.addressMask, cpu.instructionAlignment);
    check(start % 2 == 0, DebugAddresses::format(start, 24));
    check(start < cpu.pc, DebugAddresses::format(start, 24));

    auto at = start;
    auto lines = 0;

    while (at < cpu.pc && lines <= DebugAddresses::linesBefore)
    {
        at += static_cast<std::uint32_t>(cpu.disassembler(peek, at).length);
        ++lines;
    }

    check(at == cpu.pc, DebugAddresses::format(at, 24));

    auto first = cpu.disassembler(peek, ramBase);
    check(first.text == "NOP", first.text);
    check(first.length == 2);

    auto move = cpu.disassembler(peek, ramBase + 4);
    check(move.length == 10);
    check(move.text.starts_with("MOVE.L"), move.text);

    auto after = cpu.disassembler(peek, ramBase + 14);
    check(after.text == "NOP", after.text);
    check(DebugAddresses::format(ramBase + 14, space.addressBits) == "FF000E");
};

auto tSnapshot16 = test("EmulatorDebugger/copies16BitSpacesWhole") = []
{
    auto machine = TwoCpuMachine {};
    machine.ram8[0x0000] = 0x3E;
    machine.ram8[0x0001] = 0x12;
    machine.ram8[0xFFFF] = 0x76;

    auto bridge = DebugBridge {machine};
    bridge.setVisible(true);

    // A memory view request changes nothing for a space copied whole.
    auto viewed = DebugViewedAddresses {};
    viewed.memorySpace = 0;
    viewed.memoryStart = 0x100;
    viewed.memoryLength = 0x10;
    bridge.setViewedAddresses(viewed);

    auto& snapshot = snapshotOf(bridge);
    auto& space = programSpaceOf(snapshot, 0);
    check(space.addressBits == 16);
    check(space.isCopiedWhole());
    check(space.windows.size() == 1);
    check(space.find(0xFFFF) == std::uint8_t {0x76});
    check(snapshot.cpus[0].instructionAlignment == 1);

    auto peek = Emulate::peekInto(space);
    auto instruction = snapshot.cpus[0].disassembler(peek, 0);
    check(instruction.length == 2);
    check(DebugAddresses::format(0, space.addressBits) == "0000");

    // Addresses wrap at the space's width, as the 8080 sees them.
    check(peek(0x1FFFF) == 0x76);

    // The 8-bit I/O space is whole too.
    auto io = 0;

    for (auto i = 0; i < snapshot.spaces.size(); ++i)
        if (snapshot.spaces[i].name == "io8")
            io = i;

    check(snapshot.spaces[io].isCopiedWhole());
    check(copiedBytes(snapshot.spaces[io]) == 256);
};
} // namespace EmulatorDebuggerTests
