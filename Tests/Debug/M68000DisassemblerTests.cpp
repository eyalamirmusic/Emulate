// The 68000 disassembler: every instruction group and addressing mode, MOVEM
// lists both ways round, PC-relative targets, and the encodings the 68000
// rejects. A sweep over all 65536 opcodes runs each one through the core and
// checks the two agree on which are instructions and how many words each
// takes.

#include <Emulate/CPU/M68000/M68000.h>
#include <Emulate/Debug/Disassembler.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/Containers.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <source_location>
#include <string>
#include <string_view>

namespace M68000DisassemblerTests
{
using namespace nano;
using Emulate::disassembleM68000;
using Emulate::Instruction;

namespace
{
constexpr std::uint32_t origin = 0x1000;

Instruction decodeWords(std::uint32_t address, std::initializer_list<std::uint16_t> words)
{
    auto memory = eacp::Vector<std::uint8_t> {};
    memory.resize(0x10000, 0);

    auto offset = address;

    for (auto word: words)
    {
        memory[static_cast<int>(offset++ & 0xFFFF)] = static_cast<std::uint8_t>(word >> 8);
        memory[static_cast<int>(offset++ & 0xFFFF)] = static_cast<std::uint8_t>(word);
    }

    return disassembleM68000([&](std::uint32_t at)
                             { return memory[static_cast<int>(at & 0xFFFF)]; },
                             address);
}

// The words at 1000h decode to `expected`, taking exactly all of them.
void checkDecodes(std::initializer_list<std::uint16_t> words,
                  std::string_view expected,
                  std::source_location location = std::source_location::current())
{
    auto result = decodeWords(origin, words);
    auto length = static_cast<int>(words.size()) * 2;
    auto isRight = result.text == expected && result.length == length;

    auto index = 0;

    for (auto word: words)
    {
        isRight = isRight && result.bytes[static_cast<std::size_t>(index)] == (word >> 8)
                  && result.bytes[static_cast<std::size_t>(index + 1)] == (word & 0xFF);
        index += 2;
    }

    check(isRight,
          eacp::Strings::format("got '{}' ({} bytes), expected '{}' ({} bytes)",
                                result.text,
                                result.length,
                                expected,
                                length),
          location);
}

auto tMoves = test("M68000Disassembler/movesAndAddressingModes") = []
{
    checkDecodes({0x2200}, "MOVE.L D0,D1");
    checkDecodes({0x3E3C, 0x1234}, "MOVE.W #$1234,D7");
    checkDecodes({0x103C, 0x0012}, "MOVE.B #$12,D0");
    checkDecodes({0x203C, 0x1234, 0x5678}, "MOVE.L #$12345678,D0");
    checkDecodes({0x1028, 0x0010}, "MOVE.B $10(A0),D0");
    checkDecodes({0x1028, 0xFFF0}, "MOVE.B -$10(A0),D0");
    checkDecodes({0x3030, 0x10FE}, "MOVE.W -$02(A0,D1.W),D0");
    checkDecodes({0x3038, 0x1234}, "MOVE.W ($1234).W,D0");
    checkDecodes({0x303A, 0x0010}, "MOVE.W $001012(PC),D0");
    checkDecodes({0x303B, 0x8804}, "MOVE.W $001006(PC,A0.L),D0");
    checkDecodes({0x2F08}, "MOVE.L A0,-(A7)");
    checkDecodes({0x20DF}, "MOVE.L (A7)+,(A0)+");
    checkDecodes({0x2290}, "MOVE.L (A0),(A1)");
    checkDecodes({0x3248}, "MOVEA.W A0,A1");
    checkDecodes({0x23F9, 0x0012, 0x3456, 0x00FF, 0x0000},
                 "MOVE.L ($00123456).L,($00FF0000).L");
    checkDecodes({0x7001}, "MOVEQ #$01,D0");
    checkDecodes({0x72FF}, "MOVEQ #-$01,D1");
    checkDecodes({0x0188, 0x0010}, "MOVEP.W D0,$10(A0)");
    checkDecodes({0x0349, 0xFFFE}, "MOVEP.L -$02(A1),D1");
    checkDecodes({0x46FC, 0x2700}, "MOVE #$2700,SR");
    checkDecodes({0x40C0}, "MOVE SR,D0");
    checkDecodes({0x44FC, 0x0000}, "MOVE #$0000,CCR");
    checkDecodes({0x4E60}, "MOVE A0,USP");
    checkDecodes({0x4E6E}, "MOVE USP,A6");
};

auto tMovem = test("M68000Disassembler/movemRegisterLists") = []
{
    checkDecodes({0x48E7, 0xFFFE}, "MOVEM.L D0-D7/A0-A6,-(A7)");
    checkDecodes({0x4CDF, 0x7FFF}, "MOVEM.L (A7)+,D0-D7/A0-A6");
    checkDecodes({0x4C98, 0x0301}, "MOVEM.W (A0)+,D0/A0-A1");
    checkDecodes({0x48A7, 0xA000}, "MOVEM.W D0/D2,-(A7)");
    checkDecodes({0x48D0, 0x8181}, "MOVEM.L D0/D7/A0/A7,(A0)");
    checkDecodes({0x4CB9, 0x0003, 0x00FF, 0x0000}, "MOVEM.W ($00FF0000).L,D0-D1");
};

auto tArithmetic = test("M68000Disassembler/arithmeticAndLogic") = []
{
    checkDecodes({0x0640, 0x1234}, "ADDI.W #$1234,D0");
    checkDecodes({0x0C80, 0x1234, 0x5678}, "CMPI.L #$12345678,D0");
    checkDecodes({0x0010, 0x0001}, "ORI.B #$01,(A0)");
    checkDecodes({0x003C, 0x0001}, "ORI #$01,CCR");
    checkDecodes({0x027C, 0xF8FF}, "ANDI #$F8FF,SR");
    checkDecodes({0x0A3C, 0x0010}, "EORI #$10,CCR");
    checkDecodes({0x8081}, "OR.L D1,D0");
    checkDecodes({0x8150}, "OR.W D0,(A0)");
    checkDecodes({0x80C1}, "DIVU.W D1,D0");
    checkDecodes({0x81FC, 0x0010}, "DIVS.W #$0010,D0");
    checkDecodes({0xC1C1}, "MULS.W D1,D0");
    checkDecodes({0xC0C1}, "MULU.W D1,D0");
    checkDecodes({0xC081}, "AND.L D1,D0");
    checkDecodes({0xC141}, "EXG D0,D1");
    checkDecodes({0xC149}, "EXG A0,A1");
    checkDecodes({0xC189}, "EXG D0,A1");
    checkDecodes({0xC300}, "ABCD D0,D1");
    checkDecodes({0x8109}, "SBCD -(A1),-(A0)");
    checkDecodes({0xD081}, "ADD.L D1,D0");
    checkDecodes({0xD3C8}, "ADDA.L A0,A1");
    checkDecodes({0xD0FC, 0x0100}, "ADDA.W #$0100,A0");
    checkDecodes({0xD181}, "ADDX.L D1,D0");
    checkDecodes({0xD549}, "ADDX.W -(A1),-(A2)");
    checkDecodes({0x9150}, "SUB.W D0,(A0)");
    checkDecodes({0x9048}, "SUB.W A0,D0");
    checkDecodes({0xB081}, "CMP.L D1,D0");
    checkDecodes({0xB0FC, 0x1234}, "CMPA.W #$1234,A0");
    checkDecodes({0xB308}, "CMPM.B (A0)+,(A1)+");
    checkDecodes({0xB150}, "EOR.W D0,(A0)");
    checkDecodes({0x5240}, "ADDQ.W #1,D0");
    checkDecodes({0x5188}, "SUBQ.L #8,A0");
    checkDecodes({0x4400}, "NEG.B D0");
    checkDecodes({0x4280}, "CLR.L D0");
    checkDecodes({0x4650}, "NOT.W (A0)");
    checkDecodes({0x4098}, "NEGX.L (A0)+");
    checkDecodes({0x4810}, "NBCD (A0)");
    checkDecodes({0x4A40}, "TST.W D0");
    checkDecodes({0x4AD0}, "TAS (A0)");
    checkDecodes({0x4840}, "SWAP D0");
    checkDecodes({0x4880}, "EXT.W D0");
    checkDecodes({0x48C1}, "EXT.L D1");
    checkDecodes({0x4181}, "CHK.W D1,D0");
};

auto tBitsAndShifts = test("M68000Disassembler/bitsAndShifts") = []
{
    checkDecodes({0x0800, 0x0003}, "BTST #3,D0");
    checkDecodes({0x08D0, 0x0007}, "BSET #7,(A0)");
    checkDecodes({0x0350}, "BCHG D1,(A0)");
    checkDecodes({0x033C, 0x0012}, "BTST D1,#$12");
    checkDecodes({0x0590}, "BCLR D2,(A0)");
    checkDecodes({0xE348}, "LSL.W #1,D0");
    checkDecodes({0xE2A8}, "LSR.L D1,D0");
    checkDecodes({0xE1D0}, "ASL.W (A0)");
    checkDecodes({0xE098}, "ROR.L #8,D0");
    checkDecodes({0xE510}, "ROXL.B #2,D0");
    checkDecodes({0xE6F8, 0x1000}, "ROR.W ($1000).W");
};

auto tControl = test("M68000Disassembler/branchesAndControl") = []
{
    checkDecodes({0x6000, 0x0010}, "BRA.W $001012");
    checkDecodes({0x66FE}, "BNE.S $001000");
    checkDecodes({0x6EFF}, "BGT.S $001001");
    checkDecodes({0x6100, 0xFFFE}, "BSR.W $001000");
    checkDecodes({0x6704}, "BEQ.S $001006");
    checkDecodes({0x51C8, 0xFFFE}, "DBRA D0,$001000");
    checkDecodes({0x56C9, 0x0004}, "DBNE D1,$001006");
    checkDecodes({0x57C0}, "SEQ D0");
    checkDecodes({0x50D0}, "ST (A0)");
    checkDecodes({0x4EB9, 0x0000, 0x1000}, "JSR ($00001000).L");
    checkDecodes({0x4ED0}, "JMP (A0)");
    checkDecodes({0x4EFA, 0x0010}, "JMP $001012(PC)");
    checkDecodes({0x41F9, 0x00FF, 0x0000}, "LEA ($00FF0000).L,A0");
    checkDecodes({0x43FA, 0xFFFE}, "LEA $001000(PC),A1");
    checkDecodes({0x4850}, "PEA (A0)");
    checkDecodes({0x4E56, 0xFFF0}, "LINK A6,#-$10");
    checkDecodes({0x4E5E}, "UNLK A6");
    checkDecodes({0x4E4F}, "TRAP #15");
    checkDecodes({0x4E72, 0x2700}, "STOP #$2700");
    checkDecodes({0x4E70}, "RESET");
    checkDecodes({0x4E71}, "NOP");
    checkDecodes({0x4E73}, "RTE");
    checkDecodes({0x4E75}, "RTS");
    checkDecodes({0x4E76}, "TRAPV");
    checkDecodes({0x4E77}, "RTR");
    checkDecodes({0x4AFC}, "ILLEGAL");
};

auto tInvalid = test("M68000Disassembler/rejectedEncodingsAreData") = []
{
    checkDecodes({0xA000}, "DC.W $A000");
    checkDecodes({0xFFFF}, "DC.W $FFFF");
    checkDecodes({0x1048}, "DC.W $1048"); // MOVEA.B
    checkDecodes({0x1008}, "DC.W $1008"); // MOVE.B A0,D0
    checkDecodes({0x4E7A}, "DC.W $4E7A"); // MOVEC, 68010
    checkDecodes({0x4848}, "DC.W $4848"); // BKPT, 68010
    checkDecodes({0x42C0}, "DC.W $42C0"); // MOVE from CCR, 68010
    checkDecodes({0x4E74}, "DC.W $4E74"); // RTD, 68010
    checkDecodes({0x0E50}, "DC.W $0E50"); // MOVES
    checkDecodes({0x7100}, "DC.W $7100");
    checkDecodes({0x0C3A}, "DC.W $0C3A"); // CMPI to PC relative
    checkDecodes({0x4ED8}, "DC.W $4ED8"); // JMP (A0)+
    checkDecodes({0xE8C0}, "DC.W $E8C0"); // BFTST, 68020
};

auto tWraps = test("M68000Disassembler/addressesWrapAt24Bits") = []
{
    auto memory = std::array<std::uint8_t, 4> {0x60, 0x00, 0x00, 0x02};
    auto result = disassembleM68000(
        [&](std::uint32_t at) -> std::uint8_t
        { return at >= 0xFFFFFE ? memory[at - 0xFFFFFE] : memory[at + 2]; },
        0xFFFFFE);

    check(result.length == 4);
    check(result.text == "BRA.W $000002", result.text);
};

// A 1 MB bus for the sweep that records which words of the instruction the
// core fetches, and whether it took an illegal instruction exception.
struct SweepBus
{
    static constexpr std::uint32_t code = 0x10000;
    static constexpr std::uint32_t mask = 0xFFFFF;

    std::uint8_t read8(std::uint32_t address)
    {
        note(address);
        return memory[static_cast<int>(address & mask)];
    }

    std::uint16_t read16(std::uint32_t address)
    {
        note(address);
        address &= mask;
        return static_cast<std::uint16_t>((memory[static_cast<int>(address)] << 8)
                                          | memory[static_cast<int>(address + 1)]);
    }

    void write8(std::uint32_t address, std::uint8_t value)
    {
        memory[static_cast<int>(address & mask)] = value;
    }

    void write16(std::uint32_t address, std::uint16_t value)
    {
        address &= mask;
        memory[static_cast<int>(address)] = static_cast<std::uint8_t>(value >> 8);
        memory[static_cast<int>(address + 1)] = static_cast<std::uint8_t>(value);
    }

    void note(std::uint32_t address)
    {
        address &= mask;

        if (address >= code && address < code + Instruction::maxLength)
            codeEnd = std::max(codeEnd, static_cast<int>(address - code) + 2);

        // Illegal instruction, line A and line F vectors.
        if (address == 0x10 || address == 0x28 || address == 0x2C)
            tookIllegal = true;
    }

    eacp::Vector<std::uint8_t> memory;
    int codeEnd = 0;
    bool tookIllegal = false;
};

auto tSweep = test("M68000Disassembler/everyOpcodeAgreesWithTheCore") = []
{
    auto bus = SweepBus {};
    bus.memory.resize(static_cast<int>(SweepBus::mask) + 1, 0);

    // Every extension word is 0100h: displacements, absolute addresses and
    // branch offsets that land well away from the instruction, an index of
    // D0.W, and nonzero immediates (no divide by zero).
    for (auto i = 2; i < Instruction::maxLength + 2; i += 2)
        bus.memory[static_cast<int>(SweepBus::code) + i] = 0x01;

    auto peek = [&](std::uint32_t at)
    { return bus.memory[static_cast<int>(at & SweepBus::mask)]; };

    auto mismatches = 0;
    auto firstMismatches = std::string {};
    auto dataWords = 0;
    auto longest = 0;

    for (auto opcode = 0; opcode < 0x10000; ++opcode)
    {
        bus.memory[static_cast<int>(SweepBus::code)] = static_cast<std::uint8_t>(opcode >> 8);
        bus.memory[static_cast<int>(SweepBus::code) + 1] = static_cast<std::uint8_t>(opcode);

        auto instruction = disassembleM68000(peek, SweepBus::code);

        auto cpu = Emulate::CPU::M68000<SweepBus> {bus};
        auto& registers = cpu.registers;

        for (auto i = 0; i < 8; ++i)
        {
            registers.d[static_cast<std::size_t>(i)] = 0x100;
            registers.a[static_cast<std::size_t>(i)] = 0x20000;
        }

        registers.a[7] = 0x30000;
        registers.otherStackPointer = 0x38000;
        registers.pc = SweepBus::code;

        bus.codeEnd = 0;
        bus.tookIllegal = false;
        cpu.step();

        auto isData = instruction.text.starts_with("DC.W");
        auto coreIllegal = bus.tookIllegal && opcode != 0x4AFC;
        auto agrees = isData == coreIllegal
                      && (isData || instruction.length == bus.codeEnd);

        dataWords += isData ? 1 : 0;
        longest = std::max(longest, bus.codeEnd);

        if (!agrees)
        {
            if (++mismatches <= 12)
                firstMismatches += eacp::Strings::format(" {:04X}:'{}'/{}b core {}b{}",
                                                         opcode,
                                                         instruction.text,
                                                         instruction.length,
                                                         bus.codeEnd,
                                                         coreIllegal ? " illegal" : "");
        }
    }

    check(mismatches == 0,
          eacp::Strings::format("{} mismatches:{}", mismatches, firstMismatches));

    // The sweep saw both kinds, and the longest instructions: lines A and F
    // alone are 8192 data words, and MOVE.L (xxx).L,(xxx).L takes ten bytes.
    check(dataWords > 8192 && dataWords < 0x8000,
          eacp::Strings::format("{} data words", dataWords));
    check(longest == Instruction::maxLength, eacp::Strings::format("longest {}", longest));
};
} // namespace
} // namespace M68000DisassemblerTests
