#include "DriverRegistry.h"

#include <eacp/Core/Utils/Format.h>

#include <algorithm>

namespace Emulate
{
namespace
{
bool hasHashes(const RomFile& file)
{
    return file.crc32.has_value() || !file.sha256.empty();
}

const RomSourceFile* findListed(const eacp::Vector<RomSourceFile>& listing,
                                std::string_view name)
{
    auto slash = name.find_last_of("/\\");

    if (slash != std::string_view::npos)
        name = name.substr(slash + 1);

    auto wanted = eacp::Strings::toLower(name);

    for (auto& file: listing)
        if (file.name == wanted)
            return &file;

    return nullptr;
}

// Whether the source holds the file, reading it only when there are hashes
// to check. Empty when it does, else why not.
std::string findRomFile(const RomSource& source,
                        const eacp::Vector<RomSourceFile>& listing,
                        const RomFile& file)
{
    auto* listed = findListed(listing, file.name);

    if (listed == nullptr)
        return eacp::Strings::format("{}: not found", file.name);

    if (listed->size != file.size)
        return eacp::Strings::format(
            "{}: {} bytes, expected {}", file.name, listed->size, file.size);

    if (!hasHashes(file))
        return {};

    auto bytes = source.read(file.name);

    if (!bytes)
        return eacp::Strings::format("{}: not readable", file.name);

    return checkRomFile(file, eacp::Span<const std::uint8_t> {*bytes});
}

RomMatch matchDriver(const DriverInfo& driver,
                     const RomSource& source,
                     const eacp::Vector<RomSourceFile>& listing)
{
    auto match = RomMatch {};
    match.driver = &driver;

    for (auto& file: driver.roms.files)
    {
        auto error = findRomFile(source, listing, file);

        if (!error.empty())
        {
            match.missing.add(error);
            continue;
        }

        ++match.filesFound;

        if (hasHashes(file))
            ++match.filesVerified;
    }

    return match;
}

bool isBetter(const RomMatch& a, const RomMatch& b)
{
    if (a.missing.size() != b.missing.size())
        return a.missing.size() < b.missing.size();

    if (a.filesVerified != b.filesVerified)
        return a.filesVerified > b.filesVerified;

    return a.filesFound > b.filesFound;
}
} // namespace

LoadedMachine loadMachine(const DriverInfo& driver, const RomSource& source)
{
    return loadMachine(driver, source, driver.roms);
}

LoadedMachine loadMachine(const DriverInfo& driver,
                          const RomSource& source,
                          const RomLayout& layout)
{
    auto loaded = LoadedMachine {};
    auto image = RomImage {};
    auto samples = SampleSet {};

    if (!layout.files.empty())
    {
        image = loadRoms(source, layout);

        if (!image.isValid())
        {
            loaded.error = image.error;
            return loaded;
        }
    }

    if (!driver.sampleNames.empty() && source.isValid())
        samples = loadSamples(source, driver.sampleNames);

    loaded.machine = driver.create(image, samples);

    if (!loaded.isValid())
        loaded.error =
            eacp::Strings::format("{}: the machine could not be built", driver.name);

    return loaded;
}

DriverRegistry::DriverRegistry(eacp::Span<const Registrar> registrars)
{
    for (auto registrar: registrars)
        registrar(*this);
}

bool DriverRegistry::add(DriverInfo driver)
{
    if (driver.name.empty() || !driver.create || find(driver.name) != nullptr)
        return false;

    drivers.add(std::move(driver));
    return true;
}

const DriverInfo* DriverRegistry::find(std::string_view name) const
{
    for (auto& driver: drivers)
        if (driver.name == name)
            return &driver;

    return nullptr;
}

eacp::Vector<RomMatch> DriverRegistry::identify(const RomSource& source) const
{
    auto matches = eacp::Vector<RomMatch> {};

    if (!source.isValid())
        return matches;

    auto listing = source.listFiles();

    for (auto& driver: drivers)
    {
        if (!driver.needsRoms())
            continue;

        auto match = matchDriver(driver, source, listing);

        if (match.filesFound > 0)
            matches.add(std::move(match));
    }

    std::stable_sort(matches.begin(), matches.end(), isBetter);
    return matches;
}

const DriverInfo* DriverRegistry::identifyBest(const RomSource& source) const
{
    auto matches = identify(source);

    if (matches.empty() || !matches[0].isComplete())
        return nullptr;

    return matches[0].driver;
}

} // namespace Emulate
