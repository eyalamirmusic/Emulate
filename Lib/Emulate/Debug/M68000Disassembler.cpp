// The 68000's instruction set from Motorola's M68000 Family Programmer's
// Reference Manual, as the MC68000 implements it: the sixteen opcode lines
// split by their high nibble, each instruction checked against the
// addressing modes it accepts, so an encoding the chip rejects (or one only
// a later family member has) comes back as DC.W.
//
// Operands are written as Motorola's assembler reads them: D0, A0, (A0),
// (A0)+, -(A0), $10(A0), -$02(A0,D1.W), ($1234).W, ($00012345).L, #$12,
// and PC-relative operands and branches as the address they reach
// ($001234(PC), BNE.S $001234). Sizes are suffixes (.B .W .L, .S for a short
// branch). MOVEM lists registers in ranges (D0-D3/A0/A6-A7), the same way
// whichever order the mask holds them in.

#include "Disassembler.h"
#include "DisassemblerText.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace Emulate
{
namespace
{
using namespace DisassemblerText;

constexpr std::uint32_t addressMask = 0x00FFFFFF;

enum class Size
{
    byte,
    word,
    longword
};

// The twelve addressing modes in the order the mode field (and, for mode 7,
// the register field) numbers them, so a set of them is a bit mask.
enum Mode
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

constexpr std::uint16_t bitOf(Mode mode)
{
    return static_cast<std::uint16_t>(1 << mode);
}

// The operand classes the manual names for what each instruction accepts.
constexpr std::uint16_t allModes = 0x0FFF;
constexpr std::uint16_t dataModes = allModes & ~bitOf(addressRegister);
constexpr std::uint16_t memoryModes = dataModes & ~bitOf(dataRegister);
constexpr std::uint16_t controlModes =
    bitOf(indirect) | bitOf(displacement) | bitOf(indexed) | bitOf(absoluteShort)
    | bitOf(absoluteLong) | bitOf(pcDisplacement) | bitOf(pcIndexed);
constexpr std::uint16_t alterableModes =
    allModes & ~(bitOf(pcDisplacement) | bitOf(pcIndexed) | bitOf(immediate));
constexpr std::uint16_t dataAlterableModes = dataModes & alterableModes;
constexpr std::uint16_t memoryAlterableModes = memoryModes & alterableModes;
constexpr std::uint16_t controlAlterableModes = controlModes & alterableModes;

constexpr auto conditions = std::array<std::string_view, 16> {
    "T", "F", "HI", "LS", "CC", "CS", "NE", "EQ",
    "VC", "VS", "PL", "MI", "GE", "LT", "GT", "LE"};

std::size_t slot(int value)
{
    return static_cast<std::size_t>(value);
}

int field(std::uint16_t opcode, int shift, int mask)
{
    return (opcode >> shift) & mask;
}

std::string_view suffixOf(Size size)
{
    switch (size)
    {
        case Size::byte:
            return ".B";
        case Size::word:
            return ".W";
        default:
            return ".L";
    }
}

// The size field most instructions keep in bits 6-7; 3 is no size.
bool sizeField(std::uint16_t opcode, Size& size)
{
    switch (field(opcode, 6, 3))
    {
        case 0:
            size = Size::byte;
            return true;
        case 1:
            size = Size::word;
            return true;
        case 2:
            size = Size::longword;
            return true;
        default:
            return false;
    }
}

std::string hex(std::uint32_t value, int digits)
{
    switch (digits)
    {
        case 2:
            return compose("${:02X}", value & 0xFF);
        case 4:
            return compose("${:04X}", value & 0xFFFF);
        case 6:
            return compose("${:06X}", value & addressMask);
        default:
            return compose("${:08X}", value);
    }
}

std::string signedWord(std::uint16_t value)
{
    return motorolaSigned(static_cast<std::int16_t>(value));
}

std::string signedByte(std::uint32_t value)
{
    return motorolaSigned(static_cast<std::int8_t>(value & 0xFF));
}

// The register list of a MOVEM mask, bit 0 being D0 and bit 15 A7 (or the
// reverse, for a predecrement destination).
std::string registerList(std::uint16_t mask, bool isReversed)
{
    if (isReversed)
    {
        auto reversed = std::uint16_t {0};

        for (auto bit = 0; bit < 16; ++bit)
            if ((mask & (1 << bit)) != 0)
                reversed = static_cast<std::uint16_t>(reversed | (0x8000 >> bit));

        mask = reversed;
    }

    if (mask == 0)
        return "#$0000";

    auto text = std::string {};

    for (auto group = 0; group < 2; ++group)
    {
        auto letter = group == 0 ? 'D' : 'A';
        auto bits = (mask >> (group * 8)) & 0xFF;

        for (auto first = 0; first < 8; ++first)
        {
            if ((bits & (1 << first)) == 0)
                continue;

            auto last = first;

            while (last < 7 && (bits & (1 << (last + 1))) != 0)
                ++last;

            if (!text.empty())
                text += '/';

            text += compose("{}{}", letter, first);

            if (last > first)
                text += compose("-{}{}", letter, last);

            first = last;
        }
    }

    return text;
}

// Decodes one instruction. Every check that can reject the opcode is made
// before its extension words are read; an empty result is DC.W.
class Decoder
{
public:
    explicit Decoder(ByteReader& readerToUse)
        : reader(readerToUse)
    {
    }

    std::string decode(std::uint16_t opcode)
    {
        switch (opcode >> 12)
        {
            case 0x0:
                return line0(opcode);
            case 0x1:
                return move(opcode, Size::byte);
            case 0x2:
                return move(opcode, Size::longword);
            case 0x3:
                return move(opcode, Size::word);
            case 0x4:
                return line4(opcode);
            case 0x5:
                return line5(opcode);
            case 0x6:
                return branch(opcode);
            case 0x7:
                return moveq(opcode);
            case 0x8:
                return orAnd(opcode, "OR", "DIVU", "DIVS", "SBCD");
            case 0x9:
                return addSub(opcode, "SUB");
            case 0xB:
                return line11(opcode);
            case 0xC:
                return orAnd(opcode, "AND", "MULU", "MULS", "ABCD");
            case 0xD:
                return addSub(opcode, "ADD");
            case 0xE:
                return shift(opcode);
            default:
                return {};
        }
    }

private:
    std::uint16_t nextWord() { return reader.nextBigEndian(); }

    std::uint32_t nextLong()
    {
        auto high = static_cast<std::uint32_t>(nextWord());
        return (high << 16) | nextWord();
    }

    static Mode modeOf(int mode, int reg)
    {
        if (mode < 7)
            return static_cast<Mode>(mode);

        return reg <= 4 ? static_cast<Mode>(absoluteShort + reg) : invalidMode;
    }

    // The effective address in an opcode's low six bits.
    static Mode sourceMode(std::uint16_t opcode)
    {
        return modeOf(field(opcode, 3, 7), field(opcode, 0, 7));
    }

    static bool accepts(Mode mode, std::uint16_t modes)
    {
        return mode != invalidMode && (modes & bitOf(mode)) != 0;
    }

    // Data and address register direct, less An for a byte operand.
    static std::uint16_t sized(std::uint16_t modes, Size size)
    {
        return size == Size::byte ? static_cast<std::uint16_t>(modes & ~bitOf(addressRegister))
                                  : modes;
    }

    std::string indexText(std::string_view base, std::uint16_t extension)
    {
        auto indexLetter = (extension & 0x8000) != 0 ? 'A' : 'D';
        auto indexSize = (extension & 0x0800) != 0 ? 'L' : 'W';

        return compose("({},{}{}.{})",
                       base,
                       indexLetter,
                       field(extension, 12, 7),
                       indexSize);
    }

    // Reads the extension words of the operand, and writes it.
    std::string operand(Mode mode, int reg, Size size)
    {
        switch (mode)
        {
            case dataRegister:
                return compose("D{}", reg);
            case addressRegister:
                return compose("A{}", reg);
            case indirect:
                return compose("(A{})", reg);
            case postIncrement:
                return compose("(A{})+", reg);
            case preDecrement:
                return compose("-(A{})", reg);
            case displacement:
                return compose("{}(A{})", signedWord(nextWord()), reg);
            case indexed:
            {
                auto extension = nextWord();
                return signedByte(extension)
                       + indexText(compose("A{}", reg), extension);
            }
            case absoluteShort:
                return compose("({}).W", hex(nextWord(), 4));
            case absoluteLong:
                return compose("({}).L", hex(nextLong(), 8));
            case pcDisplacement:
            {
                auto base = reader.getNextAddress();
                auto offset = static_cast<std::int16_t>(nextWord());
                return hex(base + static_cast<std::uint32_t>(offset), 6) + "(PC)";
            }
            case pcIndexed:
            {
                auto base = reader.getNextAddress();
                auto extension = nextWord();
                auto offset = static_cast<std::int8_t>(extension & 0xFF);
                return hex(base + static_cast<std::uint32_t>(offset), 6)
                       + indexText("PC", extension);
            }
            case immediate:
                switch (size)
                {
                    case Size::byte:
                        return "#" + hex(nextWord(), 2);
                    case Size::word:
                        return "#" + hex(nextWord(), 4);
                    default:
                        return "#" + hex(nextLong(), 8);
                }
            default:
                return {};
        }
    }

    std::string operand(std::uint16_t opcode, Size size)
    {
        return operand(sourceMode(opcode), field(opcode, 0, 7), size);
    }

    // A branch displacement word, read now, as the address it reaches.
    std::string wordTarget()
    {
        auto base = reader.getNextAddress();
        auto offset = static_cast<std::int16_t>(nextWord());
        return hex(base + static_cast<std::uint32_t>(offset), 6);
    }

    // ------------------------------------------------------------ line 0

    std::string line0(std::uint16_t opcode)
    {
        if ((opcode & 0x0100) != 0)
            return dynamicBit(opcode);

        auto selector = field(opcode, 9, 7);

        if (selector == 4)
            return staticBit(opcode);

        constexpr auto names = std::array<std::string_view, 8> {
            "ORI", "ANDI", "SUBI", "ADDI", "", "EORI", "CMPI", ""};
        auto name = names[slot(selector)];

        if (name.empty())
            return {};

        // ORI, ANDI and EORI to CCR (byte) and SR (word).
        if ((opcode & 0x003F) == 0x003C && (selector == 0 || selector == 1 || selector == 5))
        {
            if (field(opcode, 6, 3) == 0)
                return compose("{} #{},CCR", name, hex(nextWord(), 2));

            if (field(opcode, 6, 3) == 1)
                return compose("{} #{},SR", name, hex(nextWord(), 4));

            return {};
        }

        auto size = Size::byte;

        if (!sizeField(opcode, size) || !accepts(sourceMode(opcode), dataAlterableModes))
            return {};

        auto source = operand(immediate, 0, size);
        return compose("{}{} {},{}", name, suffixOf(size), source, operand(opcode, size));
    }

    std::string dynamicBit(std::uint16_t opcode)
    {
        auto dataReg = field(opcode, 9, 7);

        if (field(opcode, 3, 7) == 1)
        {
            // MOVEP: d16(Ay) with Dx, word or long, either way.
            auto opmode = field(opcode, 6, 3);
            auto suffix = (opmode & 1) != 0 ? ".L" : ".W";
            auto memory = compose("{}(A{})", signedWord(nextWord()), field(opcode, 0, 7));

            if (opmode < 2)
                return compose("MOVEP{} {},D{}", suffix, memory, dataReg);

            return compose("MOVEP{} D{},{}", suffix, dataReg, memory);
        }

        constexpr auto names = std::array<std::string_view, 4> {"BTST", "BCHG", "BCLR", "BSET"};
        auto type = field(opcode, 6, 3);
        auto modes = type == 0 ? dataModes : dataAlterableModes;

        if (!accepts(sourceMode(opcode), modes))
            return {};

        return compose("{} D{},{}", names[slot(type)], dataReg, operand(opcode, Size::byte));
    }

    std::string staticBit(std::uint16_t opcode)
    {
        constexpr auto names = std::array<std::string_view, 4> {"BTST", "BCHG", "BCLR", "BSET"};
        auto type = field(opcode, 6, 3);
        auto modes = type == 0 ? static_cast<std::uint16_t>(dataModes & ~bitOf(immediate))
                               : dataAlterableModes;

        if (!accepts(sourceMode(opcode), modes))
            return {};

        auto bit = nextWord() & 0xFF;
        return compose("{} #{},{}", names[slot(type)], bit, operand(opcode, Size::byte));
    }

    // ------------------------------------------------------ lines 1 to 3

    std::string move(std::uint16_t opcode, Size size)
    {
        auto source = sourceMode(opcode);
        auto destinationReg = field(opcode, 9, 7);
        auto destination = modeOf(field(opcode, 6, 7), destinationReg);

        if (!accepts(source, sized(allModes, size)))
            return {};

        if (destination == addressRegister)
        {
            if (size == Size::byte)
                return {};

            auto from = operand(opcode, size);
            return compose("MOVEA{} {},A{}", suffixOf(size), from, destinationReg);
        }

        if (!accepts(destination, dataAlterableModes))
            return {};

        auto from = operand(opcode, size);
        auto to = operand(destination, destinationReg, size);
        return compose("MOVE{} {},{}", suffixOf(size), from, to);
    }

    // ------------------------------------------------------------ line 4

    std::string line4(std::uint16_t opcode)
    {
        auto dataReg = field(opcode, 9, 7);
        auto mode = sourceMode(opcode);

        if ((opcode & 0x0100) != 0)
        {
            switch (field(opcode, 6, 3))
            {
                case 2:
                    if (!accepts(mode, dataModes))
                        return {};

                    return compose("CHK.W {},D{}", operand(opcode, Size::word), dataReg);
                case 3:
                    if (!accepts(mode, controlModes))
                        return {};

                    return compose("LEA {},A{}", operand(opcode, Size::longword), dataReg);
                default:
                    return {};
            }
        }

        auto size = Size::byte;
        auto hasSize = sizeField(opcode, size);

        switch (dataReg)
        {
            case 0:
                return singleOperand(opcode, "NEGX", "MOVE SR,{}", size, hasSize);
            case 1:
                return hasSize ? singleOperand(opcode, "CLR", "", size, true) : std::string {};
            case 2:
                return singleOperand(opcode, "NEG", "MOVE {},CCR", size, hasSize);
            case 3:
                return singleOperand(opcode, "NOT", "MOVE {},SR", size, hasSize);
            case 4:
                return line4Group8(opcode);
            case 5:
                return line4GroupA(opcode, size, hasSize);
            case 6:
                return line4GroupC(opcode);
            default:
                return line4GroupE(opcode);
        }
    }

    // NEGX, CLR, NEG and NOT on their sizes; the size 3 form names a move
    // to or from the status register, whose operand goes in at {}.
    std::string singleOperand(std::uint16_t opcode,
                              std::string_view name,
                              std::string_view statusPattern,
                              Size size,
                              bool hasSize)
    {
        auto mode = sourceMode(opcode);

        if (hasSize)
        {
            if (!accepts(mode, dataAlterableModes))
                return {};

            return compose("{}{} {}", name, suffixOf(size), operand(opcode, size));
        }

        // MOVE from SR writes its operand; the moves to CCR and SR read it.
        auto isFromStatus = statusPattern.starts_with("MOVE SR");

        if (!accepts(mode, isFromStatus ? dataAlterableModes : dataModes))
            return {};

        return compose(statusPattern, operand(opcode, Size::word));
    }

    // 4800-48FF: NBCD, SWAP, PEA, EXT and MOVEM registers to memory.
    std::string line4Group8(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);
        auto reg = field(opcode, 0, 7);

        switch (field(opcode, 6, 3))
        {
            case 0:
                if (!accepts(mode, dataAlterableModes))
                    return {};

                return "NBCD " + operand(opcode, Size::byte);
            case 1:
                if (mode == dataRegister)
                    return compose("SWAP D{}", reg);

                if (!accepts(mode, controlModes))
                    return {};

                return "PEA " + operand(opcode, Size::longword);
            default:
            {
                auto size = field(opcode, 6, 3) == 2 ? Size::word : Size::longword;

                if (mode == dataRegister)
                    return compose("EXT{} D{}", suffixOf(size), reg);

                if (!accepts(mode, controlAlterableModes | bitOf(preDecrement)))
                    return {};

                auto list = registerList(nextWord(), mode == preDecrement);
                return compose("MOVEM{} {},{}", suffixOf(size), list, operand(opcode, size));
            }
        }
    }

    // 4A00-4AFF: TST, TAS and ILLEGAL.
    std::string line4GroupA(std::uint16_t opcode, Size size, bool hasSize)
    {
        auto mode = sourceMode(opcode);

        if (opcode == 0x4AFC)
            return "ILLEGAL";

        if (!accepts(mode, dataAlterableModes))
            return {};

        if (!hasSize)
            return "TAS " + operand(opcode, Size::byte);

        return compose("TST{} {}", suffixOf(size), operand(opcode, size));
    }

    // 4C80-4CFF: MOVEM memory to registers.
    std::string line4GroupC(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);

        if (field(opcode, 7, 1) == 0
            || !accepts(mode, controlModes | bitOf(postIncrement)))
            return {};

        auto size = field(opcode, 6, 1) == 0 ? Size::word : Size::longword;
        auto list = registerList(nextWord(), false);
        return compose("MOVEM{} {},{}", suffixOf(size), operand(opcode, size), list);
    }

    // 4E00-4EFF: TRAP, LINK, UNLK, MOVE USP, the no-operand system
    // instructions, JSR and JMP.
    std::string line4GroupE(std::uint16_t opcode)
    {
        auto reg = field(opcode, 0, 7);

        switch (field(opcode, 6, 3))
        {
            case 1:
                break;
            case 2:
                if (!accepts(sourceMode(opcode), controlModes))
                    return {};

                return "JSR " + operand(opcode, Size::longword);
            case 3:
                if (!accepts(sourceMode(opcode), controlModes))
                    return {};

                return "JMP " + operand(opcode, Size::longword);
            default:
                return {};
        }

        switch (field(opcode, 3, 7))
        {
            case 0:
            case 1:
                return compose("TRAP #{}", opcode & 0x0F);
            case 2:
                return compose("LINK A{},#{}", reg, signedWord(nextWord()));
            case 3:
                return compose("UNLK A{}", reg);
            case 4:
                return compose("MOVE A{},USP", reg);
            case 5:
                return compose("MOVE USP,A{}", reg);
            case 6:
                break;
            default:
                return {};
        }

        switch (reg)
        {
            case 0:
                return "RESET";
            case 1:
                return "NOP";
            case 2:
                return "STOP #" + hex(nextWord(), 4);
            case 3:
                return "RTE";
            case 5:
                return "RTS";
            case 6:
                return "TRAPV";
            case 7:
                return "RTR";
            default:
                return {};
        }
    }

    // ------------------------------------------------------------ line 5

    std::string line5(std::uint16_t opcode)
    {
        auto mode = sourceMode(opcode);
        auto size = Size::byte;

        if (!sizeField(opcode, size))
        {
            auto condition = conditions[slot(field(opcode, 8, 15))];

            if (mode == addressRegister)
            {
                auto name = field(opcode, 8, 15) == 1 ? std::string_view {"RA"} : condition;
                return compose("DB{} D{},{}", name, field(opcode, 0, 7), wordTarget());
            }

            if (!accepts(mode, dataAlterableModes))
                return {};

            return compose("S{} {}", condition, operand(opcode, Size::byte));
        }

        if (!accepts(mode, sized(alterableModes, size)))
            return {};

        auto quick = field(opcode, 9, 7);
        auto name = (opcode & 0x0100) != 0 ? "SUBQ" : "ADDQ";
        return compose("{}{} #{},{}",
                       name,
                       suffixOf(size),
                       quick == 0 ? 8 : quick,
                       operand(opcode, size));
    }

    // ------------------------------------------------------ lines 6 and 7

    std::string branch(std::uint16_t opcode)
    {
        auto condition = field(opcode, 8, 15);
        auto name = condition == 0   ? std::string {"BRA"}
                    : condition == 1 ? std::string {"BSR"}
                                     : "B" + std::string {conditions[slot(condition)]};
        auto offset = opcode & 0xFF;

        if (offset == 0)
            return compose("{}.W {}", name, wordTarget());

        auto base = reader.getNextAddress();
        auto target = base + static_cast<std::uint32_t>(static_cast<std::int8_t>(offset));
        return compose("{}.S {}", name, hex(target, 6));
    }

    std::string moveq(std::uint16_t opcode)
    {
        if ((opcode & 0x0100) != 0)
            return {};

        return compose("MOVEQ #{},D{}", signedByte(opcode), field(opcode, 9, 7));
    }

    // -------------------------------------------------- lines 8, 9, B-E

    // OR and AND, the word multiplies or divides beside them, and the BCD
    // add or subtract (and for AND, EXG) where a memory destination would be
    // a register.
    std::string orAnd(std::uint16_t opcode,
                      std::string_view name,
                      std::string_view unsignedName,
                      std::string_view signedName,
                      std::string_view bcdName)
    {
        auto dataReg = field(opcode, 9, 7);
        auto reg = field(opcode, 0, 7);
        auto mode = sourceMode(opcode);
        auto opmode = field(opcode, 6, 7);

        if (opmode == 3 || opmode == 7)
        {
            if (!accepts(mode, dataModes))
                return {};

            return compose("{}.W {},D{}",
                           opmode == 3 ? unsignedName : signedName,
                           operand(opcode, Size::word),
                           dataReg);
        }

        auto size = Size::byte;
        sizeField(opcode, size);

        if (opmode < 3)
        {
            if (!accepts(mode, dataModes))
                return {};

            return compose("{}{} {},D{}", name, suffixOf(size), operand(opcode, size), dataReg);
        }

        if (mode == dataRegister || mode == addressRegister)
        {
            auto isMemory = mode == addressRegister;

            if (opmode == 4)
                return isMemory ? compose("{} -(A{}),-(A{})", bcdName, reg, dataReg)
                                : compose("{} D{},D{}", bcdName, reg, dataReg);

            if (name != "AND")
                return {};

            if (opmode == 5)
                return isMemory ? compose("EXG A{},A{}", dataReg, reg)
                                : compose("EXG D{},D{}", dataReg, reg);

            if (opmode == 6 && isMemory)
                return compose("EXG D{},A{}", dataReg, reg);

            return {};
        }

        if (!accepts(mode, memoryAlterableModes))
            return {};

        return compose("{}{} D{},{}", name, suffixOf(size), dataReg, operand(opcode, size));
    }

    // ADD and SUB, with ADDA/SUBA and ADDX/SUBX in their gaps.
    std::string addSub(std::uint16_t opcode, std::string_view name)
    {
        auto dataReg = field(opcode, 9, 7);
        auto reg = field(opcode, 0, 7);
        auto mode = sourceMode(opcode);
        auto opmode = field(opcode, 6, 7);

        if (opmode == 3 || opmode == 7)
        {
            if (!accepts(mode, allModes))
                return {};

            auto size = opmode == 3 ? Size::word : Size::longword;
            return compose("{}A{} {},A{}", name, suffixOf(size), operand(opcode, size), dataReg);
        }

        auto size = Size::byte;
        sizeField(opcode, size);

        if (opmode < 3)
        {
            if (!accepts(mode, sized(allModes, size)))
                return {};

            return compose("{}{} {},D{}", name, suffixOf(size), operand(opcode, size), dataReg);
        }

        if (mode == dataRegister)
            return compose("{}X{} D{},D{}", name, suffixOf(size), reg, dataReg);

        if (mode == addressRegister)
            return compose("{}X{} -(A{}),-(A{})", name, suffixOf(size), reg, dataReg);

        if (!accepts(mode, memoryAlterableModes))
            return {};

        return compose("{}{} D{},{}", name, suffixOf(size), dataReg, operand(opcode, size));
    }

    // Line B: CMP, CMPA, CMPM and EOR.
    std::string line11(std::uint16_t opcode)
    {
        auto dataReg = field(opcode, 9, 7);
        auto mode = sourceMode(opcode);
        auto opmode = field(opcode, 6, 7);

        if (opmode == 3 || opmode == 7)
        {
            if (!accepts(mode, allModes))
                return {};

            auto size = opmode == 3 ? Size::word : Size::longword;
            return compose("CMPA{} {},A{}", suffixOf(size), operand(opcode, size), dataReg);
        }

        auto size = Size::byte;
        sizeField(opcode, size);

        if (opmode < 3)
        {
            if (!accepts(mode, sized(allModes, size)))
                return {};

            return compose("CMP{} {},D{}", suffixOf(size), operand(opcode, size), dataReg);
        }

        if (mode == addressRegister)
            return compose("CMPM{} (A{})+,(A{})+", suffixOf(size), field(opcode, 0, 7), dataReg);

        if (!accepts(mode, dataAlterableModes))
            return {};

        return compose("EOR{} D{},{}", suffixOf(size), dataReg, operand(opcode, size));
    }

    // Line E: the shifts and rotates, on a register by a count or register,
    // or on a memory word by one.
    std::string shift(std::uint16_t opcode)
    {
        constexpr auto names = std::array<std::string_view, 4> {"AS", "LS", "ROX", "RO"};
        auto direction = (opcode & 0x0100) != 0 ? 'L' : 'R';
        auto size = Size::byte;

        if (!sizeField(opcode, size))
        {
            if ((opcode & 0x0800) != 0
                || !accepts(sourceMode(opcode), memoryAlterableModes))
                return {};

            return compose("{}{}.W {}",
                           names[slot(field(opcode, 9, 3))],
                           direction,
                           operand(opcode, Size::word));
        }

        auto name = names[slot(field(opcode, 3, 3))];
        auto count = field(opcode, 9, 7);
        auto reg = field(opcode, 0, 7);

        if ((opcode & 0x0020) != 0)
            return compose("{}{}{} D{},D{}", name, direction, suffixOf(size), count, reg);

        return compose("{}{}{} #{},D{}",
                       name,
                       direction,
                       suffixOf(size),
                       count == 0 ? 8 : count,
                       reg);
    }

    ByteReader& reader;
};
} // namespace

Instruction disassembleM68000(const PeekFunction& peek, std::uint32_t address)
{
    auto reader = ByteReader {peek, address, addressMask};
    auto opcode = reader.nextBigEndian();
    auto text = Decoder {reader}.decode(opcode);

    if (!text.empty())
        return reader.finish(std::move(text));

    auto word = ByteReader {peek, address, addressMask};
    word.nextBigEndian();
    return word.finish("DC.W " + hex(opcode, 4));
}

} // namespace Emulate
