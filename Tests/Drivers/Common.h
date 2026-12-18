#pragma once

// Shared by the driver suites: the homebrew board test ROM, the addresses of
// the variables it keeps in work RAM, synthetic WAV files and samples, a
// scratch folder, and frame hashing.

#include <Drivers/Drivers.h>

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>

#include <cstdint>
#include <initializer_list>
#include <string>

namespace DriversTestSupport
{
using Emulate::Bytes;
using Emulate::Midway8080BW;

// Work RAM variables of TestRom/BoardTest.asm.
namespace BoardTest
{
constexpr int boots = 0x2000;
constexpr int midCount = 0x2002;
constexpr int vblankCount = 0x2004;
constexpr int blockAddress = 0x2006;
constexpr int shiftOk = 0x2008;
constexpr int input0 = 0x2009;
constexpr int input1 = 0x200A;
constexpr int input2 = 0x200B;
constexpr int shiftResults = 0x2010;
constexpr std::uint16_t shiftValue = 0xC35A;

// Frames before the program has cleared the screen and enabled interrupts.
constexpr int bootFrames = 20;
} // namespace BoardTest

inline Bytes toBytes(const std::string& text)
{
    auto bytes = Bytes {};

    for (auto character: text)
        bytes.add(static_cast<std::uint8_t>(character));

    return bytes;
}

inline void writeBytes(const eacp::FilePath& path, const Bytes& bytes)
{
    eacp::Files::writeFile(path, eacp::Span<const std::uint8_t> {bytes});
}

inline Bytes loadTestRom()
{
    return toBytes(eacp::Files::readFile(EMULATE_BOARD_TEST_ROM));
}

inline std::uint8_t readByte(Midway8080BW& machine, int address)
{
    return machine.getRam()[address - 0x2000];
}

inline int readWord(Midway8080BW& machine, int address)
{
    return readByte(machine, address) | readByte(machine, address + 1) << 8;
}

// A canonical 16-bit PCM WAV file, frames interleaved.
inline Bytes makeWav(const eacp::Vector<std::int16_t>& samples,
                     int sampleRate,
                     int numChannels = 1)
{
    auto bytes = Bytes {};

    auto addText = [&](std::string_view text)
    {
        for (auto character: text)
            bytes.add(static_cast<std::uint8_t>(character));
    };

    auto addLittleEndian = [&](std::uint32_t value, int size)
    {
        for (auto i = 0; i < size; ++i)
            bytes.add(static_cast<std::uint8_t>(value >> (8 * i)));
    };

    auto dataSize = static_cast<std::uint32_t>(samples.size() * 2);
    auto blockAlign = static_cast<std::uint32_t>(numChannels * 2);

    addText("RIFF");
    addLittleEndian(36 + dataSize, 4);
    addText("WAVEfmt ");
    addLittleEndian(16, 4);
    addLittleEndian(1, 2);
    addLittleEndian(static_cast<std::uint32_t>(numChannels), 2);
    addLittleEndian(static_cast<std::uint32_t>(sampleRate), 4);
    addLittleEndian(static_cast<std::uint32_t>(sampleRate) * blockAlign, 4);
    addLittleEndian(blockAlign, 2);
    addLittleEndian(16, 2);
    addText("data");
    addLittleEndian(dataSize, 4);

    for (auto sample: samples)
        addLittleEndian(static_cast<std::uint16_t>(sample), 2);

    return bytes;
}

// A deterministic tone: a square wave of `period` samples at `level`.
inline Emulate::Sample makeTone(int length, int period, int level, int rate)
{
    auto sample = Emulate::Sample {};
    sample.sampleRate = rate;

    for (auto i = 0; i < length; ++i)
        sample.data.add(
            static_cast<std::int16_t>((i / (period / 2)) % 2 == 0 ? level : -level));

    return sample;
}

// Samples for every sound, each a different tone, at a rate other than the
// machine's so playback goes through the resampler.
inline Emulate::SampleSet makeBoardSamples()
{
    auto samples = Emulate::SampleSet {};

    for (auto index = 0; index < Midway8080BW::numSounds; ++index)
        samples.add(makeTone(2'000 + index * 300, 20 + index * 4, 2'000, 22'050));

    return samples;
}

// A folder under the system temp folder, removed with everything in it.
class ScratchFolder
{
public:
    explicit ScratchFolder(std::string_view name)
        : path(eacp::Files::nonexistentChild(
              eacp::FilePath::tempDirectory(), name, ""))
    {
        eacp::Files::createDirectories(path);
    }

    ~ScratchFolder() { eacp::Files::removeAll(path); }

    ScratchFolder(const ScratchFolder&) = delete;
    ScratchFolder& operator=(const ScratchFolder&) = delete;

    eacp::FilePath path;
};

// 64-bit FNV-1a over a run of hashes, low byte first: one number for a run.
inline std::uint64_t combineHashes(std::initializer_list<std::uint64_t> values,
                                   std::uint64_t hash = 0xCBF29CE484222325ULL)
{
    for (auto value: values)
        for (auto i = 0; i < 8; ++i)
        {
            hash ^= (value >> (8 * i)) & 0xFF;
            hash *= 0x100000001B3ULL;
        }

    return hash;
}

} // namespace DriversTestSupport
