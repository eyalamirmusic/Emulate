// The NMOS 6502's instruction set from the MCS6500 Microcomputer Family
// Programming Manual: 151 documented opcodes over thirteen addressing modes.
// The other 105 codes do something on the NMOS chip too, as documented since
// by people who measured it; they are listed under the names most references
// use (SLO, RLA, SRE, RRA, SAX, LAX, DCP, ISC, ANC, ALR, ARR, ANE, LXA, SBX,
// SHA, SHX, SHY, TAS, LAS, JAM, and NOP with operands), so a listing that
// strays into data or uses them stays in step with the CPU.

#include "Disassembler.h"
#include "DisassemblerText.h"

#include <eacp/Core/Utils/Format.h>

#include <array>
#include <string_view>

namespace Emulate
{
namespace
{
using namespace DisassemblerText;

enum class Mode : std::uint8_t
{
    implied,
    accumulator,
    immediate,
    zeroPage,
    zeroPageX,
    zeroPageY,
    absolute,
    absoluteX,
    absoluteY,
    indirect,
    indexedIndirect, // ($12,X)
    indirectIndexed, // ($12),Y
    relative
};

struct Opcode
{
    std::string_view name;
    Mode mode = Mode::implied;
};

using M = Mode;

// Row n is opcodes n0 to nF.
constexpr auto opcodes = std::array<Opcode, 256> {{
    // 0x
    {"BRK", M::implied},       {"ORA", M::indexedIndirect}, {"JAM", M::implied},
    {"SLO", M::indexedIndirect}, {"NOP", M::zeroPage},      {"ORA", M::zeroPage},
    {"ASL", M::zeroPage},      {"SLO", M::zeroPage},        {"PHP", M::implied},
    {"ORA", M::immediate},     {"ASL", M::accumulator},     {"ANC", M::immediate},
    {"NOP", M::absolute},      {"ORA", M::absolute},        {"ASL", M::absolute},
    {"SLO", M::absolute},
    // 1x
    {"BPL", M::relative},      {"ORA", M::indirectIndexed}, {"JAM", M::implied},
    {"SLO", M::indirectIndexed}, {"NOP", M::zeroPageX},     {"ORA", M::zeroPageX},
    {"ASL", M::zeroPageX},     {"SLO", M::zeroPageX},       {"CLC", M::implied},
    {"ORA", M::absoluteY},     {"NOP", M::implied},         {"SLO", M::absoluteY},
    {"NOP", M::absoluteX},     {"ORA", M::absoluteX},       {"ASL", M::absoluteX},
    {"SLO", M::absoluteX},
    // 2x
    {"JSR", M::absolute},      {"AND", M::indexedIndirect}, {"JAM", M::implied},
    {"RLA", M::indexedIndirect}, {"BIT", M::zeroPage},      {"AND", M::zeroPage},
    {"ROL", M::zeroPage},      {"RLA", M::zeroPage},        {"PLP", M::implied},
    {"AND", M::immediate},     {"ROL", M::accumulator},     {"ANC", M::immediate},
    {"BIT", M::absolute},      {"AND", M::absolute},        {"ROL", M::absolute},
    {"RLA", M::absolute},
    // 3x
    {"BMI", M::relative},      {"AND", M::indirectIndexed}, {"JAM", M::implied},
    {"RLA", M::indirectIndexed}, {"NOP", M::zeroPageX},     {"AND", M::zeroPageX},
    {"ROL", M::zeroPageX},     {"RLA", M::zeroPageX},       {"SEC", M::implied},
    {"AND", M::absoluteY},     {"NOP", M::implied},         {"RLA", M::absoluteY},
    {"NOP", M::absoluteX},     {"AND", M::absoluteX},       {"ROL", M::absoluteX},
    {"RLA", M::absoluteX},
    // 4x
    {"RTI", M::implied},       {"EOR", M::indexedIndirect}, {"JAM", M::implied},
    {"SRE", M::indexedIndirect}, {"NOP", M::zeroPage},      {"EOR", M::zeroPage},
    {"LSR", M::zeroPage},      {"SRE", M::zeroPage},        {"PHA", M::implied},
    {"EOR", M::immediate},     {"LSR", M::accumulator},     {"ALR", M::immediate},
    {"JMP", M::absolute},      {"EOR", M::absolute},        {"LSR", M::absolute},
    {"SRE", M::absolute},
    // 5x
    {"BVC", M::relative},      {"EOR", M::indirectIndexed}, {"JAM", M::implied},
    {"SRE", M::indirectIndexed}, {"NOP", M::zeroPageX},     {"EOR", M::zeroPageX},
    {"LSR", M::zeroPageX},     {"SRE", M::zeroPageX},       {"CLI", M::implied},
    {"EOR", M::absoluteY},     {"NOP", M::implied},         {"SRE", M::absoluteY},
    {"NOP", M::absoluteX},     {"EOR", M::absoluteX},       {"LSR", M::absoluteX},
    {"SRE", M::absoluteX},
    // 6x
    {"RTS", M::implied},       {"ADC", M::indexedIndirect}, {"JAM", M::implied},
    {"RRA", M::indexedIndirect}, {"NOP", M::zeroPage},      {"ADC", M::zeroPage},
    {"ROR", M::zeroPage},      {"RRA", M::zeroPage},        {"PLA", M::implied},
    {"ADC", M::immediate},     {"ROR", M::accumulator},     {"ARR", M::immediate},
    {"JMP", M::indirect},      {"ADC", M::absolute},        {"ROR", M::absolute},
    {"RRA", M::absolute},
    // 7x
    {"BVS", M::relative},      {"ADC", M::indirectIndexed}, {"JAM", M::implied},
    {"RRA", M::indirectIndexed}, {"NOP", M::zeroPageX},     {"ADC", M::zeroPageX},
    {"ROR", M::zeroPageX},     {"RRA", M::zeroPageX},       {"SEI", M::implied},
    {"ADC", M::absoluteY},     {"NOP", M::implied},         {"RRA", M::absoluteY},
    {"NOP", M::absoluteX},     {"ADC", M::absoluteX},       {"ROR", M::absoluteX},
    {"RRA", M::absoluteX},
    // 8x
    {"NOP", M::immediate},     {"STA", M::indexedIndirect}, {"NOP", M::immediate},
    {"SAX", M::indexedIndirect}, {"STY", M::zeroPage},      {"STA", M::zeroPage},
    {"STX", M::zeroPage},      {"SAX", M::zeroPage},        {"DEY", M::implied},
    {"NOP", M::immediate},     {"TXA", M::implied},         {"ANE", M::immediate},
    {"STY", M::absolute},      {"STA", M::absolute},        {"STX", M::absolute},
    {"SAX", M::absolute},
    // 9x
    {"BCC", M::relative},      {"STA", M::indirectIndexed}, {"JAM", M::implied},
    {"SHA", M::indirectIndexed}, {"STY", M::zeroPageX},     {"STA", M::zeroPageX},
    {"STX", M::zeroPageY},     {"SAX", M::zeroPageY},       {"TYA", M::implied},
    {"STA", M::absoluteY},     {"TXS", M::implied},         {"TAS", M::absoluteY},
    {"SHY", M::absoluteX},     {"STA", M::absoluteX},       {"SHX", M::absoluteY},
    {"SHA", M::absoluteY},
    // Ax
    {"LDY", M::immediate},     {"LDA", M::indexedIndirect}, {"LDX", M::immediate},
    {"LAX", M::indexedIndirect}, {"LDY", M::zeroPage},      {"LDA", M::zeroPage},
    {"LDX", M::zeroPage},      {"LAX", M::zeroPage},        {"TAY", M::implied},
    {"LDA", M::immediate},     {"TAX", M::implied},         {"LXA", M::immediate},
    {"LDY", M::absolute},      {"LDA", M::absolute},        {"LDX", M::absolute},
    {"LAX", M::absolute},
    // Bx
    {"BCS", M::relative},      {"LDA", M::indirectIndexed}, {"JAM", M::implied},
    {"LAX", M::indirectIndexed}, {"LDY", M::zeroPageX},     {"LDA", M::zeroPageX},
    {"LDX", M::zeroPageY},     {"LAX", M::zeroPageY},       {"CLV", M::implied},
    {"LDA", M::absoluteY},     {"TSX", M::implied},         {"LAS", M::absoluteY},
    {"LDY", M::absoluteX},     {"LDA", M::absoluteX},       {"LDX", M::absoluteY},
    {"LAX", M::absoluteY},
    // Cx
    {"CPY", M::immediate},     {"CMP", M::indexedIndirect}, {"NOP", M::immediate},
    {"DCP", M::indexedIndirect}, {"CPY", M::zeroPage},      {"CMP", M::zeroPage},
    {"DEC", M::zeroPage},      {"DCP", M::zeroPage},        {"INY", M::implied},
    {"CMP", M::immediate},     {"DEX", M::implied},         {"SBX", M::immediate},
    {"CPY", M::absolute},      {"CMP", M::absolute},        {"DEC", M::absolute},
    {"DCP", M::absolute},
    // Dx
    {"BNE", M::relative},      {"CMP", M::indirectIndexed}, {"JAM", M::implied},
    {"DCP", M::indirectIndexed}, {"NOP", M::zeroPageX},     {"CMP", M::zeroPageX},
    {"DEC", M::zeroPageX},     {"DCP", M::zeroPageX},       {"CLD", M::implied},
    {"CMP", M::absoluteY},     {"NOP", M::implied},         {"DCP", M::absoluteY},
    {"NOP", M::absoluteX},     {"CMP", M::absoluteX},       {"DEC", M::absoluteX},
    {"DCP", M::absoluteX},
    // Ex
    {"CPX", M::immediate},     {"SBC", M::indexedIndirect}, {"NOP", M::immediate},
    {"ISC", M::indexedIndirect}, {"CPX", M::zeroPage},      {"SBC", M::zeroPage},
    {"INC", M::zeroPage},      {"ISC", M::zeroPage},        {"INX", M::implied},
    {"SBC", M::immediate},     {"NOP", M::implied},         {"SBC", M::immediate},
    {"CPX", M::absolute},      {"SBC", M::absolute},        {"INC", M::absolute},
    {"ISC", M::absolute},
    // Fx
    {"BEQ", M::relative},      {"SBC", M::indirectIndexed}, {"JAM", M::implied},
    {"ISC", M::indirectIndexed}, {"NOP", M::zeroPageX},     {"SBC", M::zeroPageX},
    {"INC", M::zeroPageX},     {"ISC", M::zeroPageX},       {"SED", M::implied},
    {"SBC", M::absoluteY},     {"NOP", M::implied},         {"ISC", M::absoluteY},
    {"NOP", M::absoluteX},     {"SBC", M::absoluteX},       {"INC", M::absoluteX},
    {"ISC", M::absoluteX},
}};

std::string operandText(ByteReader& reader, Mode mode)
{
    switch (mode)
    {
        case Mode::implied:
            return {};
        case Mode::accumulator:
            return "A";
        case Mode::immediate:
            return compose("#{}", motorolaHex8(reader.next()));
        case Mode::zeroPage:
            return motorolaHex8(reader.next());
        case Mode::zeroPageX:
            return compose("{},X", motorolaHex8(reader.next()));
        case Mode::zeroPageY:
            return compose("{},Y", motorolaHex8(reader.next()));
        case Mode::absolute:
            return motorolaHex16(reader.nextLittleEndian());
        case Mode::absoluteX:
            return compose("{},X", motorolaHex16(reader.nextLittleEndian()));
        case Mode::absoluteY:
            return compose("{},Y", motorolaHex16(reader.nextLittleEndian()));
        case Mode::indirect:
            return compose("({})", motorolaHex16(reader.nextLittleEndian()));
        case Mode::indexedIndirect:
            return compose("({},X)", motorolaHex8(reader.next()));
        case Mode::indirectIndexed:
            return compose("({}),Y", motorolaHex8(reader.next()));
        case Mode::relative:
        {
            auto offset = static_cast<std::int8_t>(reader.next());
            return motorolaHex16(reader.getNextAddress()
                                 + static_cast<std::uint32_t>(offset));
        }
    }

    return {};
}
} // namespace

Instruction disassembleM6502(const PeekFunction& peek, std::uint32_t address)
{
    auto reader = ByteReader {peek, address};
    auto& opcode = opcodes[reader.next()];
    auto operand = operandText(reader, opcode.mode);

    if (operand.empty())
        return reader.finish(std::string {opcode.name});

    return reader.finish(compose("{} {}", opcode.name, operand));
}

} // namespace Emulate
