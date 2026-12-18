#pragma once

#include <array>
#include <cstdint>

namespace Emulate::CPU::M68000Tables
{
// The twelve addressing modes, in the order the mode field and (for mode 7)
// the register field number them. Every table below is indexed this way.
enum AddressingMode
{
    dataRegister,
    addressRegister,
    indirect,
    postIncrement,
    preDecrement,
    displacement,
    indexed,
    absoluteShort,
    absoluteLong,
    pcDisplacement,
    pcIndexed,
    immediate,
    invalidMode
};

constexpr int modeCount = 12;

// Masks over AddressingMode for the operand classes the manual uses to say
// which modes an instruction accepts.
constexpr std::uint16_t modeBit(AddressingMode mode)
{
    return static_cast<std::uint16_t>(1 << mode);
}

constexpr std::uint16_t allModes = 0x0FFF;
constexpr std::uint16_t dataModes = allModes & ~modeBit(addressRegister);
constexpr std::uint16_t memoryModes = dataModes & ~modeBit(dataRegister);
constexpr std::uint16_t controlModes =
    modeBit(indirect) | modeBit(displacement) | modeBit(indexed)
    | modeBit(absoluteShort) | modeBit(absoluteLong) | modeBit(pcDisplacement)
    | modeBit(pcIndexed);
constexpr std::uint16_t alterableModes =
    allModes & ~(modeBit(pcDisplacement) | modeBit(pcIndexed) | modeBit(immediate));
constexpr std::uint16_t dataAlterableModes = alterableModes & dataModes;
constexpr std::uint16_t memoryAlterableModes = alterableModes & memoryModes;

// Effective address calculation time (MC68000 User's Manual, section 8):
// the cycles an operand adds on top of an instruction's own count, including
// the extension words it fetches and the operand read itself.
constexpr std::array<std::uint8_t, modeCount> byteWordOperandCycles {
    // clang-format off
    // Dn An (An) (An)+ -(An) d16 d8 xxx.W xxx.L d16PC d8PC #
    0, 0, 4, 4, 6, 8, 10, 8, 12, 8, 10, 4,
    // clang-format on
};

constexpr std::array<std::uint8_t, modeCount> longOperandCycles {
    0, 0, 8, 8, 10, 12, 14, 12, 16, 12, 14, 8};

// JMP, JSR, LEA and PEA compute an address without reading an operand, so
// they have their own counts per control mode; zero marks modes they reject.
constexpr std::array<std::uint8_t, modeCount> jmpCycles {
    0, 0, 8, 0, 0, 10, 14, 10, 12, 10, 14, 0};

constexpr std::array<std::uint8_t, modeCount> jsrCycles {
    0, 0, 16, 0, 0, 18, 22, 18, 20, 18, 22, 0};

constexpr std::array<std::uint8_t, modeCount> leaCycles {
    0, 0, 4, 0, 0, 8, 12, 8, 12, 8, 12, 0};

constexpr std::array<std::uint8_t, modeCount> peaCycles {
    0, 0, 12, 0, 0, 16, 20, 16, 20, 16, 20, 0};

// MOVEM: the count before the 4 (word) or 8 (long) cycles per register,
// per control mode; zero marks modes the direction rejects. Memory to
// registers reads one word past the last register, which these include.
constexpr std::array<std::uint8_t, modeCount> movemToMemoryCycles {
    0, 0, 8, 0, 8, 12, 14, 12, 16, 0, 0, 0};

constexpr std::array<std::uint8_t, modeCount> movemToRegistersCycles {
    0, 0, 12, 12, 0, 16, 18, 16, 20, 16, 18, 0};

// Instruction counts without their operand's addressing time.
constexpr int nopCycles = 4;
constexpr int moveCycles = 4;
constexpr int moveqCycles = 4;
constexpr int swapCycles = 4;
constexpr int extCycles = 4;
constexpr int exgCycles = 6;
constexpr int linkCycles = 16;
constexpr int unlkCycles = 12;
constexpr int rtsCycles = 16;
constexpr int bsrCycles = 18;
constexpr int branchTakenCycles = 10;
constexpr int branchByteNotTakenCycles = 8;
constexpr int branchWordNotTakenCycles = 12;
constexpr int dbccConditionTrueCycles = 12;
constexpr int dbccBranchCycles = 10;
constexpr int dbccExpiredCycles = 14;
constexpr int rteCycles = 20;
constexpr int rtrCycles = 20;
constexpr int stopCycles = 4;
constexpr int moveUspCycles = 4;
constexpr int statusImmediateCycles = 20;
constexpr int moveToStatusCycles = 12;
constexpr int trapvNotTakenCycles = 4;
constexpr int chkCycles = 10;
constexpr int multiplyCycles = 38;
constexpr int bcdRegisterCycles = 6;
constexpr int bcdMemoryCycles = 18;
constexpr int movepWordCycles = 16;
constexpr int movepLongCycles = 24;

// RESET drives the reset line for 124 of its cycles.
constexpr int resetInstructionCycles = 132;

// Every jump ends with two fetches at its target. An odd target faults on the
// first of them, so the cycles used before an address error there are the
// instruction's count less these.
constexpr int targetFetchCycles = 8;

// Exception processing (User's Manual, section 8.3): stacking the frame,
// fetching the vector and the handler's first two words. An address error
// adds this to the cycles its instruction used before the faulting access.
constexpr int addressErrorCycles = 50;
constexpr int interruptCycles = 44;
constexpr int resetCycles = 40;

// Illegal instruction, privilege violation, line A, line F and trace, and
// TRAP and a taken TRAPV.
constexpr int exceptionCycles = 34;

// CHK out of bounds and divide by zero, without the operand's time.
constexpr int chkTrapCycles = 40;
constexpr int zeroDivideCycles = 38;

// Each step while halted or stopped.
constexpr int idleCycles = 4;
} // namespace Emulate::CPU::M68000Tables
