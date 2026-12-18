// The MC68000 single-step vectors (github.com/SingleStepTests/680x0, 68000/v1):
// a little over 8000 tests per operation, each one instruction from a random
// state, with the registers, the memory it touched and its cycle count
// afterwards. They are downloaded at configure time and only read here; each
// file's test skips when it is missing.
//
// What is compared: every register, SR, PC, the memory the vector lists
// afterwards, and the cycle count. Not compared:
//   - The bus transactions: the core performs the accesses but does not
//     model their timing within the instruction.
//   - The prefetch queue: the core fetches as it goes, so the vector's queue
//     is placed in memory at PC before the instruction runs.
//
// About one vector in six ends in an address error (a word or long access,
// or a jump, to an odd address): those check the whole exception, frame and
// cycles included, and are counted in the summary line as well.
//
// Counted separately: the few vectors listed as disputed below, where the
// vectors and the Motorola manuals disagree or a vector is broken.

#include "../M6809/Gzip.h"
#include "Common.h"

#include <Miro/Json.h>

#include <array>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace M68000SingleStepTests
{
using namespace nano;
using namespace M68000Testing;

namespace Gzip = M6809Testing::Gzip;

constexpr std::uint32_t addressErrorVector = 3 * 4;

struct State
{
    std::array<std::uint32_t, 8> d {};
    std::array<std::uint32_t, 7> a {};
    std::uint32_t usp = 0;
    std::uint32_t ssp = 0;
    std::uint32_t pc = 0;
    std::uint16_t sr = 0;
    std::array<std::uint16_t, 2> prefetch {};
    std::vector<std::pair<std::uint32_t, std::uint8_t>> ram;
};

std::uint32_t number(const Miro::JSON& json, const char* key)
{
    return static_cast<std::uint32_t>(json[key].asInteger());
}

State readState(const Miro::JSON& json)
{
    auto state = State {};
    char key[4] = {};

    for (auto i = 0; i < 8; ++i)
    {
        std::snprintf(key, sizeof(key), "d%d", i);
        state.d[static_cast<std::size_t>(i)] = number(json, key);

        if (i < 7)
        {
            std::snprintf(key, sizeof(key), "a%d", i);
            state.a[static_cast<std::size_t>(i)] = number(json, key);
        }
    }

    state.usp = number(json, "usp");
    state.ssp = number(json, "ssp");
    state.pc = number(json, "pc");
    state.sr = static_cast<std::uint16_t>(number(json, "sr"));

    auto& prefetch = json["prefetch"].asArray();
    state.prefetch[0] = static_cast<std::uint16_t>(prefetch[0].asInteger());
    state.prefetch[1] = static_cast<std::uint16_t>(prefetch[1].asInteger());

    for (auto& entry: json["ram"].asArray())
        state.ram.emplace_back(static_cast<std::uint32_t>(entry[0].asInteger()),
                               static_cast<std::uint8_t>(entry[1].asInteger()));

    return state;
}

enum class Outcome
{
    passed,
    failed,
    disputed
};

// An arithmetic shift right, by a count in a data register greater than the
// operand's width, of a negative operand.
bool isLongArithmeticShiftRight(const State& initial)
{
    auto opcode = initial.prefetch[0];
    auto sizeBits = (opcode >> 6) & 3;
    auto isRegisterAsr = (opcode & 0xF138) == 0xE020 && sizeBits != 3;

    if (!isRegisterAsr)
        return false;

    auto width = 8 << sizeBits;
    auto count = static_cast<int>(initial.d[(opcode >> 9) & 7] & 63);
    auto operand = initial.d[opcode & 7];
    auto isNegative = ((operand >> (width - 1)) & 1) != 0;
    return count > width && isNegative;
}

// The vectors this suite does not hold the core to, each for a reason:
//   - ASR by more than the operand's width, of a negative operand: the
//     vectors clear C and X, but the Programmer's Reference Manual sets C (and
//     X) to the last bit shifted out, which is then the sign bit. The core
//     follows the manual; such a vector counts as disputed when everything
//     else matches and C and X are both set.
//   - Two ASL.b vectors whose final D2 does not derive from the initial one
//     at all (an ASL.B #2 cannot change the upper 24 bits). They are not run.
bool isBroken(const Miro::JSON& vector)
{
    auto& name = vector["name"].asString();
    return name == "e502 [ASL.b Q, D2] 1583" || name == "e502 [ASL.b Q, D2] 1761";
}

//   - The one divide-by-zero vector in the set (DIVU from d16(A7)) stacks
//     the DIVU's own address. The Programmer's Reference Manual has a zero
//     divide stack the next instruction's, as TRAP, TRAPV and CHK do (and
//     CHK's vectors agree), so the core stacks that. With one example there
//     is nothing to tell a silicon quirk from a fault in the vector; it
//     counts as disputed when everything else matches and the frame holds
//     the manual's PC.
struct StackedPCDispute
{
    const char* name;
    std::uint32_t manualPC;
};

constexpr auto stackedPCDisputes = std::array {
    StackedPCDispute {"80ef [DIVU (d16, A7), D0] 5745", 0xC04},
};

// The PC the manual has the vector's exception frame stack, if it differs.
std::optional<std::uint32_t> manualStackedPC(const Miro::JSON& vector)
{
    auto& name = vector["name"].asString();

    for (auto& dispute: stackedPCDisputes)
        if (name == dispute.name)
            return dispute.manualPC;

    return std::nullopt;
}

// The final SR the manual gives where the vector disagrees with it.
std::uint16_t asManualHasIt(const State& initial, std::uint16_t sr)
{
    if (isLongArithmeticShiftRight(initial))
        return static_cast<std::uint16_t>(sr | carry | extend);

    return sr;
}

// The fields that differ, as "name got/expected".
std::string
    describe(const TestCPU& cpu, const State& expected, int cycles, int length)
{
    auto& r = cpu.registers;
    auto text = std::string {};
    char line[64];

    auto compare = [&](const char* name, std::uint32_t got, std::uint32_t want)
    {
        if (got == want)
            return;

        std::snprintf(line, sizeof(line), " %s %08X/%08X", name, got, want);
        text += line;
    };

    for (auto i = 0; i < 8; ++i)
    {
        auto index = static_cast<std::size_t>(i);
        std::snprintf(line, sizeof(line), "d%d", i);
        compare(std::string(line).c_str(), r.d[index], expected.d[index]);

        if (i < 7)
        {
            std::snprintf(line, sizeof(line), "a%d", i);
            compare(std::string(line).c_str(), r.a[index], expected.a[index]);
        }
    }

    compare("usp", r.usp(), expected.usp);
    compare("ssp", r.ssp(), expected.ssp);
    compare("sr", r.sr, expected.sr);
    compare("pc", r.pc, expected.pc);

    if (cycles != length)
    {
        std::snprintf(line, sizeof(line), " cycles %d/%d", cycles, length);
        text += line;
    }

    return text;
}

Outcome runVector(const Miro::JSON& vector,
                  FlatBus& bus,
                  std::string& mismatch,
                  bool& isAddressError)
{
    auto initial = readState(vector["initial"]);
    auto expected = readState(vector["final"]);
    auto length = static_cast<int>(vector["length"].asInteger());

    auto cpu = TestCPU {bus};
    auto& r = cpu.registers;

    for (auto i = std::size_t {0}; i < 7; ++i)
        r.a[i] = initial.a[i];

    r.d = initial.d;
    r.sr = initial.sr;
    r.a[7] = r.isSupervisor() ? initial.ssp : initial.usp;
    r.otherStackPointer = r.isSupervisor() ? initial.usp : initial.ssp;
    r.pc = initial.pc;

    bus.write16(initial.pc & 0xFFFFFF, initial.prefetch[0]);
    bus.write16((initial.pc + 2) & 0xFFFFFF, initial.prefetch[1]);

    for (auto [address, value]: initial.ram)
        bus.write8(address & 0xFFFFFF, value);

    auto handler = bus.longWord(addressErrorVector);
    auto cycles = cpu.step();
    auto outcome = Outcome::passed;

    auto registersMatch = [&](std::uint16_t expectedSR)
    {
        auto match = r.d == expected.d && r.usp() == expected.usp
                     && r.ssp() == expected.ssp && r.sr == expectedSR
                     && r.pc == expected.pc && cycles == length;

        for (auto i = std::size_t {0}; i < 7; ++i)
            match = match && r.a[i] == expected.a[i];

        return match;
    };

    auto ramMatches = true;

    for (auto [address, value]: expected.ram)
        ramMatches = ramMatches && bus.memory[address & 0xFFFFFF] == value;

    // The same, with the stacked PC (the frame's last long) as the manual
    // has it.
    auto matchesManualFrame = [&](std::uint32_t pc)
    {
        auto frame = (expected.ssp + 2) & 0xFFFFFF;
        auto match = bus.longWord(frame) == pc;

        for (auto [address, value]: expected.ram)
            if ((address & 0xFFFFFF) - frame >= 4)
                match = match && bus.memory[address & 0xFFFFFF] == value;

        return match;
    };

    isAddressError = expected.pc == handler;
    auto manualPC = manualStackedPC(vector);

    if (isBroken(vector)
        || (cpu.fault == M68000Fault::none && isLongArithmeticShiftRight(initial)
            && ramMatches && registersMatch(asManualHasIt(initial, expected.sr)))
        || (cpu.fault == M68000Fault::none && manualPC
            && matchesManualFrame(*manualPC) && registersMatch(expected.sr)))
    {
        outcome = Outcome::disputed;
    }
    else
    {
        if (cpu.fault != M68000Fault::none || !registersMatch(expected.sr)
            || !ramMatches)
        {
            outcome = Outcome::failed;
            mismatch = vector["name"].asString() + ":"
                       + describe(cpu, expected, cycles, length);

            if (!ramMatches)
                mismatch += " (memory differs)";

            if (cpu.fault != M68000Fault::none)
                mismatch += " (faulted: "
                            + std::to_string(static_cast<int>(cpu.fault)) + ")";
        }
    }

    bus.clearWritten();

    for (auto [address, value]: initial.ram)
        bus.memory[address & 0xFFFFFF] = 0;

    return outcome;
}

void runFile(const std::string& name)
{
    auto path =
        std::filesystem::path {EMULATE_M68000_TEST_VECTORS} / (name + ".json.gz");
    auto compressed = readFile(path);

    if (!compressed)
    {
        std::printf("%s: M68000 vectors not downloaded, skipping\n", name.c_str());
        return;
    }

    auto raw = Gzip::decompress(*compressed);
    check(raw.has_value());

    if (!raw)
        return;

    auto json = Miro::Json::parse(
        std::string_view {reinterpret_cast<const char*>(raw->data()), raw->size()});

    auto bus = std::make_unique<FlatBus>();
    auto passed = 0;
    auto failed = 0;
    auto addressErrors = 0;
    auto disputed = 0;

    for (auto& vector: json.asArray())
    {
        auto mismatch = std::string {};
        auto isAddressError = false;
        auto outcome = runVector(vector, *bus, mismatch, isAddressError);

        if (isAddressError && outcome == Outcome::passed)
            ++addressErrors;

        switch (outcome)
        {
            case Outcome::passed:
                ++passed;
                break;
            case Outcome::disputed:
                ++disputed;
                break;
            case Outcome::failed:
                if (failed < 3)
                    std::printf("  %s\n", mismatch.c_str());

                ++failed;
                break;
        }
    }

    std::printf("%s: %d passed (%d of them address errors), %d failed, "
                "%d disputed\n",
                name.c_str(),
                passed,
                addressErrors,
                failed,
                disputed);
    check(failed == 0);
}

// Every file of the set: each operation of the 68000. ADD, SUB, AND, OR, EOR
// and CMP include their immediate and quick forms, and CMP includes CMPM.
constexpr auto operations = std::array {
    "ADD.b",    "ADD.w",     "ADD.l",       "ADDA.w",    "ADDA.l",    "ADDX.b",
    "ADDX.w",   "ADDX.l",    "SUB.b",       "SUB.w",     "SUB.l",     "SUBA.w",
    "SUBA.l",   "SUBX.b",    "SUBX.w",      "SUBX.l",    "CMP.b",     "CMP.w",
    "CMP.l",    "CMPA.w",    "CMPA.l",      "AND.b",     "AND.w",     "AND.l",
    "OR.b",     "OR.w",      "OR.l",        "EOR.b",     "EOR.w",     "EOR.l",
    "ASL.b",    "ASL.w",     "ASL.l",       "ASR.b",     "ASR.w",     "ASR.l",
    "LSL.b",    "LSL.w",     "LSL.l",       "LSR.b",     "LSR.w",     "LSR.l",
    "ROL.b",    "ROL.w",     "ROL.l",       "ROR.b",     "ROR.w",     "ROR.l",
    "ROXL.b",   "ROXL.w",    "ROXL.l",      "ROXR.b",    "ROXR.w",    "ROXR.l",
    "BTST",     "BCHG",      "BCLR",        "BSET",      "MOVE.b",    "MOVE.w",
    "MOVE.l",   "MOVEA.w",   "MOVEA.l",     "MOVE.q",    "Scc",       "DBcc",
    "Bcc",      "BSR",       "JMP",         "JSR",       "RTS",       "LEA",
    "PEA",      "LINK",      "UNLINK",      "SWAP",      "EXT.w",     "EXT.l",
    "CLR.b",    "CLR.w",     "CLR.l",       "NEG.b",     "NEG.w",     "NEG.l",
    "NEGX.b",   "NEGX.w",    "NEGX.l",      "NOT.b",     "NOT.w",     "NOT.l",
    "TST.b",    "TST.w",     "TST.l",       "EXG",       "NOP",       "MULU",
    "MULS",     "DIVU",      "DIVS",        "ABCD",      "SBCD",      "NBCD",
    "MOVEM.w",  "MOVEM.l",   "MOVEP.w",     "MOVEP.l",   "CHK",       "TAS",
    "TRAP",     "TRAPV",     "RTE",         "RTR",       "RESET",     "MOVEfromSR",
    "MOVEtoSR", "MOVEtoCCR", "MOVEfromUSP", "MOVEtoUSP", "ANDItoCCR", "ANDItoSR",
    "ORItoCCR", "ORItoSR",   "EORItoCCR",   "EORItoSR",
};

static_assert(operations.size() == 124);

const auto registered = []
{
    for (auto name: operations)
        test(std::string {"M68000SingleStep/"} + name) = [name] { runFile(name); };

    return true;
}();
} // namespace M68000SingleStepTests
