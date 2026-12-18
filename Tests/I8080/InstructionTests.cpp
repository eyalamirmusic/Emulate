#include "Common.h"

namespace I8080InstructionTests
{
using namespace nano;
using namespace I8080Testing;
using namespace Emulate::CPU;

int cyclesOf(std::initializer_list<std::uint8_t> program)
{
    auto machine = Machine {program};
    machine.cpu.registers.setHL(0x2000);
    return machine.cpu.step();
}

int cyclesWithFlags(std::initializer_list<std::uint8_t> program, std::uint8_t flags)
{
    auto machine = Machine {program};
    machine.cpu.registers.f = flags;
    return machine.cpu.step();
}

auto tBasicCycles = test("I8080/Cycles/datasheet counts") = []
{
    check(cyclesOf({0x00}) == 4);
    check(cyclesOf({0x41}) == 5);
    check(cyclesOf({0x46}) == 7);
    check(cyclesOf({0x70}) == 7);
    check(cyclesOf({0x36, 0x12}) == 10);
    check(cyclesOf({0x34}) == 10);
    check(cyclesOf({0x21, 0x00, 0x10}) == 10);
    check(cyclesOf({0x32, 0x00, 0x10}) == 13);
    check(cyclesOf({0x2A, 0x00, 0x10}) == 16);
    check(cyclesOf({0xE3}) == 18);
    check(cyclesOf({0xEB}) == 4);
    check(cyclesOf({0x09}) == 10);
    check(cyclesOf({0x03}) == 5);
    check(cyclesOf({0x86}) == 7);
    check(cyclesOf({0xC6, 0x01}) == 7);
    check(cyclesOf({0xCD, 0x00, 0x10}) == 17);
    check(cyclesOf({0xC9}) == 10);
    check(cyclesOf({0xC5}) == 11);
    check(cyclesOf({0xF1}) == 10);
    check(cyclesOf({0xFF}) == 11);
    check(cyclesOf({0xE9}) == 5);
    check(cyclesOf({0xF9}) == 5);
    check(cyclesOf({0xD3, 0x01}) == 10);
    check(cyclesOf({0xDB, 0x01}) == 10);
    check(cyclesOf({0x76}) == 7);
    check(cyclesOf({0x27}) == 4);
};

auto tConditionalCycles = test("I8080/Cycles/conditional call and return") = []
{
    auto zero = I8080Flags::zero;
    auto none = std::uint8_t {0};

    check(cyclesWithFlags({0xCC, 0x00, 0x10}, zero) == 17);
    check(cyclesWithFlags({0xCC, 0x00, 0x10}, none) == 11);
    check(cyclesWithFlags({0xC8}, zero) == 11);
    check(cyclesWithFlags({0xC8}, none) == 5);
    check(cyclesWithFlags({0xCA, 0x00, 0x10}, zero) == 10);
    check(cyclesWithFlags({0xCA, 0x00, 0x10}, none) == 10);
};

auto tUndocumentedAliases =
    test("I8080/Undocumented opcodes alias documented ones") = []
{
    for (auto opcode: {0x08, 0x10, 0x18, 0x20, 0x28, 0x30, 0x38})
    {
        auto machine = Machine {static_cast<std::uint8_t>(opcode)};
        check(machine.cpu.step() == 4);
        check(machine.cpu.registers.pc == 1);
    }

    auto jump = Machine {0xCB, 0x34, 0x12};
    check(jump.cpu.step() == 10);
    check(jump.cpu.registers.pc == 0x1234);

    for (auto opcode: {0xDD, 0xED, 0xFD})
    {
        auto machine = Machine {static_cast<std::uint8_t>(opcode), 0x00, 0x30};
        check(machine.cpu.step() == 17);
        check(machine.cpu.registers.pc == 0x3000);
        check(machine.cpu.registers.sp == 0xEFFE);
        check(machine.bus.memory[0xEFFE] == 0x03);

        machine.bus.memory[0x3000] = 0xD9;
        check(machine.cpu.step() == 10);
        check(machine.cpu.registers.pc == 0x0003);
    }
};

auto tAddFlags = test("I8080/Flags/ADD sets carry, aux carry, zero and parity") = []
{
    auto machine = Machine {0xC6, 0x01, 0xC6, 0x01};
    machine.cpu.registers.a = 0xFF;
    machine.cpu.step();

    check(machine.cpu.registers.a == 0x00);
    check(hasFlag(machine.cpu, I8080Flags::zero));
    check(hasFlag(machine.cpu, I8080Flags::carry));
    check(hasFlag(machine.cpu, I8080Flags::auxCarry));
    check(hasFlag(machine.cpu, I8080Flags::parity));
    check(!hasFlag(machine.cpu, I8080Flags::sign));

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x01);
    check(machine.cpu.registers.f == I8080Flags::alwaysOne);
};

auto tAdcUsesCarry = test("I8080/Flags/ADC adds the carry in") = []
{
    auto machine = Machine {0x37, 0xCE, 0x0E};
    machine.cpu.registers.a = 0x01;
    machine.cpu.step();
    machine.cpu.step();

    check(machine.cpu.registers.a == 0x10);
    check(hasFlag(machine.cpu, I8080Flags::auxCarry));
    check(!hasFlag(machine.cpu, I8080Flags::carry));
};

auto tSubFlags = test("I8080/Flags/SUB borrows into carry") = []
{
    auto machine = Machine {0xD6, 0x01};
    machine.cpu.step();

    check(machine.cpu.registers.a == 0xFF);
    check(hasFlag(machine.cpu, I8080Flags::carry));
    check(hasFlag(machine.cpu, I8080Flags::sign));
    check(hasFlag(machine.cpu, I8080Flags::parity));
    check(!hasFlag(machine.cpu, I8080Flags::auxCarry));
    check(!hasFlag(machine.cpu, I8080Flags::zero));
};

auto tSubNoBorrowSetsAux = test("I8080/Flags/SUB without nibble borrow sets AC") = []
{
    auto machine = Machine {0xD6, 0x01};
    machine.cpu.registers.a = 0x05;
    machine.cpu.step();

    check(machine.cpu.registers.a == 0x04);
    check(hasFlag(machine.cpu, I8080Flags::auxCarry));
    check(!hasFlag(machine.cpu, I8080Flags::carry));
};

auto tCompare = test("I8080/Flags/CMP leaves A and compares") = []
{
    auto machine = Machine {0xFE, 0x05, 0xFE, 0x06};
    machine.cpu.registers.a = 0x05;

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x05);
    check(hasFlag(machine.cpu, I8080Flags::zero));
    check(!hasFlag(machine.cpu, I8080Flags::carry));

    machine.cpu.step();
    check(!hasFlag(machine.cpu, I8080Flags::zero));
    check(hasFlag(machine.cpu, I8080Flags::carry));
};

auto tLogicalFlags =
    test("I8080/Flags/ANA ORs bit 3 into AC, XRA and ORA clear it") = []
{
    auto machine = Machine {0x37, 0xE6, 0x00, 0x37, 0xEE, 0x0F, 0xF6, 0x80};
    machine.cpu.registers.a = 0x08;

    machine.cpu.step();
    machine.cpu.step();
    check(machine.cpu.registers.a == 0x00);
    check(hasFlag(machine.cpu, I8080Flags::auxCarry));
    check(hasFlag(machine.cpu, I8080Flags::zero));
    check(!hasFlag(machine.cpu, I8080Flags::carry));

    machine.cpu.step();
    machine.cpu.step();
    check(machine.cpu.registers.a == 0x0F);
    check(!hasFlag(machine.cpu, I8080Flags::auxCarry));
    check(!hasFlag(machine.cpu, I8080Flags::carry));
    check(hasFlag(machine.cpu, I8080Flags::parity));

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x8F);
    check(hasFlag(machine.cpu, I8080Flags::sign));
    check(!hasFlag(machine.cpu, I8080Flags::parity));
};

auto tIncrementDecrement = test("I8080/Flags/INR and DCR keep carry, set AC") = []
{
    auto machine = Machine {0x37, 0x04, 0x05, 0x0C, 0x0D};
    machine.cpu.registers.b = 0x0F;
    machine.cpu.registers.c = 0xFF;

    machine.cpu.step();
    machine.cpu.step();
    check(machine.cpu.registers.b == 0x10);
    check(hasFlag(machine.cpu, I8080Flags::auxCarry));
    check(hasFlag(machine.cpu, I8080Flags::carry));

    machine.cpu.step();
    check(machine.cpu.registers.b == 0x0F);
    check(!hasFlag(machine.cpu, I8080Flags::auxCarry));
    check(hasFlag(machine.cpu, I8080Flags::carry));

    machine.cpu.step();
    check(machine.cpu.registers.c == 0x00);
    check(hasFlag(machine.cpu, I8080Flags::zero));
    check(hasFlag(machine.cpu, I8080Flags::auxCarry));

    machine.cpu.step();
    check(machine.cpu.registers.c == 0xFF);
    check(hasFlag(machine.cpu, I8080Flags::sign));
    check(!hasFlag(machine.cpu, I8080Flags::auxCarry));
};

auto tIncrementMemory = test("I8080/INR M and DCR M work through HL") = []
{
    auto machine = Machine {0x34, 0x35, 0x35};
    machine.cpu.registers.setHL(0x2000);
    machine.bus.memory[0x2000] = 0x7F;

    machine.cpu.step();
    check(machine.bus.memory[0x2000] == 0x80);
    check(hasFlag(machine.cpu, I8080Flags::sign));

    machine.cpu.step();
    machine.cpu.step();
    check(machine.bus.memory[0x2000] == 0x7E);
};

std::uint8_t addThenAdjust(std::uint8_t lhs, std::uint8_t rhs, std::uint8_t& flags)
{
    auto machine = Machine {0xC6, rhs, 0x27};
    machine.cpu.registers.a = lhs;
    machine.cpu.step();
    machine.cpu.step();
    flags = machine.cpu.registers.f;
    return machine.cpu.registers.a;
}

auto tDecimalAdjust = test("I8080/DAA corrects BCD addition") = []
{
    auto flags = std::uint8_t {0};

    check(addThenAdjust(0x09, 0x08, flags) == 0x17);
    check((flags & I8080Flags::carry) == 0);

    check(addThenAdjust(0x99, 0x01, flags) == 0x00);
    check((flags & I8080Flags::carry) != 0);
    check((flags & I8080Flags::zero) != 0);

    check(addThenAdjust(0x45, 0x55, flags) == 0x00);
    check((flags & I8080Flags::carry) != 0);

    check(addThenAdjust(0x38, 0x45, flags) == 0x83);
    check((flags & I8080Flags::carry) == 0);
};

auto tDecimalAdjustDatasheet = test("I8080/DAA on 9B sets both carries") = []
{
    auto machine = Machine {0x27};
    machine.cpu.registers.a = 0x9B;
    machine.cpu.step();

    check(machine.cpu.registers.a == 0x01);
    check(hasFlag(machine.cpu, I8080Flags::carry));
    check(hasFlag(machine.cpu, I8080Flags::auxCarry));
};

auto tRotates = test("I8080/Rotates move bits through carry") = []
{
    auto machine = Machine {0x07, 0x0F, 0x17, 0x1F, 0x1F};
    machine.cpu.registers.a = 0x80;

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x01);
    check(hasFlag(machine.cpu, I8080Flags::carry));

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x80);
    check(hasFlag(machine.cpu, I8080Flags::carry));

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x01);
    check(hasFlag(machine.cpu, I8080Flags::carry));

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x80);
    check(hasFlag(machine.cpu, I8080Flags::carry));

    machine.cpu.step();
    check(machine.cpu.registers.a == 0xC0);
    check(!hasFlag(machine.cpu, I8080Flags::carry));
};

auto tCarryOperations = test("I8080/STC CMC CMA") = []
{
    auto machine = Machine {0x37, 0x3F, 0x2F};
    machine.cpu.registers.a = 0x5A;

    machine.cpu.step();
    check(hasFlag(machine.cpu, I8080Flags::carry));
    machine.cpu.step();
    check(!hasFlag(machine.cpu, I8080Flags::carry));
    machine.cpu.step();
    check(machine.cpu.registers.a == 0xA5);
    check(machine.cpu.registers.f == I8080Flags::alwaysOne);
};

auto tDoubleAdd = test("I8080/DAD sets only carry") = []
{
    auto machine = Machine {0x09, 0x29};
    machine.cpu.registers.setHL(0x8000);
    machine.cpu.registers.setBC(0x8001);

    machine.cpu.step();
    check(machine.cpu.registers.hl() == 0x0001);
    check(machine.cpu.registers.f == (I8080Flags::alwaysOne | I8080Flags::carry));

    machine.cpu.step();
    check(machine.cpu.registers.hl() == 0x0002);
    check(!hasFlag(machine.cpu, I8080Flags::carry));
};

auto tPushPopPsw = test("I8080/POP PSW fixes the constant flag bits") = []
{
    auto machine = Machine {0xF1, 0xF5};
    machine.bus.memory[0xF000] = 0xFF;
    machine.bus.memory[0xF001] = 0x12;

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x12);
    check(machine.cpu.registers.f == 0xD7);

    machine.cpu.registers.f = 0x00;
    machine.cpu.registers.setPSW(0x1200);
    machine.cpu.step();
    check(machine.bus.memory[0xF000] == 0x02);
};

auto tExchanges = test("I8080/XCHG XTHL SPHL PCHL") = []
{
    auto machine = Machine {0xEB, 0xE3, 0xF9, 0xE9};
    machine.cpu.registers.setHL(0x1234);
    machine.cpu.registers.setDE(0x5678);
    machine.bus.memory[0xF000] = 0xCD;
    machine.bus.memory[0xF001] = 0xAB;

    machine.cpu.step();
    check(machine.cpu.registers.hl() == 0x5678);
    check(machine.cpu.registers.de() == 0x1234);

    machine.cpu.step();
    check(machine.cpu.registers.hl() == 0xABCD);
    check(machine.bus.memory[0xF000] == 0x78);
    check(machine.bus.memory[0xF001] == 0x56);

    machine.cpu.step();
    check(machine.cpu.registers.sp == 0xABCD);

    machine.cpu.step();
    check(machine.cpu.registers.pc == 0xABCD);
};

auto tInputOutput = test("I8080/IN and OUT go to the bus ports") = []
{
    auto machine = Machine {0xDB, 0x03, 0xD3, 0x07};
    machine.bus.inputs[0x03] = 0x5A;

    machine.cpu.step();
    check(machine.cpu.registers.a == 0x5A);

    machine.cpu.step();
    check(machine.bus.outputs.size() == 1);
    check(machine.bus.outputs[0] == PortWrite {0x07, 0x5A});
};

auto tInterruptIgnoredWhenDisabled =
    test("I8080/Interrupts/ignored while disabled") = []
{
    auto machine = Machine {0x00, 0x00};
    machine.cpu.requestInterrupt(TestCPU::rstOpcode(1));

    machine.cpu.step();
    check(machine.cpu.registers.pc == 1);
    check(machine.cpu.registers.interruptRequested);
};

auto tInterruptAfterEnableDelay =
    test("I8080/Interrupts/EI enables after the next instruction") = []
{
    auto machine = Machine {0xFB, 0x00, 0x00};
    machine.cpu.requestInterrupt(TestCPU::rstOpcode(2));

    check(machine.cpu.step() == 4);
    check(machine.cpu.registers.pc == 1);

    check(machine.cpu.step() == 4);
    check(machine.cpu.registers.pc == 2);

    check(machine.cpu.step() == 11);
    check(machine.cpu.registers.pc == 0x10);
    check(!machine.cpu.registers.interruptsEnabled);
    check(!machine.cpu.registers.interruptRequested);
    check(machine.cpu.registers.sp == 0xEFFE);
    check(machine.bus.memory[0xEFFE] == 0x02);
    check(machine.bus.memory[0xEFFF] == 0x00);
};

auto tInterruptBeforeReturn =
    test("I8080/Interrupts/EI RET returns before the interrupt") = []
{
    auto machine = Machine {0xFB, 0xC9};
    machine.bus.memory[0xF000] = 0x00;
    machine.bus.memory[0xF001] = 0x40;
    machine.cpu.requestInterrupt(TestCPU::rstOpcode(7));

    machine.cpu.step();
    machine.cpu.step();
    check(machine.cpu.registers.pc == 0x4000);

    machine.cpu.step();
    check(machine.cpu.registers.pc == 0x38);
    check(machine.bus.memory[0xF000] == 0x00);
    check(machine.bus.memory[0xF001] == 0x40);
};

auto tDisableBlocks = test("I8080/Interrupts/DI blocks a pending request") = []
{
    auto machine = Machine {0xFB, 0x00, 0xF3, 0x00};
    machine.cpu.step();
    machine.cpu.step();
    machine.cpu.step();
    machine.cpu.requestInterrupt();
    machine.cpu.step();

    check(machine.cpu.registers.pc == 4);
    machine.cpu.clearInterruptRequest();
    check(!machine.cpu.registers.interruptRequested);
};

auto tHaltWakesOnInterrupt = test("I8080/Interrupts/HLT waits for an interrupt") = []
{
    auto machine = Machine {0xFB, 0x76, 0x00};

    machine.cpu.step();
    check(machine.cpu.step() == 7);
    check(machine.cpu.isHalted());
    check(machine.cpu.registers.pc == 2);

    check(machine.cpu.step() == 4);
    check(machine.cpu.registers.pc == 2);
    check(machine.cpu.run(1000) == 1000);

    machine.cpu.requestInterrupt(TestCPU::rstOpcode(1));
    check(machine.cpu.step() == 11);
    check(!machine.cpu.isHalted());
    check(machine.cpu.registers.pc == 0x08);
    check(machine.bus.memory[0xEFFE] == 0x02);
};

auto tHaltWithInterruptsDisabled =
    test("I8080/Interrupts/HLT with interrupts off stays halted") = []
{
    auto machine = Machine {0x76};
    machine.cpu.step();
    machine.cpu.requestInterrupt();

    check(machine.cpu.run(500) == 500);
    check(machine.cpu.isHalted());
    check(machine.cpu.registers.pc == 1);
};

auto tRunUsesWholeInstructions = test("I8080/run executes whole instructions") = []
{
    auto machine = Machine {0x00, 0x00, 0xCD, 0x00, 0x10};
    machine.bus.memory[0x1000] = 0x00;

    check(machine.cpu.run(9) == 25);
    check(machine.cpu.registers.pc == 0x1000);
    check(machine.cpu.run(1) == 4);
    check(machine.cpu.run(0) == 0);
};

auto tReset = test("I8080/reset clears PC, INTE and HLT only") = []
{
    auto machine = Machine {0xFB, 0x3E, 0x42, 0x76};
    machine.cpu.run(20);
    check(machine.cpu.isHalted());

    machine.cpu.reset();
    check(machine.cpu.registers.pc == 0);
    check(!machine.cpu.isHalted());
    check(!machine.cpu.registers.interruptsEnabled);
    check(machine.cpu.registers.a == 0x42);
};

auto tRegistersRoundTrip = test("I8080/Registers restore to an identical run") = []
{
    auto program = {std::uint8_t {0x3C},
                    std::uint8_t {0x87},
                    std::uint8_t {0xC3},
                    std::uint8_t {0x00},
                    std::uint8_t {0x00}};
    auto first = Machine {program};
    first.cpu.run(100);

    auto second = Machine {program};
    second.cpu.registers = first.cpu.registers;
    second.bus.memory = first.bus.memory;

    first.cpu.run(1000);
    second.cpu.run(1000);
    check(first.cpu.registers == second.cpu.registers);
};

struct CountingBus : Emulate::CPU::I8080VirtualBus
{
    std::uint8_t read8(std::uint16_t address) override
    {
        ++reads;
        return memory[address];
    }

    void write8(std::uint16_t address, std::uint8_t value) override
    {
        memory[address] = value;
    }

    std::uint8_t in(std::uint8_t) override { return 0; }
    void out(std::uint8_t, std::uint8_t) override {}

    std::array<std::uint8_t, 0x10000> memory {};
    int reads = 0;
};

auto tVirtualBus = test("I8080/Works over the virtual bus") = []
{
    auto bus = CountingBus {};
    auto cpu = I8080<I8080VirtualBus> {bus};
    bus.memory[0] = 0x3E;
    bus.memory[1] = 0x07;

    check(cpu.step() == 7);
    check(cpu.registers.a == 0x07);
    check(bus.reads == 2);
};
} // namespace I8080InstructionTests
