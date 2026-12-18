// ROM and sample loading: a board's ROM region assembled from chip files in a
// folder or a zip (names matched ignoring case and folders inside the
// archive), missing and wrongly sized files reported, WAV samples decoded and
// mixed to mono with missing ones left empty, and a machine built from a zip
// running exactly as one built from the bytes.

#include "Common.h"

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/Zip.h>

namespace RomLoaderTests
{
using namespace nano;
using namespace DriversTestSupport;
using Emulate::RomSource;

namespace
{
const std::array<std::string_view, 4> socketNames {
    "rom.h", "rom.g", "rom.f", "rom.e"};

Bytes chipOf(const Bytes& rom, int index)
{
    constexpr auto chipSize = Midway8080BW::romSize / 4;
    auto chip = Bytes {};

    for (auto i = 0; i < chipSize; ++i)
        chip.add(rom[index * chipSize + i]);

    return chip;
}

void writeChips(const eacp::FilePath& folder, const Bytes& rom)
{
    auto stored =
        std::array<std::string_view, 4> {"ROM.H", "rom.g", "Rom.F", "rom.e"};

    for (auto index = 0; index < 4; ++index)
        writeBytes(folder / stored[index], chipOf(rom, index));
}

Bytes zipChips(const Bytes& rom)
{
    auto writer = eacp::Zip::Writer {};

    for (auto index = 0; index < 4; ++index)
    {
        auto chip = chipOf(rom, index);
        writer.add(eacp::Strings::format("set/{}", socketNames[index]),
                   eacp::Span<const std::uint8_t> {chip});
    }

    auto wav = makeWav(makeTone(500, 10, 4'000, 11'025).data, 11'025);
    writer.add("set/port3bit1.wav", eacp::Span<const std::uint8_t> {wav});
    return writer.finish();
}

auto tFolder = test("RomLoader/assemblesTheRegionFromAFolder") = []
{
    auto rom = loadTestRom();
    auto folder = ScratchFolder {"EmulateRomFolder"};
    writeChips(folder.path, rom);

    auto source = RomSource {folder.path};
    check(source.isValid());

    auto image = Emulate::loadRoms(source, Midway8080BW::getRomLayout(socketNames));
    check(image.isValid());
    check(image.bytes == rom);
};

auto tZip = test("RomLoader/findsFilesInsideAZipFolder") = []
{
    auto rom = loadTestRom();
    auto folder = ScratchFolder {"EmulateRomZip"};
    auto zipPath = folder.path / "board.zip";
    writeBytes(zipPath, zipChips(rom));

    auto source = RomSource {zipPath};
    check(source.isValid());

    auto image = Emulate::loadRoms(source, Midway8080BW::getRomLayout(socketNames));
    check(image.isValid());
    check(image.bytes == rom);
};

auto tSingleImage = test("RomLoader/loadsOneWholeImage") = []
{
    auto folder = ScratchFolder {"EmulateRomSingle"};
    writeBytes(folder.path / "program.bin", loadTestRom());

    auto source = RomSource {folder.path};
    auto image =
        Emulate::loadRoms(source, Midway8080BW::getSingleRomLayout("program.bin"));

    check(image.isValid());
    check(image.bytes == loadTestRom());
};

auto tMissing = test("RomLoader/reportsAMissingFile") = []
{
    auto rom = loadTestRom();
    auto folder = ScratchFolder {"EmulateRomMissing"};
    writeChips(folder.path, rom);
    eacp::Files::removeFile(folder.path / "rom.g");

    auto image = Emulate::loadRoms(RomSource {folder.path},
                                   Midway8080BW::getRomLayout(socketNames));

    check(!image.isValid());
    check(image.error == "rom.g: not found");
};

auto tWrongSize = test("RomLoader/reportsAWronglySizedFile") = []
{
    auto rom = loadTestRom();
    auto folder = ScratchFolder {"EmulateRomSize"};
    writeChips(folder.path, rom);
    eacp::Files::writeFile(folder.path / "Rom.F", std::string_view {"short"});

    auto image = Emulate::loadRoms(RomSource {folder.path},
                                   Midway8080BW::getRomLayout(socketNames));

    check(!image.isValid());
    check(image.error == "rom.f: 5 bytes, expected 2048");
};

auto tNoSource = test("RomLoader/reportsASourceThatIsNotThere") = []
{
    auto source = RomSource {eacp::FilePath::tempDirectory() / "no-such-set.zip"};
    check(!source.isValid());

    auto image = Emulate::loadRoms(source, Midway8080BW::getSingleRomLayout("a"));
    check(!image.isValid());
};

auto tDecodeWav = test("Samples/decodesWavAndMixesToMono") = []
{
    auto stereo = eacp::Vector<std::int16_t> {1000, 3000, -2000, -4000, 0, 100};
    auto wav = makeWav(stereo, 8'000, 2);
    auto sample = Emulate::decodeWav(wav);

    check(sample.has_value());
    check(sample->sampleRate == 8'000);
    check(sample->data == eacp::Vector<std::int16_t> {2000, -3000, 50});

    auto garbage = Bytes {1, 2, 3, 4};
    check(!Emulate::decodeWav(garbage).has_value());
};

auto tResample = test("Samples/resamplesByLinearInterpolation") = []
{
    auto sample = Emulate::Sample {{0, 1000, 2000, 3000}, 24'000};
    auto doubled = Emulate::resample(sample, 48'000);

    check(doubled.sampleRate == 48'000);
    check(
        doubled.data
        == eacp::Vector<std::int16_t> {0, 500, 1000, 1500, 2000, 2500, 3000, 3000});

    auto same = Emulate::resample(sample, 24'000);
    check(same.data == sample.data);
};

auto tLoadSamples = test("Samples/loadsByNameLeavingMissingOnesEmpty") = []
{
    auto rom = loadTestRom();
    auto folder = ScratchFolder {"EmulateSamples"};
    auto zipPath = folder.path / "board.zip";
    writeBytes(zipPath, zipChips(rom));

    auto samples =
        Emulate::loadSamples(RomSource {zipPath}, Midway8080BW::getSampleNames());

    check(samples.size() == Midway8080BW::numSounds);
    check(samples[1].data.size() == 500);
    check(samples[1].sampleRate == 11'025);

    auto empty = 0;
    for (auto& sample: samples)
        empty += sample.isEmpty() ? 1 : 0;

    check(empty == Midway8080BW::numSounds - 1);
};

auto tMachineFromZip = test("RomLoader/machineFromAZipRunsAsFromBytes") = []
{
    auto rom = loadTestRom();
    auto folder = ScratchFolder {"EmulateZipMachine"};
    auto zipPath = folder.path / "board.zip";
    writeBytes(zipPath, zipChips(rom));

    auto source = RomSource {zipPath};
    auto image = Emulate::loadRoms(source, Midway8080BW::getRomLayout(socketNames));
    auto samples = Emulate::loadSamples(source, Midway8080BW::getSampleNames());

    auto fromZip = Midway8080BW {image.bytes, samples};
    auto fromBytes = Midway8080BW {rom, samples};

    for (auto frame = 0; frame < 40; ++frame)
    {
        fromZip.getInputs().set(Emulate::Button::p1Button1, frame > 25);
        fromBytes.getInputs().set(Emulate::Button::p1Button1, frame > 25);

        auto& a = fromZip.runFrame();
        auto& b = fromBytes.runFrame();
        check(a.picture.hash() == b.picture.hash());
        check(a.audio.hash() == b.audio.hash());
    }
};
} // namespace
} // namespace RomLoaderTests
