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

auto tNestedZip = test("RomLoader/readsTheSetInsideAWrapperZip") = []
{
    auto rom = loadTestRom();
    auto folder = ScratchFolder {"EmulateRomNestedZip"};
    auto inner = zipChips(rom);

    auto wrapper = eacp::Zip::Writer {};
    wrapper.add("download/board.zip", eacp::Span<const std::uint8_t> {inner});
    auto zipPath = folder.path / "wrapper.zip";
    writeBytes(zipPath, wrapper.finish());

    auto source = RomSource {zipPath};
    check(source.isValid());
    check(source.listFiles().size() == 5);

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

Emulate::RomFile interleaved(std::string name, int offset, int size, int stride, int lane)
{
    auto file = Emulate::RomFile {};
    file.name = std::move(name);
    file.offset = offset;
    file.size = size;
    file.stride = stride;
    file.lane = lane;
    return file;
}

Emulate::RomLayout layoutOf(int regionSize,
                            std::initializer_list<Emulate::RomFile> files)
{
    auto layout = Emulate::RomLayout {};
    layout.regionSize = regionSize;

    for (auto& file: files)
        layout.files.add(file);

    return layout;
}

auto tEvenOdd = test("RomLoader/interleavesEvenAndOddChips") = []
{
    auto folder = ScratchFolder {"EmulateRomEvenOdd"};
    writeBytes(folder.path / "prog.even", Bytes {0x10, 0x12, 0x14, 0x16});
    writeBytes(folder.path / "prog.odd", Bytes {0x11, 0x13, 0x15, 0x17});

    auto layout = layoutOf(12,
                           {interleaved("prog.even", 2, 4, 2, 0),
                            interleaved("prog.odd", 2, 4, 2, 1)});

    auto image = Emulate::loadRoms(RomSource {folder.path}, layout);
    check(image.isValid());
    check(image.bytes
          == Bytes {0xFF,
                    0xFF,
                    0x10,
                    0x11,
                    0x12,
                    0x13,
                    0x14,
                    0x15,
                    0x16,
                    0x17,
                    0xFF,
                    0xFF});
};

auto tFourWay = test("RomLoader/interleavesFourChips") = []
{
    auto folder = ScratchFolder {"EmulateRomFourWay"};
    auto layout = layoutOf(8, {});

    for (auto lane = 0; lane < 4; ++lane)
    {
        auto name = eacp::Strings::format("chip{}", lane);
        auto chip = Bytes {};
        chip.add(static_cast<std::uint8_t>(lane));
        chip.add(static_cast<std::uint8_t>(4 + lane));
        writeBytes(folder.path / name, chip);
        layout.files.add(interleaved(name, 0, 2, 4, lane));
    }

    auto image = Emulate::loadRoms(RomSource {folder.path}, layout);
    check(image.isValid());
    check(image.bytes == Bytes {0, 1, 2, 3, 4, 5, 6, 7});
};

auto tBadInterleave = test("RomLoader/rejectsABadInterleave") = []
{
    auto folder = ScratchFolder {"EmulateRomBadInterleave"};
    writeBytes(folder.path / "prog.odd", Bytes {1, 2, 3, 4});
    auto source = RomSource {folder.path};

    auto errorFor = [&](const Emulate::RomFile& file, int regionSize)
    { return Emulate::loadRoms(source, layoutOf(regionSize, {file})).error; };

    check(errorFor(interleaved("prog.odd", 0, 4, 2, 2), 8)
          == "prog.odd: lane 2 is not within a stride of 2");
    check(errorFor(interleaved("prog.odd", 0, 4, 0, 0), 8)
          == "prog.odd: lane 0 is not within a stride of 0");
    check(errorFor(interleaved("prog.odd", 0, 4, 2, -1), 8)
          == "prog.odd: lane -1 is not within a stride of 2");

    // The odd chip's last byte lands on byte 7, so a 7-byte region is short.
    check(errorFor(interleaved("prog.odd", 0, 4, 2, 1), 7)
          == "prog.odd: does not fit in the ROM region");
    check(errorFor(interleaved("prog.odd", 0, 4, 2, 1), 8).empty());
};

auto tInterleavedCrc = test("RomLoader/checksEachInterleavedChipsCrc") = []
{
    auto folder = ScratchFolder {"EmulateRomInterleavedCrc"};
    auto even = Bytes {0x10, 0x12};
    auto odd = Bytes {0x11, 0x13};
    writeBytes(folder.path / "prog.even", even);
    writeBytes(folder.path / "prog.odd", odd);

    auto evenFile = interleaved("prog.even", 0, 2, 2, 0);
    auto oddFile = interleaved("prog.odd", 0, 2, 2, 1);
    evenFile.crc32 = Emulate::crc32(eacp::Span<const std::uint8_t> {even});
    oddFile.crc32 = Emulate::crc32(eacp::Span<const std::uint8_t> {even});

    auto image =
        Emulate::loadRoms(RomSource {folder.path}, layoutOf(4, {evenFile, oddFile}));

    check(!image.isValid());
    check(image.error
          == eacp::Strings::format(
              "prog.odd: CRC32 {}, expected {}",
              Emulate::toHex(Emulate::crc32(eacp::Span<const std::uint8_t> {odd})),
              Emulate::toHex(*oddFile.crc32)));

    oddFile.crc32 = Emulate::crc32(eacp::Span<const std::uint8_t> {odd});
    image =
        Emulate::loadRoms(RomSource {folder.path}, layoutOf(4, {evenFile, oddFile}));

    check(image.isValid());
    check(image.bytes == Bytes {0x10, 0x11, 0x12, 0x13});
};
} // namespace
} // namespace RomLoaderTests
