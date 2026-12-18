// The debug interface of the four processor adapters: the register list (and
// setting a register through it), the program counter, the flags as letters,
// the disassembler hook and the address spaces.

#include <Emulate/CPU/I8080Processor.h>
#include <Emulate/CPU/M6502Processor.h>
#include <Emulate/CPU/M6809Processor.h>
#include <Emulate/CPU/Z80Processor.h>
#include <Emulate/Emulate.h>

#include <NanoTest/NanoTest.h>

#include <string_view>

namespace ProcessorDebugTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Clock;
using Emulate::Processor;

namespace
{
int indexOf(const Processor& processor, std::string_view name)
{
    auto registers = processor.getDebugRegisters();

    for (auto i = 0; i < registers.size(); ++i)
        if (registers[i].name == name)
            return i;

    return -1;
}

std::uint32_t valueOf(const Processor& processor, std::string_view name)
{
    auto index = indexOf(processor, name);
    return index < 0 ? 0xFFFFFFFF
                     : processor.getDebugRegisters()[index].value;
}

struct Spaces
{
    AddressSpace program {"program", 16};
    AddressSpace io {"io", 8};
};

auto tI8080 = test("ProcessorDebug/i8080ListsAndSetsRegisters") = []
{
    auto spaces = Spaces {};
    auto cpu = Emulate::I8080Processor {"cpu", Clock::fromHz(1'000'000), spaces.program, spaces.io};

    check(cpu.getDebugRegisters().size() == 11);
    check(cpu.setDebugRegister(indexOf(cpu, "PC"), 0x1234));
    check(cpu.getProgramCounter() == 0x1234);
    check(cpu.setDebugRegister(indexOf(cpu, "B"), 0x1FF));
    check(cpu.getRegisters().b == 0xFF);
    check(!cpu.setDebugRegister(99, 0));

    cpu.getRegisters().f = 0xC3;
    check(cpu.getFlagsText() == "SZ-.-.-C", cpu.getFlagsText());

    check(cpu.getDisassembler() == &Emulate::disassembleI8080);
    check(cpu.getAddressSpaces().size() == 2);
    check(cpu.getAddressSpaces()[0] == &spaces.program);
};

auto tZ80 = test("ProcessorDebug/z80ListsAndSetsRegisters") = []
{
    auto spaces = Spaces {};
    auto cpu = Emulate::Z80Processor {"cpu", Clock::fromHz(1'000'000), spaces.program, spaces.io};

    check(cpu.setDebugRegister(indexOf(cpu, "HL"), 0xBEEF));
    check(cpu.getRegisters().h == 0xBE && cpu.getRegisters().l == 0xEF);
    check(cpu.setDebugRegister(indexOf(cpu, "IX"), 0x4000));
    check(valueOf(cpu, "IX") == 0x4000);
    check(valueOf(cpu, "AF'") == 0xFFFF);

    cpu.getRegisters().f = 0x41;
    check(cpu.getFlagsText() == ".Z.....C", cpu.getFlagsText());
    check(cpu.getDisassembler() == &Emulate::disassembleZ80);
    check(cpu.getAddressSpaces()[1] == &spaces.io);
};

auto tM6502 = test("ProcessorDebug/m6502ListsAndSetsRegisters") = []
{
    auto spaces = Spaces {};
    auto cpu = Emulate::M6502Processor {"cpu", Clock::fromHz(1'000'000), spaces.program};

    check(cpu.getDebugRegisters().size() == 6);
    check(cpu.setDebugRegister(indexOf(cpu, "X"), 0x42));
    check(cpu.getRegisters().x == 0x42);

    cpu.getRegisters().p = 0xA4;
    check(cpu.getFlagsText() == "N.-..I..", cpu.getFlagsText());
    check(cpu.getDisassembler() == &Emulate::disassembleM6502);
    check(cpu.getAddressSpaces().size() == 1);
};

auto tM6809 = test("ProcessorDebug/m6809ListsAndSetsRegisters") = []
{
    auto spaces = Spaces {};
    auto cpu = Emulate::M6809Processor {"cpu", Clock::fromHz(1'000'000), spaces.program};

    check(cpu.setDebugRegister(indexOf(cpu, "D"), 0x1234));
    check(cpu.getRegisters().a == 0x12 && cpu.getRegisters().b == 0x34);
    check(valueOf(cpu, "A") == 0x12);
    check(cpu.setDebugRegister(indexOf(cpu, "PC"), 0xC000));
    check(cpu.getProgramCounter() == 0xC000);

    cpu.getRegisters().cc = 0x50;
    check(cpu.getFlagsText() == ".F.I....", cpu.getFlagsText());
    check(cpu.getDisassembler() == &Emulate::disassembleM6809);
};
} // namespace
} // namespace ProcessorDebugTests
