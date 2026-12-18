// MSM6295: the datasheet's command bytes (phrase, voice and attenuation,
// stop), the status read and when a voice's busy bit clears, the ADPCM
// decoder against vectors worked from the Dialogic application note's
// equations and a round trip through a test encoder, the attenuation steps,
// the board's bank latch, the SS pin's two rates, save states, and a fixed
// output hash.

#include "Common.h"

#include <Emulate/Sound/MSM6295.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace MSM6295Tests
{
using namespace nano;
using namespace SoundTestSupport;
using Emulate::MSM6295;
using Emulate::OkiAdpcm;

namespace
{
constexpr auto okiClock = Clock::fromHz(1'000'000);

using Rom = eacp::Vector<std::uint8_t>;
using Codes = eacp::Vector<int>;

Rom makeRom(std::uint32_t size = MSM6295::addressSpace)
{
    auto rom = Rom {};

    for (auto i = 0u; i < size; ++i)
        rom.add(0);

    return rom;
}

void setEntry(
    Rom& rom, std::uint32_t base, int phrase, std::uint32_t start, std::uint32_t end)
{
    auto at = static_cast<int>(base) + phrase * MSM6295::phraseEntryBytes;

    for (auto i = 0; i < 3; ++i)
    {
        auto shift = 16 - 8 * i;
        rom[at + i] = static_cast<std::uint8_t>(start >> shift);
        rom[at + 3 + i] = static_cast<std::uint8_t>(end >> shift);
    }
}

// Packs `codes` (an even count) high nibble first at `start` and points
// `phrase` at them, in the 256 KB bank at `base`.
void writePhrase(Rom& rom,
                 int phrase,
                 std::uint32_t start,
                 const Codes& codes,
                 std::uint32_t base = 0)
{
    for (auto i = 0; i + 1 < codes.size(); i += 2)
        rom[static_cast<int>(base + start) + i / 2] =
            static_cast<std::uint8_t>((codes[i] << 4) | codes[i + 1]);

    auto bytes = static_cast<std::uint32_t>(codes.size() / 2);
    setEntry(rom, base, phrase, start, start + bytes - 1);
}

Codes repeated(int code, int count)
{
    auto codes = Codes {};

    for (auto i = 0; i < count; ++i)
        codes.add(code);

    return codes;
}

// A test encoder, written from the application note's description: pick
// the code whose decoded difference best approaches the target by successive
// approximation against step, step/2 and step/4, then track the decoder.
int encode(OkiAdpcm& state, int target)
{
    auto step = OkiAdpcm::stepSizes[state.stepIndex];
    auto difference = target - state.signal;
    auto code = 0;

    if (difference < 0)
    {
        code = 8;
        difference = -difference;
    }

    if (difference >= step)
    {
        code |= 4;
        difference -= step;
    }

    if (difference >= step / 2)
    {
        code |= 2;
        difference -= step / 2;
    }

    if (difference >= step / 4)
        code |= 1;

    state.decode(code);
    return code;
}

struct SineCodes
{
    Codes codes;
    eacp::Vector<int> targets;
    eacp::Vector<int> decoded;
};

SineCodes encodeSine(int count, double period, double amplitude)
{
    auto result = SineCodes {};
    auto state = OkiAdpcm {};

    for (auto i = 0; i < count; ++i)
    {
        auto target = static_cast<int>(
            std::lround(amplitude * std::sin(2.0 * std::numbers::pi * i / period)));
        result.targets.add(target);
        result.codes.add(encode(state, target));
        result.decoded.add(state.signal);
    }

    return result;
}

struct OkiRig
{
    explicit OkiRig(bool ssHigh = true)
        : chip("oki", scheduler, okiClock, sampleRate, ssHigh)
    {
    }

    void reflect(Miro::Reflector& ref)
    {
        ref["scheduler"](scheduler);
        ref["chip"](chip);
    }

    void play(int phrase, int voiceBits, int attenuation = 0)
    {
        chip.write(static_cast<std::uint8_t>(0x80 | phrase));
        chip.write(static_cast<std::uint8_t>((voiceBits << 4) | attenuation));
    }

    Scheduler scheduler;
    MSM6295 chip;
};

auto tVectors = test("MSM6295/adpcmVectorsFromTheAppNote") = []
{
    // Worked by hand from the note's equations, starting from reset.
    struct Vector
    {
        int code;
        int signal;
        int stepIndex;
    };

    constexpr auto vectors = std::array<Vector, 6> {{{7, 30, 8},
                                                     {7, 93, 16},
                                                     {0, 102, 15},
                                                     {8, 94, 14},
                                                     {15, -18, 22},
                                                     {3, 95, 21}}};

    auto adpcm = OkiAdpcm {};

    for (auto& vector: vectors)
    {
        check(adpcm.decode(vector.code) == vector.signal);
        check(adpcm.stepIndex == vector.stepIndex);
    }

    // The index stops at 0 and 48, the signal at 12 bits.
    adpcm.reset();
    check(adpcm.decode(0) == 2);
    check(adpcm.stepIndex == 0);

    for (auto i = 0; i < 40; ++i)
        adpcm.decode(7);

    check(adpcm.signal == OkiAdpcm::maxSignal);
    check(adpcm.stepIndex == OkiAdpcm::numSteps - 1);

    for (auto i = 0; i < 40; ++i)
        adpcm.decode(15);

    check(adpcm.signal == OkiAdpcm::minSignal);
    check(adpcm.stepIndex == OkiAdpcm::numSteps - 1);

    // A magnitude of 0 at the top step still moves by step / 8.
    adpcm.decode(0);
    check(adpcm.signal == OkiAdpcm::minSignal + 1552 / 8);
    check(adpcm.stepIndex == OkiAdpcm::numSteps - 2);
};

auto tStepTable = test("MSM6295/stepTableRisesAboutTenPercent") = []
{
    check(OkiAdpcm::stepSizes.front() == 16);
    check(OkiAdpcm::stepSizes.back() == 1552);

    for (auto i = 1; i < OkiAdpcm::numSteps; ++i)
    {
        auto ratio =
            static_cast<double>(OkiAdpcm::stepSizes[i]) / OkiAdpcm::stepSizes[i - 1];
        check(ratio > 1.05 && ratio < 1.15);
    }
};

auto tRoundTrip = test("MSM6295/encoderRoundTripThroughTheChip") = []
{
    constexpr auto count = 4096;
    auto sine = encodeSine(count, 64.0, 1500.0);

    // The decoded signal follows the target closely once the step adapts.
    auto squaredError = 0.0;

    for (auto i = 64; i < count; ++i)
    {
        auto error = static_cast<double>(sine.decoded[i] - sine.targets[i]);
        squaredError += error * error;
    }

    check(std::sqrt(squaredError / (count - 64)) < 1500.0 * 0.03);

    // The chip plays the codes back to exactly the encoder's signal.
    auto rom = makeRom();
    writePhrase(rom, 5, 0x400, sine.codes);

    auto rig = OkiRig {};
    rig.chip.setRom({rom.data(), rom.size()});
    rig.play(5, 0x1);

    for (auto i = 0; i < count; ++i)
    {
        auto level = rig.chip.step();
        check(rig.chip.getSignal(0) == sine.decoded[i]);
        check(level == sine.decoded[i] * 256 / 64);
    }

    check(!rig.chip.isPlaying(0));
};

auto tCommands = test("MSM6295/datasheetCommandSequences") = []
{
    auto rom = makeRom();
    writePhrase(rom, 1, 0x400, repeated(1, 200));
    writePhrase(rom, 2, 0x1000, repeated(2, 200));
    writePhrase(rom, 127, 0x3FF00, repeated(3, 20));

    auto rig = OkiRig {};
    auto& chip = rig.chip;
    chip.setRom({rom.data(), rom.size()});

    check(chip.readStatus() == 0xF0);

    // Phrase 1 on voice 1 at 0 dB.
    chip.write(0x81);
    check(chip.readStatus() == 0xF0);
    chip.write(0x10);
    check(chip.readStatus() == 0xF1);
    check(chip.getAddress(0) == 0x400);
    check(chip.getAttenuation(0) == 0);

    // Phrase 2 on voice 2, attenuation 3.
    rig.play(2, 0x2, 3);
    check(chip.readStatus() == 0xF3);
    check(chip.getAddress(1) == 0x1000);
    check(chip.getAttenuation(1) == 3);

    // A start on a busy voice is ignored.
    rig.play(2, 0x1, 8);
    check(chip.getAddress(0) == 0x400);
    check(chip.getAttenuation(0) == 0);

    // The last phrase table entry, on voice 4.
    rig.play(127, 0x8, 1);
    check(chip.readStatus() == 0xFB);
    check(chip.getAddress(3) == 0x3FF00);

    // Two voice bits in one command start both.
    rig.play(1, 0x4 | 0x8, 2);
    check(chip.readStatus() == 0xFF);
    check(chip.getAddress(2) == 0x400);
    check(chip.getAttenuation(3) == 1);

    // Stop voice 1, then voices 2 and 4.
    chip.write(0x08);
    check(chip.readStatus() == 0xFE);
    chip.write(0x50);
    check(chip.readStatus() == 0xF4);

    // A stop byte with no voice bits does nothing; stop all.
    chip.write(0x00);
    check(chip.readStatus() == 0xF4);
    chip.write(0x78);
    check(chip.readStatus() == 0xF0);

    // A phrase byte followed by a voice byte with no voices starts nothing,
    // and the byte after it is a command again.
    chip.write(0x81);
    chip.write(0x00);
    check(chip.readStatus() == 0xF0);
    chip.write(0x81);
    check(chip.readStatus() == 0xF0);
    chip.write(0x10);
    check(chip.readStatus() == 0xF1);

    // Reset stops everything and drops a latched phrase.
    chip.write(0x82);
    chip.reset();
    check(chip.readStatus() == 0xF0);
    chip.write(0x20);
    check(chip.readStatus() == 0xF0);
};

auto tBusy = test("MSM6295/busyClearsAfterTheLastNibble") = []
{
    auto rom = makeRom();
    writePhrase(rom, 1, 0x400, repeated(1, 200));

    auto rig = OkiRig {};
    auto& chip = rig.chip;
    chip.setRom({rom.data(), rom.size()});

    // 100 bytes are 200 codes: 199 steps leave the voice on its last nibble.
    rig.play(1, 0x1);

    for (auto i = 0; i < 199; ++i)
        chip.step();

    check(chip.isPlaying(0));
    check(chip.getAddress(0) == 0x400 + 99);
    chip.step();
    check(!chip.isPlaying(0));
    check(chip.step() == 0);

    // In machine time: 200 periods of 132 us at 1 MHz are 26.4 ms.
    rig.play(1, 0x1);
    renderFor(rig.scheduler, chip, Time::fromMicroseconds(26'000));
    check(chip.readStatus() == 0xF1);
    renderFor(rig.scheduler, chip, Time::fromMicroseconds(800));
    check(chip.readStatus() == 0xF0);

    // A stopped voice can start again at once.
    rig.play(1, 0x1);
    check(chip.readStatus() == 0xF1);
};

auto tAddressWrap = test("MSM6295/phraseWrapsAtTheTopOfTheAddressSpace") = []
{
    auto rom = makeRom();
    setEntry(rom, 0, 1, MSM6295::addressMask, 1);
    rom[static_cast<int>(MSM6295::addressMask)] = 0x77;
    rom[0] = 0x77;
    rom[1] = 0x77;

    auto rig = OkiRig {};
    auto& chip = rig.chip;
    chip.setRom({rom.data(), rom.size()});
    rig.play(1, 0x1);

    for (auto i = 0; i < 5; ++i)
        chip.step();

    check(chip.isPlaying(0));
    check(chip.getAddress(0) == 1);
    chip.step();
    check(!chip.isPlaying(0));
};

auto tAttenuation = test("MSM6295/attenuationSteps") = []
{
    // The datasheet's steps, in dB, to within the gains' 1/256 quantization
    // (8/256 is -30.1 dB).
    constexpr auto decibels = std::array<double, MSM6295::numAttenuations> {
        0.0, -3.2, -6.0, -9.2, -12.0, -14.5, -18.0, -24.0, -30.0};

    for (auto a = 0; a < MSM6295::numAttenuations; ++a)
    {
        auto gain = 20.0 * std::log10(MSM6295::gains[a] / 256.0);
        check(std::abs(gain - decibels[a]) < 0.15);
    }

    auto rom = makeRom();
    writePhrase(rom, 1, 0x400, repeated(7, 40));

    for (auto a = 0; a < 16; ++a)
    {
        auto rig = OkiRig {};
        auto& chip = rig.chip;
        chip.setRom({rom.data(), rom.size()});
        rig.play(1, 0x1, a);
        check(chip.getAttenuation(0) == a);

        for (auto i = 0; i < 40; ++i)
        {
            auto level = chip.step();
            check(level == chip.getSignal(0) * MSM6295::gains[a] / 64);

            if (a >= MSM6295::numAttenuations)
                check(level == 0);
        }

        // Saturated at 2047, the level falls with the attenuation.
        check(chip.getSignal(0) == OkiAdpcm::maxSignal);
    }

    // Four voices at full scale.
    auto rig = OkiRig {};
    rig.chip.setRom({rom.data(), rom.size()});
    rig.play(1, 0xF);

    auto level = 0;

    for (auto i = 0; i < 40; ++i)
        level = rig.chip.step();

    check(level == 4 * 2047 * 256 / 64);
};

auto tBanks = test("MSM6295/bankLatchSelectsTheUpper256K") = []
{
    // Bank 0's phrase 1 rises, bank 1's phrase 1 (its own table) falls.
    auto rom = makeRom(2 * MSM6295::addressSpace);
    writePhrase(rom, 1, 0x400, repeated(7, 20));
    writePhrase(rom, 1, 0x2000, repeated(15, 20), MSM6295::addressSpace);
    rom[static_cast<int>(MSM6295::addressSpace) + 0x10] = 0xAB;

    auto rig = OkiRig {};
    auto& chip = rig.chip;
    chip.setRom({rom.data(), rom.size()});

    check(chip.getBank() == 0);
    check(chip.readRom(0x10) == 0);
    rig.play(1, 0x1);
    check(chip.getAddress(0) == 0x400);
    chip.step();
    check(chip.getSignal(0) > 0);
    chip.write(0x08);

    chip.setBank(1);
    check(chip.getBank() == 1);
    check(chip.readRom(0x10) == 0xAB);
    rig.play(1, 0x1);
    check(chip.getAddress(0) == 0x2000);
    chip.step();
    check(chip.getSignal(0) < 0);

    // Switching banks mid-phrase changes the bytes the voice reads next.
    chip.write(0x08);
    chip.setBank(0);
    writePhrase(rom, 2, 0x2000, repeated(7, 20));
    chip.setRom({rom.data(), rom.size()});
    rig.play(2, 0x1);
    chip.step();
    chip.step();
    check(chip.getSignal(0) > 0);
    chip.setBank(1);
    auto before = chip.getSignal(0);
    chip.step();
    check(chip.getSignal(0) < before);

    // Banks wrap around the ROM supplied.
    chip.setBank(2);
    check(chip.readRom(0x10) == 0);
    chip.setBank(3);
    check(chip.readRom(0x10) == 0xAB);
};

auto tRatePin = test("MSM6295/ssPinSelectsClockOver132Or165") = []
{
    check(OkiRig {true}.chip.getStepRate().hz == 1'000'000);
    check(OkiRig {true}.chip.getStepRate().divider == 132);
    check(OkiRig {false}.chip.getStepRate().divider == 165);

    // A sine of 32 codes a cycle plays at rate / 32.
    auto sine = encodeSine(4000, 32.0, 1800.0);
    auto rom = makeRom();
    writePhrase(rom, 1, 0x400, sine.codes);

    for (auto high: {true, false})
    {
        auto rig = OkiRig {high};
        rig.chip.setRom({rom.data(), rom.size()});
        rig.play(1, 0x1);

        auto samples =
            renderFor(rig.scheduler, rig.chip, Time::fromMilliseconds(400));
        auto expected = 1'000'000.0 / (high ? 132.0 : 165.0) / 32.0;
        check(std::abs(measureFrequency(samples) - expected) < expected * 0.005);
    }

    // The same 200-code phrase lasts 26.4 ms with SS high, 33 ms low.
    auto shortRom = makeRom();
    writePhrase(shortRom, 1, 0x400, repeated(1, 200));

    auto rig = OkiRig {false};
    auto& chip = rig.chip;
    chip.setRom({shortRom.data(), shortRom.size()});
    rig.play(1, 0x1);
    renderFor(rig.scheduler, chip, Time::fromMicroseconds(32'500));
    check(chip.readStatus() == 0xF1);
    renderFor(rig.scheduler, chip, Time::fromMicroseconds(800));
    check(chip.readStatus() == 0xF0);

    // Switching the pin mid-run takes effect from then on.
    chip.setSsPin(true);
    check(chip.getSsPin());
    rig.play(1, 0x1);
    renderFor(rig.scheduler, chip, Time::fromMicroseconds(26'000));
    check(chip.readStatus() == 0xF1);
    renderFor(rig.scheduler, chip, Time::fromMicroseconds(800));
    check(chip.readStatus() == 0xF0);
};

Rom makeNoiseRom()
{
    auto rom = makeRom(2 * MSM6295::addressSpace);
    auto value = 99u;

    for (auto i = 0; i < rom.size(); ++i)
    {
        value = value * 1'664'525u + 1'013'904'223u;
        rom[i] = static_cast<std::uint8_t>(value >> 24);
    }

    for (auto bank = 0u; bank < 2; ++bank)
    {
        for (auto phrase = 0; phrase < MSM6295::numPhrases; ++phrase)
        {
            auto start = 0x400u + static_cast<std::uint32_t>(phrase) * 0x700u;
            setEntry(rom,
                     bank * MSM6295::addressSpace,
                     phrase,
                     start,
                     start + 0x100u + static_cast<std::uint32_t>(phrase) * 13u);
        }
    }

    return rom;
}

void writeCommand(OkiRig& rig, std::uint32_t bits)
{
    switch ((bits >> 28) & 0x3)
    {
        case 0:
            rig.chip.write(static_cast<std::uint8_t>((bits >> 8) & 0x78));
            break;
        case 1:
            rig.chip.setBank(static_cast<int>(bits >> 20) & 1);
            break;
        default:
            rig.play(static_cast<int>(bits >> 8) & 0x7F,
                     static_cast<int>(bits >> 16) & 0xF,
                     static_cast<int>(bits >> 4) % MSM6295::numAttenuations);
            break;
    }
}

Samples runStream(OkiRig& rig, std::uint32_t& value, int commands)
{
    auto samples = Samples {};

    for (auto i = 0; i < commands; ++i)
    {
        value = value * 1'664'525u + 1'013'904'223u;
        writeCommand(rig, value);

        for (auto sample:
             renderFor(rig.scheduler, rig.chip, Time::fromMicroseconds(4'003)))
            samples.add(sample);
    }

    return samples;
}

auto tSaveState = test("MSM6295/loadedStateReplaysTheSameAudio") = []
{
    auto rom = makeNoiseRom();
    auto rig = OkiRig {};
    rig.chip.setRom({rom.data(), rom.size()});

    auto value = 5u;
    runStream(rig, value, 37);
    rig.play(3, 0x1, 2);
    rig.chip.setBank(1);
    rig.chip.write(0x85);

    auto state = Miro::toJSONString(rig);
    auto savedValue = value;
    auto expected = runStream(rig, value, 60);

    auto restored = OkiRig {false};
    restored.chip.setRom({rom.data(), rom.size()});
    Miro::fromJSON(restored, Miro::Json::parse(state));
    check(restored.chip.getBank() == 1);
    check(restored.chip.getSsPin());
    check(restored.chip.isPlaying(0));

    value = savedValue;
    check(runStream(restored, value, 60) == expected);
};

// Fixed: the same on every platform and compiler, or the chip is not
// deterministic. A deliberate change to the chip's output updates it.
constexpr auto expectedHash = std::uint64_t {0x5b48fb79f0b9c59e};

auto tHash = test("MSM6295/audioHashIsFixed") = []
{
    auto rom = makeNoiseRom();
    auto rig = OkiRig {};
    rig.chip.setRom({rom.data(), rom.size()});

    auto value = 777u;
    auto samples = runStream(rig, value, 400);
    auto hash = hashOf(samples);

    std::printf("msm6295 hash: %016llx\n", static_cast<unsigned long long>(hash));

    check(maximum(samples) > 10'000);
    check(minimum(samples) < -10'000);
    check(hash == expectedHash);
};

} // namespace
} // namespace MSM6295Tests
