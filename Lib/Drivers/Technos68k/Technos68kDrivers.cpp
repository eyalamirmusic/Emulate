#include "Technos68kDrivers.h"

#include <array>
#include <string_view>

namespace Emulate
{
namespace
{
constexpr auto boardName = "technos68k";

struct KnownChip
{
    std::string_view name;
    std::uint32_t crc32 = 0;
};

// The CRC32 of each chip of the default set, read from the set's zip.
constexpr auto knownChips = std::array<KnownChip, 15> {{
    {"31a14-2.ic18", 0x5d06bfd1},
    {"31a13-2.ic19", 0x7175bca7},
    {"31a11-2.ic42", 0x5ddebfea},
    {"31j10.ic73", 0x6c522edb},
    {"31a12-0.ic33", 0xd0803e20},
    {"31j0.ic1", 0x8a12b450},
    {"31j1.ic2", 0x82ed7155},
    {"31j2.ic8", 0xb5a97465},
    {"31j3.ic9", 0xe395cf1d},
    {"31j4.ic10", 0x00edb66a},
    {"31j5.ic11", 0x2ce545e8},
    {"31j6.ic12", 0x79956cf8},
    {"31j7.ic13", 0x74d774c3},
    {"31j8.ic14", 0x44abe127},
    {"31j9.ic15", 0xdd387289},
}};

RomLayout makeDefaultLayout()
{
    auto layout = Technos68k::getRomLayout(getTechnos68kDefaultFiles());

    for (auto& file: layout.files)
        for (auto& chip: knownChips)
            if (file.name == chip.name)
                file.crc32 = chip.crc32;

    return layout;
}
} // namespace

Technos68kRomFiles getTechnos68kDefaultFiles()
{
    auto files = Technos68kRomFiles {};
    files.programEven = std::string {knownChips[0].name};
    files.programOdd = std::string {knownChips[1].name};
    files.sound = std::string {knownChips[2].name};
    files.samples = std::string {knownChips[3].name};
    files.text = std::string {knownChips[4].name};

    for (auto index = 0; index < 2; ++index)
        files.background[index] = std::string {knownChips[5 + index].name};

    for (auto index = 0; index < 8; ++index)
        files.sprites[index] = std::string {knownChips[7 + index].name};

    return files;
}

DriverInfo makeTechnos68kDriver()
{
    auto driver = DriverInfo {};
    driver.name = boardName;
    driver.description = Technos68k::makeInfo().description;
    driver.board = boardName;
    driver.year = "1991";
    driver.manufacturer = "Technos";
    driver.machine = Technos68k::makeInfo();
    driver.roms = makeDefaultLayout();
    driver.create = [](const RomImage& image, const SampleSet&)
    {
        auto region =
            eacp::Span<const std::uint8_t> {image.bytes.data(), image.bytes.size()};
        return eacp::OwningPointer<Machine> {eacp::makeOwned<Technos68k>(region)};
    };
    return driver;
}

void addTechnos68kDrivers(DriverRegistry& registry)
{
    registry.add(makeTechnos68kDriver());
}

} // namespace Emulate
