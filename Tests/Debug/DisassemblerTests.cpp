// The four disassemblers: known byte sequences against the text and length
// each manufacturer's syntax gives them, including every prefix page and
// addressing form, relative branches shown as their targets, and codes that
// start no instruction.

#include "Common.h"

#include <Emulate/Debug/Disassembler.h>

#include <NanoTest/NanoTest.h>

namespace DisassemblerTests
{
using namespace nano;
using DebugTestSupport::checkDecodes;
using DebugTestSupport::decodeAt;
using Emulate::disassembleI8080;
using Emulate::disassembleM6502;
using Emulate::disassembleM6809;
using Emulate::disassembleZ80;

namespace
{
auto tI8080Basics = test("I8080Disassembler/decodesEveryOperandKind") = []
{
    checkDecodes(disassembleI8080, {0x00}, "NOP");
    checkDecodes(disassembleI8080, {0x3E, 0x12}, "MVI A,12h");
    checkDecodes(disassembleI8080, {0x36, 0xFF}, "MVI M,0FFh");
    checkDecodes(disassembleI8080, {0x21, 0x34, 0x12}, "LXI H,1234h");
    checkDecodes(disassembleI8080, {0x31, 0x00, 0x24}, "LXI SP,2400h");
    checkDecodes(disassembleI8080, {0xC3, 0x00, 0xC0}, "JMP 0C000h");
    checkDecodes(disassembleI8080, {0xCD, 0x00, 0x01}, "CALL 0100h");
    checkDecodes(disassembleI8080, {0xC2, 0x34, 0x12}, "JNZ 1234h");
    checkDecodes(disassembleI8080, {0xFC, 0x34, 0x12}, "CM 1234h");
    checkDecodes(disassembleI8080, {0xD8}, "RC");
    checkDecodes(disassembleI8080, {0x22, 0x00, 0x20}, "SHLD 2000h");
    checkDecodes(disassembleI8080, {0x3A, 0x00, 0x20}, "LDA 2000h");
    checkDecodes(disassembleI8080, {0x0A}, "LDAX B");
    checkDecodes(disassembleI8080, {0x12}, "STAX D");
    checkDecodes(disassembleI8080, {0x0B}, "DCX B");
    checkDecodes(disassembleI8080, {0x39}, "DAD SP");
    checkDecodes(disassembleI8080, {0x2F}, "CMA");
    checkDecodes(disassembleI8080, {0x27}, "DAA");
};

auto tI8080Registers = test("I8080Disassembler/decodesRegisterGroups") = []
{
    checkDecodes(disassembleI8080, {0x7E}, "MOV A,M");
    checkDecodes(disassembleI8080, {0x41}, "MOV B,C");
    checkDecodes(disassembleI8080, {0x76}, "HLT");
    checkDecodes(disassembleI8080, {0x86}, "ADD M");
    checkDecodes(disassembleI8080, {0x9F}, "SBB A");
    checkDecodes(disassembleI8080, {0xBB}, "CMP E");
    checkDecodes(disassembleI8080, {0x34}, "INR M");
    checkDecodes(disassembleI8080, {0x0D}, "DCR C");
};

auto tI8080System = test("I8080Disassembler/decodesStackIoAndRestarts") = []
{
    checkDecodes(disassembleI8080, {0xFE, 0x0A}, "CPI 0Ah");
    checkDecodes(disassembleI8080, {0xE6, 0x0F}, "ANI 0Fh");
    checkDecodes(disassembleI8080, {0xD3, 0x10}, "OUT 10h");
    checkDecodes(disassembleI8080, {0xDB, 0x01}, "IN 01h");
    checkDecodes(disassembleI8080, {0xF5}, "PUSH PSW");
    checkDecodes(disassembleI8080, {0xC1}, "POP B");
    checkDecodes(disassembleI8080, {0xE9}, "PCHL");
    checkDecodes(disassembleI8080, {0xF9}, "SPHL");
    checkDecodes(disassembleI8080, {0xE3}, "XTHL");
    checkDecodes(disassembleI8080, {0xEB}, "XCHG");
    checkDecodes(disassembleI8080, {0xFB}, "EI");
    checkDecodes(disassembleI8080, {0xC7}, "RST 0");
    checkDecodes(disassembleI8080, {0xFF}, "RST 7");
};

auto tI8080Undocumented =
    test("I8080Disassembler/showsUnusedCodesAsWhatTheyDo") = []
{
    checkDecodes(disassembleI8080, {0x08}, "NOP");
    checkDecodes(disassembleI8080, {0xCB, 0x00, 0x10}, "JMP 1000h");
    checkDecodes(disassembleI8080, {0xD9}, "RET");
    checkDecodes(disassembleI8080, {0xDD, 0x00, 0x10}, "CALL 1000h");
};

auto tZ80Unprefixed = test("Z80Disassembler/decodesTheMainTable") = []
{
    checkDecodes(disassembleZ80, {0x00}, "NOP");
    checkDecodes(disassembleZ80, {0x3E, 0xFF}, "LD A,0FFh");
    checkDecodes(disassembleZ80, {0x21, 0x34, 0x12}, "LD HL,1234h");
    checkDecodes(disassembleZ80, {0x2A, 0x00, 0x40}, "LD HL,(4000h)");
    checkDecodes(disassembleZ80, {0x32, 0x00, 0x40}, "LD (4000h),A");
    checkDecodes(disassembleZ80, {0x3A, 0x00, 0x40}, "LD A,(4000h)");
    checkDecodes(disassembleZ80, {0x0A}, "LD A,(BC)");
    checkDecodes(disassembleZ80, {0x12}, "LD (DE),A");
    checkDecodes(disassembleZ80, {0x7E}, "LD A,(HL)");
    checkDecodes(disassembleZ80, {0x76}, "HALT");
    checkDecodes(disassembleZ80, {0x08}, "EX AF,AF'");
    checkDecodes(disassembleZ80, {0xD9}, "EXX");
    checkDecodes(disassembleZ80, {0xEB}, "EX DE,HL");
    checkDecodes(disassembleZ80, {0x96}, "SUB (HL)");
    checkDecodes(disassembleZ80, {0x8F}, "ADC A,A");
    checkDecodes(disassembleZ80, {0xFE, 0x10}, "CP 10h");
    checkDecodes(disassembleZ80, {0xD3, 0xFE}, "OUT (0FEh),A");
    checkDecodes(disassembleZ80, {0xDB, 0x01}, "IN A,(01h)");
    checkDecodes(disassembleZ80, {0xC7}, "RST 00h");
    checkDecodes(disassembleZ80, {0xFF}, "RST 38h");
    checkDecodes(disassembleZ80, {0xF5}, "PUSH AF");
    checkDecodes(disassembleZ80, {0xCC, 0x00, 0x20}, "CALL Z,2000h");
    checkDecodes(disassembleZ80, {0xE8}, "RET PE");
    checkDecodes(disassembleZ80, {0xE9}, "JP (HL)");
};

auto tZ80Relative = test("Z80Disassembler/showsRelativeBranchTargets") = []
{
    checkDecodes(disassembleZ80, {0x18, 0xFE}, "JR 1000h");
    checkDecodes(disassembleZ80, {0x20, 0x05}, "JR NZ,1007h");
    checkDecodes(disassembleZ80, {0x38, 0x80}, "JR C,0F82h");
    checkDecodes(disassembleZ80, {0x10, 0xFE}, "DJNZ 1000h");

    auto wrapped = decodeAt(disassembleZ80, 0xFFFE, {0x18, 0x00});
    check(wrapped.text == "JR 0000h", wrapped.text);
};

auto tZ80CB = test("Z80Disassembler/decodesTheCBPage") = []
{
    checkDecodes(disassembleZ80, {0xCB, 0x7C}, "BIT 7,H");
    checkDecodes(disassembleZ80, {0xCB, 0x06}, "RLC (HL)");
    checkDecodes(disassembleZ80, {0xCB, 0x37}, "SLL A");
    checkDecodes(disassembleZ80, {0xCB, 0x38}, "SRL B");
    checkDecodes(disassembleZ80, {0xCB, 0x86}, "RES 0,(HL)");
    checkDecodes(disassembleZ80, {0xCB, 0xFF}, "SET 7,A");
};

auto tZ80ED = test("Z80Disassembler/decodesTheEDPage") = []
{
    checkDecodes(disassembleZ80, {0xED, 0xB0}, "LDIR");
    checkDecodes(disassembleZ80, {0xED, 0xBB}, "OTDR");
    checkDecodes(disassembleZ80, {0xED, 0xA1}, "CPI");
    checkDecodes(disassembleZ80, {0xED, 0x4B, 0x00, 0x20}, "LD BC,(2000h)");
    checkDecodes(disassembleZ80, {0xED, 0x73, 0x00, 0x20}, "LD (2000h),SP");
    checkDecodes(disassembleZ80, {0xED, 0x56}, "IM 1");
    checkDecodes(disassembleZ80, {0xED, 0x5E}, "IM 2");
    checkDecodes(disassembleZ80, {0xED, 0x4D}, "RETI");
    checkDecodes(disassembleZ80, {0xED, 0x45}, "RETN");
    checkDecodes(disassembleZ80, {0xED, 0x78}, "IN A,(C)");
    checkDecodes(disassembleZ80, {0xED, 0x70}, "IN (C)");
    checkDecodes(disassembleZ80, {0xED, 0x71}, "OUT (C),0");
    checkDecodes(disassembleZ80, {0xED, 0x42}, "SBC HL,BC");
    checkDecodes(disassembleZ80, {0xED, 0x7A}, "ADC HL,SP");
    checkDecodes(disassembleZ80, {0xED, 0x44}, "NEG");
    checkDecodes(disassembleZ80, {0xED, 0x47}, "LD I,A");
    checkDecodes(disassembleZ80, {0xED, 0x5F}, "LD A,R");
    checkDecodes(disassembleZ80, {0xED, 0x6F}, "RLD");
    checkDecodes(disassembleZ80, {0xED, 0x00}, "NOP");
};

auto tZ80Index = test("Z80Disassembler/decodesIndexPrefixes") = []
{
    checkDecodes(disassembleZ80, {0xDD, 0x21, 0x34, 0x12}, "LD IX,1234h");
    checkDecodes(disassembleZ80, {0xDD, 0x7E, 0x05}, "LD A,(IX+05h)");
    checkDecodes(disassembleZ80, {0xFD, 0x77, 0xFE}, "LD (IY-02h),A");
    checkDecodes(disassembleZ80, {0xDD, 0x36, 0x05, 0x42}, "LD (IX+05h),42h");
    checkDecodes(disassembleZ80, {0xDD, 0x66, 0x03}, "LD H,(IX+03h)");
    checkDecodes(disassembleZ80, {0xDD, 0x26, 0x12}, "LD IXH,12h");
    checkDecodes(disassembleZ80, {0xFD, 0x7D}, "LD A,IYL");
    checkDecodes(disassembleZ80, {0xDD, 0x34, 0x80}, "INC (IX-80h)");
    checkDecodes(disassembleZ80, {0xDD, 0x86, 0x01}, "ADD A,(IX+01h)");
    checkDecodes(disassembleZ80, {0xDD, 0xE9}, "JP (IX)");
    checkDecodes(disassembleZ80, {0xDD, 0xE3}, "EX (SP),IX");
    checkDecodes(disassembleZ80, {0xFD, 0xF9}, "LD SP,IY");
    checkDecodes(disassembleZ80, {0xDD, 0x09}, "ADD IX,BC");
    checkDecodes(disassembleZ80, {0xDD, 0x29}, "ADD IX,IX");
    checkDecodes(disassembleZ80, {0xFD, 0xE5}, "PUSH IY");
    checkDecodes(disassembleZ80, {0xDD, 0x22, 0x00, 0x40}, "LD (4000h),IX");
    checkDecodes(disassembleZ80, {0xDD, 0xEB}, "EX DE,HL");
    checkDecodes(disassembleZ80, {0xDD, 0x00}, "NOP");

    // A prefix before another prefix is a NOP of its own.
    auto doubled = decodeAt(disassembleZ80, 0x1000, {0xDD, 0xFD, 0x21, 0x00, 0x00});
    check(doubled.text == "NOP" && doubled.length == 1, doubled.text);
};

auto tZ80IndexBits = test("Z80Disassembler/decodesIndexedBitOperations") = []
{
    checkDecodes(disassembleZ80, {0xDD, 0xCB, 0x05, 0x46}, "BIT 0,(IX+05h)");
    checkDecodes(disassembleZ80, {0xDD, 0xCB, 0x05, 0x40}, "BIT 0,(IX+05h)");
    checkDecodes(disassembleZ80, {0xFD, 0xCB, 0xFF, 0x1E}, "RR (IY-01h)");
    checkDecodes(disassembleZ80, {0xDD, 0xCB, 0x01, 0x00}, "RLC (IX+01h),B");
    checkDecodes(disassembleZ80, {0xFD, 0xCB, 0x02, 0xFF}, "SET 7,(IY+02h),A");
    checkDecodes(disassembleZ80, {0xDD, 0xCB, 0x10, 0x9E}, "RES 3,(IX+10h)");
};

auto tM6502Modes = test("M6502Disassembler/decodesEveryAddressingMode") = []
{
    checkDecodes(disassembleM6502, {0xEA}, "NOP");
    checkDecodes(disassembleM6502, {0x0A}, "ASL A");
    checkDecodes(disassembleM6502, {0xA9, 0x12}, "LDA #$12");
    checkDecodes(disassembleM6502, {0xA5, 0x20}, "LDA $20");
    checkDecodes(disassembleM6502, {0xB5, 0x20}, "LDA $20,X");
    checkDecodes(disassembleM6502, {0xB6, 0x10}, "LDX $10,Y");
    checkDecodes(disassembleM6502, {0xAD, 0x34, 0x12}, "LDA $1234");
    checkDecodes(disassembleM6502, {0xBD, 0x34, 0x12}, "LDA $1234,X");
    checkDecodes(disassembleM6502, {0xB9, 0x34, 0x12}, "LDA $1234,Y");
    checkDecodes(disassembleM6502, {0x6C, 0xFC, 0xFF}, "JMP ($FFFC)");
    checkDecodes(disassembleM6502, {0xA1, 0x20}, "LDA ($20,X)");
    checkDecodes(disassembleM6502, {0xB1, 0x20}, "LDA ($20),Y");
    checkDecodes(disassembleM6502, {0xD0, 0xFE}, "BNE $1000");
    checkDecodes(disassembleM6502, {0x10, 0x10}, "BPL $1012");
};

auto tM6502Instructions = test("M6502Disassembler/decodesTheInstructionSet") = []
{
    checkDecodes(disassembleM6502, {0x00}, "BRK");
    checkDecodes(disassembleM6502, {0x20, 0x00, 0xC0}, "JSR $C000");
    checkDecodes(disassembleM6502, {0x60}, "RTS");
    checkDecodes(disassembleM6502, {0x40}, "RTI");
    checkDecodes(disassembleM6502, {0x9A}, "TXS");
    checkDecodes(disassembleM6502, {0x8D, 0x00, 0x02}, "STA $0200");
    checkDecodes(disassembleM6502, {0x2C, 0x00, 0x20}, "BIT $2000");
    checkDecodes(disassembleM6502, {0xE9, 0x01}, "SBC #$01");
    checkDecodes(disassembleM6502, {0xFE, 0x00, 0x10}, "INC $1000,X");
    checkDecodes(disassembleM6502, {0x78}, "SEI");
};

auto tM6502Undocumented = test("M6502Disassembler/namesUndocumentedOpcodes") = []
{
    checkDecodes(disassembleM6502, {0xA7, 0x10}, "LAX $10");
    checkDecodes(disassembleM6502, {0x87, 0x10}, "SAX $10");
    checkDecodes(disassembleM6502, {0x02}, "JAM");
    checkDecodes(disassembleM6502, {0x0C, 0x00, 0x10}, "NOP $1000");
    checkDecodes(disassembleM6502, {0xEB, 0x01}, "SBC #$01");
    checkDecodes(disassembleM6502, {0xCB, 0x02}, "SBX #$02");
    checkDecodes(disassembleM6502, {0x9E, 0x00, 0x10}, "SHX $1000,Y");
    checkDecodes(disassembleM6502, {0xFF, 0x00, 0x10}, "ISC $1000,X");
};

auto tM6809Modes = test("M6809Disassembler/decodesTheAddressingModes") = []
{
    checkDecodes(disassembleM6809, {0x86, 0x12}, "LDA #$12");
    checkDecodes(disassembleM6809, {0xCC, 0x12, 0x34}, "LDD #$1234");
    checkDecodes(disassembleM6809, {0x8E, 0x12, 0x34}, "LDX #$1234");
    checkDecodes(disassembleM6809, {0x96, 0x40}, "LDA <$40");
    checkDecodes(disassembleM6809, {0xB6, 0x12, 0x34}, "LDA $1234");
    checkDecodes(disassembleM6809, {0x0E, 0x20}, "JMP <$20");
    checkDecodes(disassembleM6809, {0x6E, 0x84}, "JMP ,X");
    checkDecodes(disassembleM6809, {0x7E, 0x12, 0x34}, "JMP $1234");
    checkDecodes(disassembleM6809, {0x9D, 0x20}, "JSR <$20");
    checkDecodes(disassembleM6809, {0xDD, 0x40}, "STD <$40");
    checkDecodes(disassembleM6809, {0x4F}, "CLRA");
    checkDecodes(disassembleM6809, {0x5A}, "DECB");
    checkDecodes(disassembleM6809, {0x3D}, "MUL");
};

auto tM6809Indexed = test("M6809Disassembler/decodesEveryIndexedForm") = []
{
    checkDecodes(disassembleM6809, {0xA6, 0x84}, "LDA ,X");
    checkDecodes(disassembleM6809, {0xA6, 0x05}, "LDA $05,X");
    checkDecodes(disassembleM6809, {0xA6, 0x3F}, "LDA -$01,Y");
    checkDecodes(disassembleM6809, {0xA6, 0x80}, "LDA ,X+");
    checkDecodes(disassembleM6809, {0xA6, 0x81}, "LDA ,X++");
    checkDecodes(disassembleM6809, {0xA6, 0xA2}, "LDA ,-Y");
    checkDecodes(disassembleM6809, {0xA6, 0xC3}, "LDA ,--U");
    checkDecodes(disassembleM6809, {0xA6, 0x86}, "LDA A,X");
    checkDecodes(disassembleM6809, {0xA6, 0xE5}, "LDA B,S");
    checkDecodes(disassembleM6809, {0xA6, 0x8B}, "LDA D,X");
    checkDecodes(disassembleM6809, {0xA6, 0x88, 0xF0}, "LDA -$10,X");
    checkDecodes(disassembleM6809, {0xA6, 0x89, 0x01, 0x00}, "LDA $0100,X");
    checkDecodes(disassembleM6809, {0xA6, 0x8C, 0x10}, "LDA $1013,PCR");
    checkDecodes(disassembleM6809, {0xA6, 0x8D, 0xFF, 0xFC}, "LDA $1000,PCR");
    checkDecodes(disassembleM6809, {0xA6, 0x9F, 0x12, 0x34}, "LDA [$1234]");
    checkDecodes(disassembleM6809, {0xA6, 0x94}, "LDA [,X]");
    checkDecodes(disassembleM6809, {0xA6, 0x99, 0x00, 0x10}, "LDA [$10,X]");
    checkDecodes(disassembleM6809, {0x30, 0x01}, "LEAX $01,X");
    checkDecodes(disassembleM6809, {0x10, 0xAE, 0x84}, "LDY ,X");
};

auto tM6809Pages = test("M6809Disassembler/decodesThePrefixedPages") = []
{
    checkDecodes(disassembleM6809, {0x10, 0x8E, 0x12, 0x34}, "LDY #$1234");
    checkDecodes(disassembleM6809, {0x10, 0x83, 0x00, 0x01}, "CMPD #$0001");
    checkDecodes(disassembleM6809, {0x10, 0x9F, 0x40}, "STY <$40");
    checkDecodes(disassembleM6809, {0x10, 0xCE, 0x12, 0x34}, "LDS #$1234");
    checkDecodes(disassembleM6809, {0x10, 0xDF, 0x40}, "STS <$40");
    checkDecodes(disassembleM6809, {0x10, 0xBC, 0x20, 0x00}, "CMPY $2000");
    checkDecodes(disassembleM6809, {0x10, 0x27, 0x00, 0x10}, "LBEQ $1014");
    checkDecodes(disassembleM6809, {0x10, 0x3F}, "SWI2");
    checkDecodes(disassembleM6809, {0x11, 0x83, 0x00, 0x01}, "CMPU #$0001");
    checkDecodes(disassembleM6809, {0x11, 0xAC, 0x84}, "CMPS ,X");
    checkDecodes(disassembleM6809, {0x11, 0x3F}, "SWI3");
};

auto tM6809Branches = test("M6809Disassembler/showsBranchTargets") = []
{
    checkDecodes(disassembleM6809, {0x20, 0xFE}, "BRA $1000");
    checkDecodes(disassembleM6809, {0x26, 0x10}, "BNE $1012");
    checkDecodes(disassembleM6809, {0x16, 0x00, 0x00}, "LBRA $1003");
    checkDecodes(disassembleM6809, {0x17, 0xFF, 0xFD}, "LBSR $1000");
    checkDecodes(disassembleM6809, {0x8D, 0x10}, "BSR $1012");
};

auto tM6809Registers = test("M6809Disassembler/decodesRegisterLists") = []
{
    checkDecodes(disassembleM6809, {0x34, 0x16}, "PSHS A,B,X");
    checkDecodes(disassembleM6809, {0x35, 0xC0}, "PULS U,PC");
    checkDecodes(disassembleM6809, {0x36, 0x40}, "PSHU S");
    checkDecodes(disassembleM6809, {0x1F, 0x89}, "TFR A,B");
    checkDecodes(disassembleM6809, {0x1E, 0x01}, "EXG D,X");
    checkDecodes(disassembleM6809, {0x1A, 0x50}, "ORCC #$50");
};

auto tM6809Illegal = test("M6809Disassembler/marksCodesWithNoInstruction") = []
{
    checkDecodes(disassembleM6809, {0x01}, "???");
    checkDecodes(disassembleM6809, {0x87}, "???");
    checkDecodes(disassembleM6809, {0x10, 0x01}, "???");
    checkDecodes(disassembleM6809, {0x11, 0x8E}, "???");
};
} // namespace
} // namespace DisassemblerTests
