#pragma once

#include "CpmMachine.h"

namespace Z80Testing
{
// Just enough of a ZX Spectrum to run Patrik Rak's z80test programs: the code
// block of the tape image is loaded where its header says, RST 10h prints the
// character in A, CHAN-OPEN (1601h) does nothing, port FEh reads BFh (the
// value the suite checks for), and the final RET back to BASIC ends the run.
// Printing is captured as text, with the AT/TAB control codes turned into a
// space and ENTER into a newline.
struct TapeCode
{
    std::uint16_t start = 0;
    std::vector<std::uint8_t> bytes;
};

// A .tap file is a list of blocks, each a 16-bit length then that many bytes,
// the first of which is a flag (0 header, FFh data). A code header (type 3)
// gives the load address, and the data block after it holds the code.
inline std::optional<TapeCode> readTapeCode(const std::vector<std::uint8_t>& tape)
{
    auto position = std::size_t {0};
    auto pendingStart = std::optional<std::uint16_t> {};

    while (position + 2 <= tape.size())
    {
        auto length =
            static_cast<std::size_t>(tape[position] | (tape[position + 1] << 8));
        position += 2;

        if (length < 2 || position + length > tape.size())
            return std::nullopt;

        auto* block = tape.data() + position;
        auto isHeader = block[0] == 0x00 && length == 19;

        if (isHeader && block[1] == 3)
            pendingStart = static_cast<std::uint16_t>(block[14] | (block[15] << 8));
        else if (block[0] == 0xFF && pendingStart)
            return TapeCode {
                *pendingStart,
                std::vector<std::uint8_t>(block + 1, block + length - 1)};

        position += length;
    }

    return std::nullopt;
}

class SpectrumShim
{
public:
    explicit SpectrumShim(const TapeCode& code)
    {
        for (auto offset = std::size_t {0}; offset < code.bytes.size(); ++offset)
            bus.memory[static_cast<std::uint16_t>(code.start + offset)] =
                code.bytes[offset];

        bus.memory[printRoutine] = 0xC9;
        bus.memory[channelOpen] = 0xC9;
        bus.inputs[keyboardPort] = 0xBF;

        cpu.registers.pc = code.start;
        cpu.registers.sp = stackTop;
        cpu.registers.iy = 0x5C3A;
        cpu.registers.interruptMode = 1;

        // The return address back to BASIC.
        cpu.registers.sp = static_cast<std::uint16_t>(cpu.registers.sp - 2);
        bus.memory[cpu.registers.sp] = 0x00;
        bus.memory[cpu.registers.sp + 1] = 0x00;
    }

    CpmRun run(std::uint64_t cycleLimit, bool echo)
    {
        auto result = CpmRun {};

        while (result.cycles < cycleLimit)
        {
            if (cpu.registers.pc == returnToBasic)
            {
                result.finished = true;
                break;
            }

            if (cpu.registers.pc == printRoutine)
                print(result.output, echo);

            result.cycles += static_cast<std::uint64_t>(cpu.step());
        }

        return result;
    }

private:
    static constexpr std::uint16_t returnToBasic = 0x0000;
    static constexpr std::uint16_t printRoutine = 0x0010;
    static constexpr std::uint16_t channelOpen = 0x1601;
    static constexpr std::uint16_t stackTop = 0x7FF0;
    static constexpr std::uint8_t keyboardPort = 0xFE;

    void print(std::string& output, bool echo)
    {
        auto character = cpu.registers.a;
        auto text = std::string {};

        if (pendingControlBytes > 0)
            --pendingControlBytes;
        else if (character == 23)
        {
            pendingControlBytes = 2;
            text = " ";
        }
        else if (character == 13)
            text = "\n";
        else if (character >= 32 && character < 127)
            text = std::string(1, static_cast<char>(character));

        output += text;

        if (echo && !text.empty())
        {
            std::fputs(text.c_str(), stdout);
            std::fflush(stdout);
        }
    }

    RamBus bus;
    TestCPU cpu {bus};
    int pendingControlBytes = 0;
};

inline std::optional<CpmRun>
    runTape(std::string_view name, std::uint64_t cycleLimit, bool echo = false)
{
    auto tape = readTestProgram(name);

    if (!tape)
    {
        std::printf("%.*s not downloaded, skipping\n",
                    static_cast<int>(name.size()),
                    name.data());
        return std::nullopt;
    }

    auto code = readTapeCode(*tape);

    if (!code)
        return CpmRun {};

    return SpectrumShim {*code}.run(cycleLimit, echo);
}
} // namespace Z80Testing
