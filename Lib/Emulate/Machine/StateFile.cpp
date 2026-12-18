#include "StateFile.h"
#include "Machine.h"

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Zip.h>

#include <exception>

namespace Emulate
{
namespace
{
void addUint32(StateBytes& bytes, std::uint32_t value)
{
    for (auto i = 0; i < 4; ++i)
        bytes.add(static_cast<std::uint8_t>(value >> (8 * i)));
}

void addText(StateBytes& bytes, std::string_view text)
{
    for (auto character: text)
        bytes.add(static_cast<std::uint8_t>(character));
}

// Reads the file's fields front to back, failing once it runs out.
struct Cursor
{
    bool has(int count) const noexcept
    {
        return count >= 0 && position + count <= bytes.size();
    }

    std::uint32_t takeUint32()
    {
        auto value = std::uint32_t {0};

        for (auto i = 0; i < 4; ++i)
            value |= static_cast<std::uint32_t>(bytes[position + i]) << (8 * i);

        position += 4;
        return value;
    }

    std::string takeText(int count)
    {
        auto text =
            std::string(reinterpret_cast<const char*>(bytes.data()) + position,
                        static_cast<std::size_t>(count));
        position += count;
        return text;
    }

    eacp::Span<const std::uint8_t> rest() const
    {
        return {bytes.data() + position, bytes.size() - position};
    }

    eacp::Span<const std::uint8_t> bytes;
    int position = 0;
};

StateFile::Contents fail(std::string error)
{
    auto contents = StateFile::Contents {};
    contents.error = std::move(error);
    return contents;
}

StateBytes toBytes(const std::string& text)
{
    auto bytes = StateBytes {};
    bytes.reserve(static_cast<int>(text.size()));
    addText(bytes, text);
    return bytes;
}
} // namespace

StateBytes compressState(std::string_view state)
{
    return eacp::Zip::compress(state, eacp::Zip::Level::fastest);
}

std::optional<std::string> decompressState(eacp::Span<const std::uint8_t> bytes)
{
    return eacp::Zip::decompressText(bytes);
}

StateBytes StateFile::encode(const StateFileHeader& header, std::string_view state)
{
    auto headerJson = Miro::toJSONString(header);
    auto payload = compressState(state);

    auto bytes = StateBytes {};
    addText(bytes, magic);
    addUint32(bytes, formatVersion);
    addUint32(bytes, static_cast<std::uint32_t>(headerJson.size()));
    addText(bytes, headerJson);

    for (auto byte: payload)
        bytes.add(byte);

    return bytes;
}

StateFile::Contents StateFile::decode(eacp::Span<const std::uint8_t> bytes)
{
    auto cursor = Cursor {bytes};
    auto magicSize = static_cast<int>(magic.size());

    if (!cursor.has(magicSize + 8) || cursor.takeText(magicSize) != magic)
        return fail("Not a save state file");

    auto version = cursor.takeUint32();

    if (version != formatVersion)
        return fail(eacp::Strings::format(
            "Save state format {}, expected {}", version, formatVersion));

    auto headerSize = static_cast<int>(cursor.takeUint32());

    if (!cursor.has(headerSize))
        return fail("The save state file is cut short");

    auto contents = StateFile::Contents {};

    try
    {
        auto headerJson = cursor.takeText(headerSize);
        Miro::fromJSON(contents.header, Miro::Json::parse(headerJson));
    }
    catch (const std::exception&)
    {
        return fail("The save state's header is damaged");
    }

    auto state = decompressState(cursor.rest());

    if (!state)
        return fail("The save state's data is damaged");

    contents.state = std::move(*state);
    return contents;
}

std::string saveStateFile(Machine& machine,
                          std::string_view driverName,
                          const eacp::FilePath& path)
{
    auto header = StateFileHeader {
        std::string(driverName), machine.getInfo().name, Machine::stateVersion};
    auto bytes = StateFile::encode(header, machine.saveState());

    try
    {
        eacp::Files::writeFileAtomically(path,
                                         eacp::Span<const std::uint8_t> {bytes});
    }
    catch (const std::exception& error)
    {
        return error.what();
    }

    return {};
}

std::string loadStateFile(Machine& machine,
                          std::string_view driverName,
                          const eacp::FilePath& path)
{
    if (!eacp::Files::isFile(path))
        return eacp::Strings::format("No save state at {}", path.str());

    auto bytes = toBytes(eacp::Files::readFile(path));
    auto contents = StateFile::decode(eacp::Span<const std::uint8_t> {bytes});

    if (!contents.isValid())
        return contents.error;

    auto& header = contents.header;

    if (header.driver != driverName)
        return eacp::Strings::format(
            "The save state is for {}, not {}", header.driver, driverName);

    if (header.machine != machine.getInfo().name)
        return eacp::Strings::format("The save state is for the {} machine, not {}",
                                     header.machine,
                                     machine.getInfo().name);

    if (header.stateVersion != Machine::stateVersion)
        return eacp::Strings::format("Save state version {}, expected {}",
                                     header.stateVersion,
                                     Machine::stateVersion);

    // A state that passes the header but fails part-way would leave the
    // machine half loaded: put the one it had back.
    auto previous = machine.saveState();

    if (!machine.loadState(contents.state))
    {
        machine.loadState(previous);
        return "The save state does not fit this machine";
    }

    return {};
}

} // namespace Emulate
