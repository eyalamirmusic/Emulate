// The 6809's instruction set from Motorola's MC6809 datasheet and the
// MC6809-MC6809E Programming Manual: the 8-bit opcode map, the pages behind
// the 10 and 11 prefixes, and the indexed postbyte.
//
// The opcode map repeats each operation over its addressing modes in columns:
// 0x/4x/5x/6x/7x are the read-modify-write group on direct, A, B, indexed and
// extended; 8x/9x/Ax/Bx the A-side arithmetic on immediate, direct, indexed
// and extended, Cx/Dx/Ex/Fx the B side. The table below holds each operation
// once and the high nibble picks the mode.
//
// Operands are written as Motorola's assembler reads them: #$12 immediate,
// <$12 direct, $1234 extended, and the indexed forms ($05,X  A,Y  ,X++
// ,--U  $1234,PCR  [$1234]  [,X] ...), a PC-relative offset shown as the
// address it reaches. A code with no instruction is shown as ??? (one byte, or
// two after a page prefix).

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

enum class Operand : std::uint8_t
{
    none,
    immediate8,
    immediate16,
    direct,
    indexed,
    extended,
    relative8,
    relative16,
    registerPair, // EXG, TFR
    systemStack,  // PSHS, PULS
    userStack     // PSHU, PULU
};

std::size_t slot(int value)
{
    return static_cast<std::size_t>(value);
}

constexpr auto readModifyWrite = std::array<std::string_view, 16> {
    "NEG", "", "", "COM", "LSR", "", "ROR", "ASR",
    "ASL", "ROL", "DEC", "", "INC", "TST", "JMP", "CLR"};

constexpr auto shortBranches = std::array<std::string_view, 16> {
    "BRA", "BRN", "BHI", "BLS", "BHS", "BLO", "BNE", "BEQ",
    "BVC", "BVS", "BPL", "BMI", "BGE", "BLT", "BGT", "BLE"};

constexpr auto longBranches = std::array<std::string_view, 16> {
    "LBRA", "LBRN", "LBHI", "LBLS", "LBHS", "LBLO", "LBNE", "LBEQ",
    "LBVC", "LBVS", "LBPL", "LBMI", "LBGE", "LBLT", "LBGT", "LBLE"};

// Columns 8x to Bx, by low nibble. 8D is BSR, 87 and 8F have no immediate
// form; the rest are the same operation in every mode.
constexpr auto accumulatorA = std::array<std::string_view, 16> {
    "SUBA", "CMPA", "SBCA", "SUBD", "ANDA", "BITA", "LDA", "STA",
    "EORA", "ADCA", "ORA", "ADDA", "CMPX", "JSR", "LDX", "STX"};

// Columns Cx to Fx. CD and CF have no immediate form, CD (and CF) store.
constexpr auto accumulatorB = std::array<std::string_view, 16> {
    "SUBB", "CMPB", "SBCB", "ADDD", "ANDB", "BITB", "LDB", "STB",
    "EORB", "ADCB", "ORB", "ADDB", "LDD", "STD", "LDU", "STU"};

constexpr auto transferRegisters = std::array<std::string_view, 16> {
    "D", "X", "Y", "U", "S", "PC", "?", "?", "A", "B", "CC", "DP", "?", "?", "?", "?"};

constexpr auto indexRegisters = std::array<std::string_view, 4> {"X", "Y", "U", "S"};

struct Decoded
{
    std::string_view name;
    Operand operand = Operand::none;

    // A or B, for the read-modify-write group on an accumulator (NEGA).
    std::string_view suffix {};
};

Operand modeForColumn(int high, bool sixteenBitImmediate)
{
    switch (high & 3)
    {
        case 0:
            return sixteenBitImmediate ? Operand::immediate16 : Operand::immediate8;
        case 1:
            return Operand::direct;
        case 2:
            return Operand::indexed;
        default:
            return Operand::extended;
    }
}

Decoded decodePage1(std::uint8_t opcode)
{
    auto high = opcode >> 4;
    auto low = opcode & 0x0F;

    switch (high)
    {
        case 0x0:
        case 0x6:
        case 0x7:
        {
            auto name = readModifyWrite[slot(low)];
            auto mode = high == 0 ? Operand::direct
                                  : (high == 6 ? Operand::indexed : Operand::extended);
            return {name, name.empty() ? Operand::none : mode};
        }
        case 0x1:
        {
            constexpr auto names = std::array<Decoded, 16> {{
                {},
                {},
                {"NOP", Operand::none},
                {"SYNC", Operand::none},
                {},
                {},
                {"LBRA", Operand::relative16},
                {"LBSR", Operand::relative16},
                {},
                {"DAA", Operand::none},
                {"ORCC", Operand::immediate8},
                {},
                {"ANDCC", Operand::immediate8},
                {"SEX", Operand::none},
                {"EXG", Operand::registerPair},
                {"TFR", Operand::registerPair},
            }};
            return names[slot(low)];
        }
        case 0x2:
            return {shortBranches[slot(low)], Operand::relative8};
        case 0x3:
        {
            constexpr auto names = std::array<Decoded, 16> {{
                {"LEAX", Operand::indexed},
                {"LEAY", Operand::indexed},
                {"LEAS", Operand::indexed},
                {"LEAU", Operand::indexed},
                {"PSHS", Operand::systemStack},
                {"PULS", Operand::systemStack},
                {"PSHU", Operand::userStack},
                {"PULU", Operand::userStack},
                {},
                {"RTS", Operand::none},
                {"ABX", Operand::none},
                {"RTI", Operand::none},
                {"CWAI", Operand::immediate8},
                {"MUL", Operand::none},
                {},
                {"SWI", Operand::none},
            }};
            return names[slot(low)];
        }
        case 0x4:
        case 0x5:
        {
            auto name = readModifyWrite[slot(low)];

            if (name.empty() || low == 0x0E)
                return {};

            return {name, Operand::none, high == 0x4 ? "A" : "B"};
        }
        default:
            break;
    }

    auto isA = high < 0xC;
    auto name = isA ? accumulatorA[slot(low)] : accumulatorB[slot(low)];

    if ((high & 3) == 0)
    {
        if (isA && low == 0x0D)
            return {"BSR", Operand::relative8};

        // Stores and JSR have no immediate form.
        if (low == 0x07 || low == 0x0F || (!isA && low == 0x0D))
            return {};
    }

    auto sixteenBit = low == 0x03 || low == 0x0C || low == 0x0E;
    return {name, modeForColumn(high, sixteenBit)};
}

Decoded decodePage2(std::uint8_t opcode)
{
    auto high = opcode >> 4;
    auto low = opcode & 0x0F;

    if (high == 0x2 && low != 0)
        return {longBranches[slot(low)], Operand::relative16};

    if (opcode == 0x3F)
        return {"SWI2", Operand::none};

    if (high >= 0x8)
    {
        auto isLeftHalf = high < 0xC;

        switch (low)
        {
            case 0x3:
                if (isLeftHalf)
                    return {"CMPD", modeForColumn(high, true)};
                break;
            case 0xC:
                if (isLeftHalf)
                    return {"CMPY", modeForColumn(high, true)};
                break;
            case 0xE:
                return {isLeftHalf ? "LDY" : "LDS", modeForColumn(high, true)};
            case 0xF:
                if ((high & 3) != 0)
                    return {isLeftHalf ? "STY" : "STS", modeForColumn(high, true)};
                break;
            default:
                break;
        }
    }

    return {};
}

Decoded decodePage3(std::uint8_t opcode)
{
    auto high = opcode >> 4;
    auto low = opcode & 0x0F;

    if (opcode == 0x3F)
        return {"SWI3", Operand::none};

    if (high >= 0x8 && high < 0xC)
    {
        if (low == 0x3)
            return {"CMPU", modeForColumn(high, true)};

        if (low == 0xC)
            return {"CMPS", modeForColumn(high, true)};
    }

    return {};
}

// The postbyte and any offset after it. PC-relative offsets count from the
// end of the whole instruction, which the offset itself ends.
std::string indexedText(ByteReader& reader)
{
    auto postbyte = reader.next();
    auto reg = indexRegisters[slot((postbyte >> 5) & 3)];

    if ((postbyte & 0x80) == 0)
    {
        auto offset = static_cast<int>(postbyte & 0x1F);

        if (offset >= 0x10)
            offset -= 0x20;

        return compose("{},{}", motorolaSigned(offset), reg);
    }

    auto indirect = (postbyte & 0x10) != 0;
    auto text = std::string {};

    switch (postbyte & 0x0F)
    {
        case 0x0:
            text = compose(",{}+", reg);
            break;
        case 0x1:
            text = compose(",{}++", reg);
            break;
        case 0x2:
            text = compose(",-{}", reg);
            break;
        case 0x3:
            text = compose(",--{}", reg);
            break;
        case 0x4:
            text = compose(",{}", reg);
            break;
        case 0x5:
            text = compose("B,{}", reg);
            break;
        case 0x6:
            text = compose("A,{}", reg);
            break;
        case 0x8:
        {
            auto offset = static_cast<std::int8_t>(reader.next());
            text = compose("{},{}", motorolaSigned(offset), reg);
            break;
        }
        case 0x9:
        {
            auto offset = static_cast<std::int16_t>(reader.nextBigEndian());
            text = compose("{},{}", motorolaSigned(offset), reg);
            break;
        }
        case 0xB:
            text = compose("D,{}", reg);
            break;
        case 0xC:
        {
            auto offset = static_cast<std::int8_t>(reader.next());
            text = compose("{},PCR",
                          motorolaHex16(reader.getNextAddress()
                                        + static_cast<std::uint32_t>(offset)));
            break;
        }
        case 0xD:
        {
            auto offset = static_cast<std::int16_t>(reader.nextBigEndian());
            text = compose("{},PCR",
                          motorolaHex16(reader.getNextAddress()
                                        + static_cast<std::uint32_t>(offset)));
            break;
        }
        case 0xF:
            text = motorolaHex16(reader.nextBigEndian());
            break;
        default:
            text = "???";
            break;
    }

    return indirect ? compose("[{}]", text) : text;
}

std::string stackText(std::uint8_t mask, std::string_view otherStack)
{
    constexpr auto names =
        std::array<std::string_view, 8> {"CC", "A", "B", "DP", "X", "Y", "", "PC"};

    auto text = std::string {};

    for (auto bit = 0; bit < 8; ++bit)
    {
        if ((mask & (1 << bit)) == 0)
            continue;

        if (!text.empty())
            text += ",";

        text += bit == 6 ? otherStack : names[slot(bit)];
    }

    return text;
}

std::string operandText(ByteReader& reader, Operand operand)
{
    switch (operand)
    {
        case Operand::none:
            return {};
        case Operand::immediate8:
            return compose("#{}", motorolaHex8(reader.next()));
        case Operand::immediate16:
            return compose("#{}", motorolaHex16(reader.nextBigEndian()));
        case Operand::direct:
            return compose("<{}", motorolaHex8(reader.next()));
        case Operand::indexed:
            return indexedText(reader);
        case Operand::extended:
            return motorolaHex16(reader.nextBigEndian());
        case Operand::relative8:
        {
            auto offset = static_cast<std::int8_t>(reader.next());
            return motorolaHex16(reader.getNextAddress()
                                 + static_cast<std::uint32_t>(offset));
        }
        case Operand::relative16:
        {
            auto offset = static_cast<std::int16_t>(reader.nextBigEndian());
            return motorolaHex16(reader.getNextAddress()
                                 + static_cast<std::uint32_t>(offset));
        }
        case Operand::registerPair:
        {
            auto postbyte = reader.next();
            return compose("{},{}",
                          transferRegisters[slot(postbyte >> 4)],
                          transferRegisters[slot(postbyte & 0x0F)]);
        }
        case Operand::systemStack:
            return stackText(reader.next(), "U");
        case Operand::userStack:
            return stackText(reader.next(), "S");
    }

    return {};
}
} // namespace

Instruction disassembleM6809(const PeekFunction& peek, std::uint32_t address)
{
    auto reader = ByteReader {peek, address};
    auto opcode = reader.next();
    auto decoded = Decoded {};

    if (opcode == 0x10)
        decoded = decodePage2(reader.next());
    else if (opcode == 0x11)
        decoded = decodePage3(reader.next());
    else
        decoded = decodePage1(opcode);

    if (decoded.name.empty())
        return reader.finish("???");

    auto name = compose("{}{}", decoded.name, decoded.suffix);
    auto operand = operandText(reader, decoded.operand);

    if (operand.empty())
        return reader.finish(name);

    return reader.finish(compose("{} {}", name, operand));
}

} // namespace Emulate
