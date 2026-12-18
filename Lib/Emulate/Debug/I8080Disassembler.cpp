// The 8080's instruction set from the Intel 8080 Microcomputer Systems User's
// Manual (1975): the opcode map's octal fields (two bits of group, three of
// destination, three of source) pick the instruction and its registers. The
// unused codes the chip still executes (08h and its kind as NOP, 0CBh as JMP,
// 0D9h as RET, 0DDh/0EDh/0FDh as CALL) are shown as what they do.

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

constexpr auto registerNames =
    std::array<std::string_view, 8> {"B", "C", "D", "E", "H", "L", "M", "A"};

constexpr auto pairNames = std::array<std::string_view, 4> {"B", "D", "H", "SP"};

constexpr auto stackPairNames =
    std::array<std::string_view, 4> {"B", "D", "H", "PSW"};

constexpr auto conditionNames =
    std::array<std::string_view, 8> {"NZ", "Z", "NC", "C", "PO", "PE", "P", "M"};

constexpr auto aluNames = std::array<std::string_view, 8> {
    "ADD", "ADC", "SUB", "SBB", "ANA", "XRA", "ORA", "CMP"};

constexpr auto aluImmediateNames = std::array<std::string_view, 8> {
    "ADI", "ACI", "SUI", "SBI", "ANI", "XRI", "ORI", "CPI"};

constexpr auto rotateNames = std::array<std::string_view, 8> {
    "RLC", "RRC", "RAL", "RAR", "DAA", "CMA", "STC", "CMC"};

std::string decodeGroup0(ByteReader& reader, int destination, int source)
{
    auto pair = pairNames[static_cast<std::size_t>(destination >> 1)];
    auto reg = registerNames[static_cast<std::size_t>(destination)];

    switch (source)
    {
        case 0:
            return "NOP";
        case 1:
            if ((destination & 1) == 0)
                return compose("LXI {},{}", pair, intelHex16(reader.nextLittleEndian()));
            return compose("DAD {}", pair);
        case 2:
            switch (destination)
            {
                case 0:
                    return "STAX B";
                case 1:
                    return "LDAX B";
                case 2:
                    return "STAX D";
                case 3:
                    return "LDAX D";
                case 4:
                    return compose("SHLD {}", intelHex16(reader.nextLittleEndian()));
                case 5:
                    return compose("LHLD {}", intelHex16(reader.nextLittleEndian()));
                case 6:
                    return compose("STA {}", intelHex16(reader.nextLittleEndian()));
                default:
                    return compose("LDA {}", intelHex16(reader.nextLittleEndian()));
            }
        case 3:
            return compose("{} {}", (destination & 1) == 0 ? "INX" : "DCX", pair);
        case 4:
            return compose("INR {}", reg);
        case 5:
            return compose("DCR {}", reg);
        case 6:
            return compose("MVI {},{}", reg, intelHex8(reader.next()));
        default:
            return std::string {rotateNames[static_cast<std::size_t>(destination)]};
    }
}

std::string decodeGroup3(ByteReader& reader, int destination, int source)
{
    auto condition = conditionNames[static_cast<std::size_t>(destination)];

    switch (source)
    {
        case 0:
            return compose("R{}", condition);
        case 1:
            switch (destination)
            {
                case 1:
                case 3:
                    return "RET";
                case 5:
                    return "PCHL";
                case 7:
                    return "SPHL";
                default:
                    return compose(
                        "POP {}", stackPairNames[static_cast<std::size_t>(destination >> 1)]);
            }
        case 2:
            return compose("J{} {}", condition, intelHex16(reader.nextLittleEndian()));
        case 3:
            switch (destination)
            {
                case 0:
                case 1:
                    return compose("JMP {}", intelHex16(reader.nextLittleEndian()));
                case 2:
                    return compose("OUT {}", intelHex8(reader.next()));
                case 3:
                    return compose("IN {}", intelHex8(reader.next()));
                case 4:
                    return "XTHL";
                case 5:
                    return "XCHG";
                case 6:
                    return "DI";
                default:
                    return "EI";
            }
        case 4:
            return compose("C{} {}", condition, intelHex16(reader.nextLittleEndian()));
        case 5:
            if ((destination & 1) == 0)
                return compose(
                    "PUSH {}", stackPairNames[static_cast<std::size_t>(destination >> 1)]);
            return compose("CALL {}", intelHex16(reader.nextLittleEndian()));
        case 6:
            return compose("{} {}",
                          aluImmediateNames[static_cast<std::size_t>(destination)],
                          intelHex8(reader.next()));
        default:
            return compose("RST {}", destination);
    }
}
} // namespace

Instruction disassembleI8080(const PeekFunction& peek, std::uint32_t address)
{
    auto reader = ByteReader {peek, address};
    auto opcode = reader.next();

    auto group = opcode >> 6;
    auto destination = (opcode >> 3) & 7;
    auto source = opcode & 7;

    switch (group)
    {
        case 0:
            return reader.finish(decodeGroup0(reader, destination, source));
        case 1:
            if (opcode == 0x76)
                return reader.finish("HLT");

            return reader.finish(
                compose("MOV {},{}",
                       registerNames[static_cast<std::size_t>(destination)],
                       registerNames[static_cast<std::size_t>(source)]));
        case 2:
            return reader.finish(
                compose("{} {}",
                       aluNames[static_cast<std::size_t>(destination)],
                       registerNames[static_cast<std::size_t>(source)]));
        default:
            return reader.finish(decodeGroup3(reader, destination, source));
    }
}

} // namespace Emulate
