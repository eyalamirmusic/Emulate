#include "GameLists.h"

#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <exception>

namespace Emulate
{
namespace
{
const GameListFormat* findFormat(eacp::Span<const GameListFormat> formats,
                                 std::string_view board)
{
    for (auto& format: formats)
        if (format.board == board)
            return &format;

    return nullptr;
}

std::string getBoardNames(eacp::Span<const GameListFormat> formats)
{
    auto names = eacp::Vector<std::string> {};

    for (auto& format: formats)
        names.add(std::string {format.board});

    return eacp::Strings::join(names, ", ");
}

// The list's games and its parser, or why there are none.
std::string addGames(DriverRegistry& registry,
                     const Miro::JSON& list,
                     eacp::Span<const GameListFormat> formats)
{
    if (formats.empty())
        return "No board reads game lists";

    if (list.isArray())
        return formats[0].addGames(registry, list);

    if (!list.isObject())
        return "Expected a game list object or an array of games";

    auto& keys = list.asObject();
    auto* format = &formats[0];

    if (auto board = keys.find("board"); board != keys.end())
    {
        if (!board->second.isString())
            return "The game list's \"board\" should be a board name";

        format = findFormat(formats, board->second.asString());

        if (format == nullptr)
            return eacp::Strings::format(
                "Unknown board \"{}\" in the game list (known: {})",
                board->second.asString(),
                getBoardNames(formats));
    }

    auto games = keys.find("games");

    if (games == keys.end() || !games->second.isArray())
        return "Expected a \"games\" array in the game list";

    return format->addGames(registry, games->second);
}
} // namespace

std::string addGameList(DriverRegistry& registry,
                        std::string_view json,
                        eacp::Span<const GameListFormat> formats)
{
    auto list = Miro::JSON {};

    try
    {
        list = Miro::Json::parse(json);
    }
    catch (const std::exception& error)
    {
        return eacp::Strings::format("Bad game list: {}", error.what());
    }

    return addGames(registry, list, formats);
}

} // namespace Emulate
