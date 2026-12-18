// Writes the homebrew test program and the synthetic graphics ROMs and PROMs
// of MazeTestSupport.h as the namcoz80maze driver's ROM set, a file per chip,
// so the apps (Headless, the Emulator) can run the board without a game. A
// build step runs it; nothing it writes is committed.

#include "MazeTestSupport.h"

#include <eacp/Core/App/App.h>
#include <eacp/Core/App/Args.h>

#include <string>

namespace
{
int writeMazeRomSet()
{
    auto folder = std::string {};

    auto cli = eacp::Args::Parser {
        "WriteMazeRomSet",
        "Writes the Namco Z80 maze board's homebrew test ROM set to a folder."};
    cli.positional(folder, "folder").required();

    if (auto code = cli.exitCodeFor(cli.parse()))
        return *code;

    auto path = eacp::FilePath {folder};
    eacp::Files::createDirectories(path);
    MazeTestSupport::writeRomSet(path, MazeTestSupport::makeProgramRegion());
    return 0;
}
} // namespace

int main(int argc, char* argv[])
{
    return eacp::Apps::runConsole(argc, argv, writeMazeRomSet);
}
