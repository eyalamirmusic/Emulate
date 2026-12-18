// The MC6809 single-step vectors (github.com/neetandev/m6809, data under
// MIT-0): 1000 tests per opcode, each one instruction from a random state,
// with the registers, the memory it touched and its cycle count afterwards.
// They are downloaded at configure time and only read here; the suite skips
// when they are missing.
//
// Excluded, and why:
//   - Indexed postbytes with low nibble 7, A or E (bit 7 set): Motorola does
//     not define them, and the vectors' reference model is not hardware.
//   - Bus traces: this core counts dead cycles without performing them, so
//     only the cycle count is compared, not the trace.

#include "Common.h"
#include "Gzip.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string_view>

namespace M6809SingleStepTests
{
using namespace nano;
using namespace M6809Testing;

struct State
{
    std::uint16_t pc = 0;
    std::uint16_t s = 0;
    std::uint16_t u = 0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t dp = 0;
    std::uint8_t a = 0;
    std::uint8_t b = 0;
    std::uint8_t cc = 0;
    std::vector<std::pair<std::uint16_t, std::uint8_t>> ram;
};

struct Vector
{
    std::string name;
    std::vector<std::uint8_t> bytes;
    State initial;
    State final;
    int cycles = 0;
};

// The MOO container: little-endian, tagged chunks of a 4-byte name and a
// 32-bit size.
class MooReader
{
public:
    explicit MooReader(const std::vector<std::uint8_t>& dataToUse)
        : data(dataToUse)
    {
    }

    std::optional<std::vector<Vector>> readAll()
    {
        if (data.size() < 8 || tagAt(0) != "MOO ")
            return std::nullopt;

        auto position = 8 + static_cast<std::size_t>(u32(4));
        auto vectors = std::vector<Vector> {};

        forEachChunk(position,
                     data.size(),
                     [&](std::string_view tag, std::size_t at, std::size_t size)
                     {
                         if (tag == "TEST")
                             vectors.push_back(readTest(at + 4, at + size));
                     });

        return vectors;
    }

private:
    template <typename Callback>
    void forEachChunk(std::size_t position, std::size_t end, Callback&& callback)
    {
        while (position + 8 <= end)
        {
            auto tag = tagAt(position);
            auto size = static_cast<std::size_t>(u32(position + 4));
            callback(tag, position + 8, size);
            position += 8 + size;
        }
    }

    Vector readTest(std::size_t position, std::size_t end)
    {
        auto vector = Vector {};

        forEachChunk(
            position,
            end,
            [&](std::string_view tag, std::size_t at, std::size_t size)
            {
                if (tag == "NAME")
                    vector.name = std::string(
                        reinterpret_cast<const char*>(data.data() + at + 4),
                        static_cast<std::size_t>(u32(at)));
                else if (tag == "BYTS")
                    vector.bytes.assign(
                        data.begin() + static_cast<std::ptrdiff_t>(at + 4),
                        data.begin()
                            + static_cast<std::ptrdiff_t>(at + 4 + u32(at)));
                else if (tag == "INIT")
                    vector.initial = readState(at, at + size, {});
                else if (tag == "FINA")
                    vector.final = readState(at, at + size, vector.initial);
                else if (tag == "CYCL")
                    vector.cycles = static_cast<int>(u32(at));
            });

        return vector;
    }

    State readState(std::size_t position, std::size_t end, const State& base)
    {
        auto state = base;
        state.ram.clear();

        forEachChunk(position,
                     end,
                     [&](std::string_view tag, std::size_t at, std::size_t)
                     {
                         if (tag == "REGS")
                             readRegisters(at, state);
                         else if (tag == "RAM ")
                             readRam(at, state);
                     });

        return state;
    }

    void readRegisters(std::size_t at, State& state)
    {
        auto mask = u16(at);
        at += 2;

        auto next = [&]
        {
            auto value = u16(at);
            at += 2;
            return value;
        };

        auto byte = [](std::uint16_t value)
        { return static_cast<std::uint8_t>(value); };

        if ((mask & 0x001) != 0)
            state.pc = next();
        if ((mask & 0x002) != 0)
            state.s = next();
        if ((mask & 0x004) != 0)
            state.u = next();
        if ((mask & 0x008) != 0)
            state.x = next();
        if ((mask & 0x010) != 0)
            state.y = next();
        if ((mask & 0x020) != 0)
            state.dp = byte(next());
        if ((mask & 0x040) != 0)
            state.a = byte(next());
        if ((mask & 0x080) != 0)
            state.b = byte(next());
        if ((mask & 0x100) != 0)
            state.cc = byte(next());
    }

    void readRam(std::size_t at, State& state)
    {
        auto count = u32(at);

        for (auto i = std::size_t {0}; i < count; ++i)
        {
            auto entry = at + 4 + i * 5;
            state.ram.emplace_back(static_cast<std::uint16_t>(u32(entry)),
                                   data[entry + 4]);
        }
    }

    std::string_view tagAt(std::size_t at) const
    {
        return {reinterpret_cast<const char*>(data.data() + at), 4};
    }

    std::uint16_t u16(std::size_t at) const
    {
        return static_cast<std::uint16_t>(data[at] | (data[at + 1] << 8));
    }

    std::uint32_t u32(std::size_t at) const
    {
        return static_cast<std::uint32_t>(
            data[at] | (data[at + 1] << 8) | (data[at + 2] << 16)
            | (static_cast<std::uint32_t>(data[at + 3]) << 24));
    }

    const std::vector<std::uint8_t>& data;
};

// Whether the instruction uses an indexed postbyte Motorola leaves undefined.
bool usesUndefinedIndexedForm(const std::vector<std::uint8_t>& bytes)
{
    auto at = std::size_t {0};

    while (at < bytes.size() && (bytes[at] == 0x10 || bytes[at] == 0x11))
        ++at;

    if (at + 1 >= bytes.size())
        return false;

    auto opcode = bytes[at];
    auto row = opcode & 0xF0;
    auto isIndexed = row == 0x60 || row == 0xA0 || row == 0xE0
                     || (opcode >= 0x30 && opcode <= 0x33);

    if (!isIndexed)
        return false;

    auto postbyte = bytes[at + 1];
    auto form = postbyte & 0x0F;
    return (postbyte & 0x80) != 0 && (form == 0x7 || form == 0xA || form == 0xE);
}

std::string describe(const Vector& vector, const TestCPU& cpu, int cycles)
{
    auto& r = cpu.registers;
    auto& f = vector.final;
    char line[512];
    std::snprintf(line,
                  sizeof(line),
                  "%s: pc %04X/%04X s %04X/%04X u %04X/%04X x %04X/%04X "
                  "y %04X/%04X dp %02X/%02X a %02X/%02X b %02X/%02X "
                  "cc %02X/%02X cycles %d/%d (got/expected)",
                  vector.name.c_str(),
                  r.pc,
                  f.pc,
                  r.s,
                  f.s,
                  r.u,
                  f.u,
                  r.x,
                  f.x,
                  r.y,
                  f.y,
                  r.dp,
                  f.dp,
                  r.a,
                  f.a,
                  r.b,
                  f.b,
                  r.cc,
                  f.cc,
                  cycles,
                  vector.cycles);
    return line;
}

// Runs one vector; empty when it matches.
std::optional<std::string> runVector(const Vector& vector)
{
    auto bus = std::make_unique<RamBus>();
    auto cpu = TestCPU {*bus};
    auto& r = cpu.registers;
    auto& in = vector.initial;

    for (auto [address, value]: in.ram)
        bus->memory[address] = value;

    r.pc = in.pc;
    r.s = in.s;
    r.u = in.u;
    r.x = in.x;
    r.y = in.y;
    r.dp = in.dp;
    r.a = in.a;
    r.b = in.b;
    r.cc = in.cc;

    auto cycles = cpu.step();
    auto& f = vector.final;

    auto registersMatch = r.pc == f.pc && r.s == f.s && r.u == f.u && r.x == f.x
                          && r.y == f.y && r.dp == f.dp && r.a == f.a && r.b == f.b
                          && r.cc == f.cc;

    auto ramMatches = std::all_of(
        f.ram.begin(),
        f.ram.end(),
        [&](const auto& entry) { return bus->memory[entry.first] == entry.second; });

    if (registersMatch && ramMatches && cycles == vector.cycles)
        return std::nullopt;

    auto text = describe(vector, cpu, cycles);

    if (!ramMatches)
        text += " (memory differs)";

    return text;
}

std::filesystem::path vectorDirectory()
{
    return std::filesystem::path {EMULATE_M6809_TEST_VECTORS};
}

std::vector<std::filesystem::path> vectorFiles(std::string_view prefix)
{
    auto files = std::vector<std::filesystem::path> {};
    auto directory = vectorDirectory();

    if (!std::filesystem::is_directory(directory))
        return files;

    for (auto& entry: std::filesystem::directory_iterator {directory})
    {
        auto name = entry.path().filename().string();

        if (!name.ends_with(".moo.gz"))
            continue;

        auto isPrefixed = name.starts_with("10 ") || name.starts_with("11 ");
        auto wanted = prefix.empty() ? !isPrefixed : name.starts_with(prefix);

        if (wanted)
            files.push_back(entry.path());
    }

    std::sort(files.begin(), files.end());
    return files;
}

void runPage(std::string_view prefix, std::size_t expectedFiles)
{
    auto files = vectorFiles(prefix);

    if (files.empty())
    {
        std::printf("M6809 single-step vectors not downloaded, skipping\n");
        return;
    }

    check(files.size() == expectedFiles);

    auto failures = 0;
    auto skipped = 0;
    auto run = 0;

    for (auto& path: files)
    {
        auto compressed = readFile(path);
        auto raw = compressed ? Gzip::decompress(*compressed) : std::nullopt;
        auto vectors = raw ? MooReader {*raw}.readAll() : std::nullopt;

        if (!vectors)
        {
            std::printf("%s: could not read\n", path.filename().string().c_str());
            ++failures;
            continue;
        }

        auto fileFailures = 0;

        for (auto& vector: *vectors)
        {
            if (usesUndefinedIndexedForm(vector.bytes))
            {
                ++skipped;
                continue;
            }

            ++run;

            if (auto mismatch = runVector(vector))
            {
                if (fileFailures < 3)
                    std::printf("%s\n", mismatch->c_str());

                ++fileFailures;
            }
        }

        if (fileFailures > 0)
            std::printf(
                "%s: %d failures\n", path.filename().string().c_str(), fileFailures);

        failures += fileFailures;
    }

    std::printf("%d vectors run, %d skipped, %d failed\n", run, skipped, failures);
    check(failures == 0);
}

auto tPage1 = test("M6809SingleStep/page 1 opcodes") = [] { runPage("", 249); };
auto tPage2 = test("M6809SingleStep/page 2 opcodes") = [] { runPage("10 ", 48); };
auto tPage3 = test("M6809SingleStep/page 3 opcodes") = [] { runPage("11 ", 18); };
} // namespace M6809SingleStepTests
