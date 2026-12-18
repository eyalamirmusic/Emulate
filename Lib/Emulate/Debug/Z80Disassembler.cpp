// The Z80's instruction set from Zilog's Z80 CPU User Manual, decoded the way
// its opcode tables are laid out: two bits of group, three of y and three of z,
// with y split again into a register pair p and a bit q where the tables pair
// instructions up. The prefixes:
//
//   CB    rotates, shifts and bit operations on a register or (HL)
//   ED    the extended set: block moves and searches, 16-bit arithmetic with
//         carry, port I/O through C, the interrupt modes, I and R
//   DD/FD the same instruction with IX/IY in place of HL; (HL) becomes
//         (IX+d), and H and L become IXH and IXL where (HL) is not also used
//   DDCB/FDCB d op   the CB set on (IX+d), the undocumented forms also copying
//         the result into a register
//
// An index prefix in front of an instruction that does not use HL changes
// nothing, and is shown as part of that instruction. One in front of another
// prefix (DD DD, DD ED) is shown alone, as the chip treats it: a NOP.

#include "Disassembler.h"
#include "DisassemblerText.h"

#include <eacp/Core/Utils/Format.h>

#include <array>
#include <string>
#include <string_view>

namespace Emulate
{
namespace
{
using namespace DisassemblerText;

constexpr auto conditionNames =
    std::array<std::string_view, 8> {"NZ", "Z", "NC", "C", "PO", "PE", "P", "M"};

constexpr auto aluNames = std::array<std::string_view, 8> {
    "ADD A,", "ADC A,", "SUB ", "SBC A,", "AND ", "XOR ", "OR ", "CP "};

constexpr auto rotateNames = std::array<std::string_view, 8> {
    "RLC", "RRC", "RL", "RR", "SLA", "SRA", "SLL", "SRL"};

constexpr auto accumulatorOps = std::array<std::string_view, 8> {
    "RLCA", "RRCA", "RLA", "RRA", "DAA", "CPL", "SCF", "CCF"};

constexpr auto interruptModes = std::array<int, 8> {0, 0, 1, 2, 0, 0, 1, 2};

constexpr auto blockOps = std::array<std::array<std::string_view, 4>, 4> {{
    {"LDI", "CPI", "INI", "OUTI"},
    {"LDD", "CPD", "IND", "OUTD"},
    {"LDIR", "CPIR", "INIR", "OTIR"},
    {"LDDR", "CPDR", "INDR", "OTDR"},
}};

std::size_t slot(int value)
{
    return static_cast<std::size_t>(value);
}

std::string displacementText(std::string_view indexName, std::uint8_t byte)
{
    auto offset = static_cast<int>(static_cast<std::int8_t>(byte));

    if (offset < 0)
        return compose("({}-{})", indexName, intelHex8(static_cast<std::uint32_t>(-offset)));

    return compose("({}+{})", indexName, intelHex8(static_cast<std::uint32_t>(offset)));
}

// One instruction being decoded: which of HL, IX or IY the prefix selects, and
// the (IX+d) displacement, read the first time an operand needs it.
class Decoder
{
public:
    Decoder(ByteReader& readerToUse, std::string_view indexToUse)
        : reader(readerToUse)
        , indexName(indexToUse)
    {
    }

    std::string decode(std::uint8_t opcode)
    {
        auto x = opcode >> 6;
        auto y = (opcode >> 3) & 7;
        auto z = opcode & 7;

        switch (x)
        {
            case 0:
                return decodeGroup0(y, z);
            case 1:
                if (y == 6 && z == 6)
                    return "HALT";

                // With (IX+d) on one side, the other side keeps plain H and L.
                if (y == 6 || z == 6)
                    return compose("LD {},{}", memoryOr(y), memoryOr(z));

                return compose("LD {},{}", reg(y), reg(z));
            case 2:
                return compose("{}{}", aluNames[slot(y)], reg(z));
            default:
                return decodeGroup3(y, z);
        }
    }

private:
    bool isIndexed() const noexcept { return indexName != "HL"; }

    std::string pair(int p) const
    {
        constexpr auto names = std::array<std::string_view, 4> {"BC", "DE", "HL", "SP"};
        return p == 2 ? std::string {indexName} : std::string {names[slot(p)]};
    }

    std::string stackPair(int p) const
    {
        constexpr auto names = std::array<std::string_view, 4> {"BC", "DE", "HL", "AF"};
        return p == 2 ? std::string {indexName} : std::string {names[slot(p)]};
    }

    std::string memory()
    {
        if (!isIndexed())
            return "(HL)";

        if (!hasDisplacement)
        {
            displacement = reader.next();
            hasDisplacement = true;
        }

        return displacementText(indexName, displacement);
    }

    // Register r, with IXH/IXL standing in for H/L under a prefix.
    std::string reg(int r)
    {
        constexpr auto names =
            std::array<std::string_view, 8> {"B", "C", "D", "E", "H", "L", "", "A"};

        if (r == 6)
            return memory();

        if (isIndexed() && (r == 4 || r == 5))
            return compose("{}{}", indexName, r == 4 ? "H" : "L");

        return std::string {names[slot(r)]};
    }

    // Register r with plain H and L, for an instruction that also uses (IX+d).
    std::string memoryOr(int r)
    {
        constexpr auto names =
            std::array<std::string_view, 8> {"B", "C", "D", "E", "H", "L", "", "A"};

        if (r == 6)
            return memory();

        return std::string {names[slot(r)]};
    }

    std::string relativeTarget()
    {
        auto offset = static_cast<std::int8_t>(reader.next());
        return intelHex16(reader.getNextAddress() + static_cast<std::uint32_t>(offset));
    }

    std::string word() { return intelHex16(reader.nextLittleEndian()); }

    std::string decodeGroup0(int y, int z)
    {
        auto p = y >> 1;
        auto q = y & 1;

        switch (z)
        {
            case 0:
                switch (y)
                {
                    case 0:
                        return "NOP";
                    case 1:
                        return "EX AF,AF'";
                    case 2:
                        return compose("DJNZ {}", relativeTarget());
                    case 3:
                        return compose("JR {}", relativeTarget());
                    default:
                        return compose(
                            "JR {},{}", conditionNames[slot(y - 4)], relativeTarget());
                }
            case 1:
                if (q == 0)
                    return compose("LD {},{}", pair(p), word());
                return compose("ADD {},{}", indexName, pair(p));
            case 2:
                switch (y)
                {
                    case 0:
                        return "LD (BC),A";
                    case 1:
                        return "LD A,(BC)";
                    case 2:
                        return "LD (DE),A";
                    case 3:
                        return "LD A,(DE)";
                    case 4:
                        return compose("LD ({}),{}", word(), indexName);
                    case 5:
                        return compose("LD {},({})", indexName, word());
                    case 6:
                        return compose("LD ({}),A", word());
                    default:
                        return compose("LD A,({})", word());
                }
            case 3:
                return compose("{} {}", q == 0 ? "INC" : "DEC", pair(p));
            case 4:
                return compose("INC {}", reg(y));
            case 5:
                return compose("DEC {}", reg(y));
            case 6:
            {
                // LD (IX+d),n: the displacement comes before the value.
                auto target = reg(y);
                return compose("LD {},{}", target, intelHex8(reader.next()));
            }
            default:
                return std::string {accumulatorOps[slot(y)]};
        }
    }

    std::string decodeGroup3(int y, int z)
    {
        auto p = y >> 1;
        auto q = y & 1;

        switch (z)
        {
            case 0:
                return compose("RET {}", conditionNames[slot(y)]);
            case 1:
                if (q == 0)
                    return compose("POP {}", stackPair(p));

                switch (p)
                {
                    case 0:
                        return "RET";
                    case 1:
                        return "EXX";
                    case 2:
                        return compose("JP ({})", indexName);
                    default:
                        return compose("LD SP,{}", indexName);
                }
            case 2:
                return compose("JP {},{}", conditionNames[slot(y)], word());
            case 3:
                switch (y)
                {
                    case 0:
                        return compose("JP {}", word());
                    case 2:
                        return compose("OUT ({}),A", intelHex8(reader.next()));
                    case 3:
                        return compose("IN A,({})", intelHex8(reader.next()));
                    case 4:
                        return compose("EX (SP),{}", indexName);
                    case 5:
                        return "EX DE,HL";
                    case 6:
                        return "DI";
                    case 7:
                        return "EI";
                    default:
                        return {}; // CB, handled by the caller.
                }
            case 4:
                return compose("CALL {},{}", conditionNames[slot(y)], word());
            case 5:
                if (q == 0)
                    return compose("PUSH {}", stackPair(p));
                return compose("CALL {}", word());
            case 6:
                return compose("{}{}", aluNames[slot(y)], intelHex8(reader.next()));
            default:
                return compose("RST {}", intelHex8(static_cast<std::uint32_t>(y * 8)));
        }
    }

    ByteReader& reader;
    std::string_view indexName;
    std::uint8_t displacement = 0;
    bool hasDisplacement = false;
};

std::string decodeBitOp(int x, int y, std::string_view operand)
{
    switch (x)
    {
        case 0:
            return compose("{} {}", rotateNames[slot(y)], operand);
        case 1:
            return compose("BIT {},{}", y, operand);
        case 2:
            return compose("RES {},{}", y, operand);
        default:
            return compose("SET {},{}", y, operand);
    }
}

std::string decodeCB(ByteReader& reader)
{
    constexpr auto names =
        std::array<std::string_view, 8> {"B", "C", "D", "E", "H", "L", "(HL)", "A"};

    auto opcode = reader.next();
    return decodeBitOp(opcode >> 6, (opcode >> 3) & 7, names[slot(opcode & 7)]);
}

// DDCB d op: the displacement comes before the opcode. Every form works on
// (IX+d); apart from BIT, a register field other than 6 also gets the result.
std::string decodeIndexedCB(ByteReader& reader, std::string_view indexName)
{
    constexpr auto names =
        std::array<std::string_view, 8> {"B", "C", "D", "E", "H", "L", "", "A"};

    auto operand = displacementText(indexName, reader.next());
    auto opcode = reader.next();
    auto x = opcode >> 6;
    auto y = (opcode >> 3) & 7;
    auto z = opcode & 7;

    auto text = decodeBitOp(x, y, operand);

    if (x != 1 && z != 6)
        text += compose(",{}", names[slot(z)]);

    return text;
}

std::string decodeED(ByteReader& reader)
{
    constexpr auto names =
        std::array<std::string_view, 8> {"B", "C", "D", "E", "H", "L", "", "A"};
    constexpr auto pairs = std::array<std::string_view, 4> {"BC", "DE", "HL", "SP"};

    auto opcode = reader.next();
    auto x = opcode >> 6;
    auto y = (opcode >> 3) & 7;
    auto z = opcode & 7;
    auto p = y >> 1;
    auto q = y & 1;

    if (x == 2 && z <= 3 && y >= 4)
        return std::string {blockOps[slot(y - 4)][slot(z)]};

    if (x != 1)
        return "NOP";

    switch (z)
    {
        case 0:
            return y == 6 ? "IN (C)" : compose("IN {},(C)", names[slot(y)]);
        case 1:
            return y == 6 ? "OUT (C),0" : compose("OUT (C),{}", names[slot(y)]);
        case 2:
            return compose("{} HL,{}", q == 0 ? "SBC" : "ADC", pairs[slot(p)]);
        case 3:
        {
            auto word = intelHex16(reader.nextLittleEndian());

            if (q == 0)
                return compose("LD ({}),{}", word, pairs[slot(p)]);
            return compose("LD {},({})", pairs[slot(p)], word);
        }
        case 4:
            return "NEG";
        case 5:
            return y == 1 ? "RETI" : "RETN";
        case 6:
            return compose("IM {}", interruptModes[slot(y)]);
        default:
        {
            constexpr auto names7 = std::array<std::string_view, 8> {
                "LD I,A", "LD R,A", "LD A,I", "LD A,R", "RRD", "RLD", "NOP", "NOP"};
            return std::string {names7[slot(y)]};
        }
    }
}

std::string decodeUnprefixed(ByteReader& reader,
                             std::uint8_t opcode,
                             std::string_view indexName)
{
    if (opcode == 0xCB)
        return indexName == "HL" ? decodeCB(reader)
                                 : decodeIndexedCB(reader, indexName);

    auto decoder = Decoder {reader, indexName};
    return decoder.decode(opcode);
}
} // namespace

Instruction disassembleZ80(const PeekFunction& peek, std::uint32_t address)
{
    auto reader = ByteReader {peek, address};
    auto opcode = reader.next();

    if (opcode == 0xED)
        return reader.finish(decodeED(reader));

    if (opcode == 0xDD || opcode == 0xFD)
    {
        auto indexName = opcode == 0xDD ? "IX" : "IY";
        auto next = peek(reader.getNextAddress());

        if (next == 0xDD || next == 0xFD || next == 0xED)
            return reader.finish("NOP");

        return reader.finish(decodeUnprefixed(reader, reader.next(), indexName));
    }

    return reader.finish(decodeUnprefixed(reader, opcode, "HL"));
}

} // namespace Emulate
