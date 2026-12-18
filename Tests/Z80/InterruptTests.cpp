#include "Common.h"

namespace Z80InterruptTests
{
using namespace nano;
using namespace Z80Testing;
using namespace Emulate::CPU;

constexpr std::uint8_t ei = 0xFB;
constexpr std::uint8_t di = 0xF3;
constexpr std::uint8_t nop = 0x00;
constexpr std::uint8_t halt = 0x76;

void enableInterrupts(Machine& machine, int mode)
{
    machine.cpu.registers.iff1 = true;
    machine.cpu.registers.iff2 = true;
    machine.cpu.registers.interruptMode = static_cast<std::uint8_t>(mode);
}

auto tIgnoredWhenDisabled =
    test("Z80/Interrupts/INT ignored while IFF1 is clear") = []
{
    auto machine = Machine {nop, nop};
    machine.cpu.requestInterrupt();

    machine.cpu.step();
    check(machine.cpu.registers.pc == 1);
    check(machine.cpu.registers.interruptRequested);
};

auto tEnableDelay = test("Z80/Interrupts/EI enables after the next instruction") = []
{
    auto machine = Machine {ei, nop, nop};
    machine.cpu.registers.interruptMode = 1;
    machine.cpu.requestInterrupt();

    check(machine.cpu.step() == 4);
    check(machine.cpu.registers.iff1);
    check(machine.cpu.registers.pc == 1);

    check(machine.cpu.step() == 4);
    check(machine.cpu.registers.pc == 2);

    check(machine.cpu.step() == 13);
    check(machine.cpu.registers.pc == 0x38);
    check(!machine.cpu.registers.iff1);
    check(!machine.cpu.registers.iff2);
    check(!machine.cpu.registers.interruptRequested);
    check(machine.bus.memory[0xEFFE] == 0x02);
};

auto tRepeatedEnable = test("Z80/Interrupts/a run of EIs keeps INT blocked") = []
{
    auto machine = Machine {ei, ei, ei, nop};
    machine.cpu.registers.interruptMode = 1;
    machine.cpu.requestInterrupt();

    // The last EI still delays it past the instruction after it.
    machine.cpu.step();
    machine.cpu.step();
    machine.cpu.step();
    machine.cpu.step();
    check(machine.cpu.registers.pc == 4);

    machine.cpu.step();
    check(machine.cpu.registers.pc == 0x38);
};

auto tDisableBlocks = test("Z80/Interrupts/DI blocks a pending request") = []
{
    auto machine = Machine {di, nop};
    enableInterrupts(machine, 1);
    machine.cpu.step();
    machine.cpu.requestInterrupt();
    machine.cpu.step();

    check(machine.cpu.registers.pc == 2);
    check(machine.cpu.registers.interruptRequested);
};

auto tModeZero = test("Z80/Interrupts/IM 0 executes the RST on the data bus") = []
{
    auto machine = Machine {nop};
    enableInterrupts(machine, 0);
    machine.cpu.requestInterrupt(TestCPU::rstOpcode(2));

    check(machine.cpu.step() == 13);
    check(machine.cpu.registers.pc == 0x10);
    check(machine.cpu.registers.memptr == 0x10);
    check(machine.cpu.registers.sp == 0xEFFE);
    check(machine.bus.memory[0xEFFE] == 0x00);
};

auto tModeOne = test("Z80/Interrupts/IM 1 goes to 0038h whatever the bus holds") = []
{
    auto machine = Machine {nop};
    enableInterrupts(machine, 1);
    machine.cpu.registers.pc = 0x1234;
    machine.cpu.requestInterrupt(0x00);

    check(machine.cpu.step() == 13);
    check(machine.cpu.registers.pc == 0x38);
    check(machine.bus.memory[0xEFFE] == 0x34);
    check(machine.bus.memory[0xEFFF] == 0x12);
};

auto tModeTwo = test("Z80/Interrupts/IM 2 reads the vector from I and the bus") = []
{
    auto machine = Machine {nop};
    enableInterrupts(machine, 2);
    machine.cpu.registers.i = 0x40;
    machine.bus.memory[0x40E0] = 0x78;
    machine.bus.memory[0x40E1] = 0x56;
    machine.cpu.requestInterrupt(0xE0);

    check(machine.cpu.step() == 19);
    check(machine.cpu.registers.pc == 0x5678);
    check(machine.cpu.registers.memptr == 0x5678);
    check(machine.cpu.registers.sp == 0xEFFE);
};

auto tAcceptCountsRefresh = test("Z80/Interrupts/acknowledge counts R once") = []
{
    auto machine = Machine {nop};
    enableInterrupts(machine, 1);
    machine.cpu.requestInterrupt();
    machine.cpu.step();

    check(machine.cpu.registers.r == 1);
};

auto tNmi = test("Z80/Interrupts/NMI goes to 0066h and keeps IFF2") = []
{
    auto machine = Machine {nop, nop};
    enableInterrupts(machine, 1);
    machine.cpu.requestNonMaskableInterrupt();

    check(machine.cpu.step() == 11);
    check(machine.cpu.registers.pc == 0x66);
    check(!machine.cpu.registers.iff1);
    check(machine.cpu.registers.iff2);
    check(!machine.cpu.registers.nmiPending);
    check(machine.bus.memory[0xEFFE] == 0x00);

    // RETN puts IFF2 back into IFF1.
    machine.bus.load(0x66, {0xED, 0x45});
    check(machine.cpu.step() == 14);
    check(machine.cpu.registers.pc == 0);
    check(machine.cpu.registers.iff1);
};

auto tNmiIgnoresDisable =
    test("Z80/Interrupts/NMI is taken with interrupts off and after EI") = []
{
    auto disabled = Machine {nop};
    disabled.cpu.requestNonMaskableInterrupt();
    disabled.cpu.step();
    check(disabled.cpu.registers.pc == 0x66);

    auto afterEnable = Machine {ei, nop};
    afterEnable.cpu.step();
    afterEnable.cpu.requestNonMaskableInterrupt();
    afterEnable.cpu.step();
    check(afterEnable.cpu.registers.pc == 0x66);
};

auto tNmiBeforeInt = test("Z80/Interrupts/NMI wins over a pending INT") = []
{
    auto machine = Machine {nop};
    enableInterrupts(machine, 1);
    machine.cpu.requestInterrupt();
    machine.cpu.requestNonMaskableInterrupt();

    machine.cpu.step();
    check(machine.cpu.registers.pc == 0x66);
    check(machine.cpu.registers.interruptRequested);
};

auto tHaltWaits = test("Z80/Interrupts/HALT runs no-ops until an interrupt") = []
{
    auto machine = Machine {ei, halt, nop};
    machine.cpu.registers.interruptMode = 1;

    machine.cpu.step();
    check(machine.cpu.step() == 4);
    check(machine.cpu.isHalted());
    check(machine.cpu.registers.pc == 2);
    check(machine.cpu.registers.r == 2);

    check(machine.cpu.step() == 4);
    check(machine.cpu.registers.pc == 2);
    check(machine.cpu.registers.r == 3);

    check(machine.cpu.run(1000) == 1000);
    check(machine.cpu.registers.r == ((3 + 250) & 0x7F));

    machine.cpu.requestInterrupt();
    check(machine.cpu.step() == 13);
    check(!machine.cpu.isHalted());
    check(machine.cpu.registers.pc == 0x38);
    check(machine.bus.memory[0xEFFE] == 0x02);
};

auto tHaltWithInterruptsOff =
    test("Z80/Interrupts/HALT with IFF1 clear stays halted") = []
{
    auto machine = Machine {halt};
    machine.cpu.step();
    machine.cpu.requestInterrupt();

    check(machine.cpu.run(500) == 500);
    check(machine.cpu.isHalted());
    check(machine.cpu.registers.pc == 1);

    machine.cpu.requestNonMaskableInterrupt();
    machine.cpu.step();
    check(!machine.cpu.isHalted());
    check(machine.cpu.registers.pc == 0x66);
};

auto tLoadIClearsParityOnInterrupt =
    test("Z80/Interrupts/an interrupt right after LD A,I clears P/V") = []
{
    auto machine = Machine {0xED, 0x57, nop};
    enableInterrupts(machine, 1);

    machine.cpu.step();
    check(machine.cpu.registers.flag(Z80Flags::parityOverflow));

    machine.cpu.requestInterrupt();
    machine.cpu.step();
    check(machine.cpu.registers.pc == 0x38);
    check(!machine.cpu.registers.flag(Z80Flags::parityOverflow));
};

auto tBlockInterruptible =
    test("Z80/Interrupts/LDIR can be interrupted between bytes") = []
{
    auto machine = Machine {0xED, 0xB0};
    enableInterrupts(machine, 1);
    machine.cpu.registers.setHL(0x3000);
    machine.cpu.registers.setDE(0x4000);
    machine.cpu.registers.setBC(4);

    machine.cpu.step();
    machine.cpu.requestInterrupt();
    machine.cpu.step();

    check(machine.cpu.registers.pc == 0x38);
    check(machine.cpu.registers.bc() == 3);
    check(machine.bus.memory[0xEFFE] == 0x00);
};

auto tReti = test("Z80/Interrupts/RETI returns and copies IFF2") = []
{
    auto machine = Machine {0xED, 0x4D};
    machine.bus.memory[0xF000] = 0x00;
    machine.bus.memory[0xF001] = 0x20;
    machine.cpu.registers.iff2 = true;

    check(machine.cpu.step() == 14);
    check(machine.cpu.registers.pc == 0x2000);
    check(machine.cpu.registers.iff1);
};

auto tInterruptModes = test("Z80/Interrupts/IM and its mirrors") = []
{
    auto modeOf = [](std::uint8_t opcode)
    {
        auto machine = Machine {0xED, opcode};
        machine.cpu.registers.interruptMode = 3;
        machine.cpu.step();
        return static_cast<int>(machine.cpu.registers.interruptMode);
    };

    check(modeOf(0x46) == 0);
    check(modeOf(0x4E) == 0);
    check(modeOf(0x56) == 1);
    check(modeOf(0x5E) == 2);
    check(modeOf(0x66) == 0);
    check(modeOf(0x6E) == 0);
    check(modeOf(0x76) == 1);
    check(modeOf(0x7E) == 2);
};
} // namespace Z80InterruptTests
