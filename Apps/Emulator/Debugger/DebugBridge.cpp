#include "DebugBridge.h"

#include "DebugAddresses.h"

#include <Emulate/Debug/DebugViews.h>
#include <Emulate/Memory/AddressSpace.h>
#include <Emulate/Video/Bitmap.h>

#include <algorithm>
#include <utility>

namespace Emulate
{
namespace
{
// Elements per row in a gfx set's picture.
constexpr int gfxColumns = 16;

Rgba colourOf(const DebugGfxSet& set, int pen)
{
    auto index = pen;

    if (set.lookup != nullptr)
        index = pen < set.lookup->getSize() ? set.lookup->get(pen) : 0;

    if (set.palette == nullptr || index >= set.palette->getSize())
        return {0, 0, 0, 255};

    return set.palette->getColour(index);
}

void drawGfxSet(const DebugGfxSet& set, int colour, Picture& picture)
{
    auto& gfx = *set.gfx;
    auto width = gfx.getWidth();
    auto height = gfx.getHeight();
    auto count = gfx.getCount();
    auto rows = (count + gfxColumns - 1) / gfxColumns;

    picture.setSize(gfxColumns * width, std::max(rows, 1) * height);
    picture.fill({0, 0, 0, 255});

    auto penBase = colour * gfx.getColourGranularity();

    for (auto code = 0; code < count; ++code)
    {
        auto left = (code % gfxColumns) * width;
        auto top = (code / gfxColumns) * height;
        auto* element = gfx.getElement(code);

        for (auto y = 0; y < height; ++y)
            for (auto x = 0; x < width; ++x)
                picture.setPixel(left + x,
                                 top + y,
                                 colourOf(set, penBase + element[y * width + x]));
    }
}
} // namespace

DebugBridge::DebugBridge(Machine& machineToUse)
    : machine(machineToUse)
{
}

void DebugBridge::setVisible(bool shouldBeVisible) noexcept
{
    visible = shouldBeVisible;
}

const DebugSnapshot* DebugBridge::takeSnapshot() noexcept
{
    return snapshots.takeLatest();
}

void DebugBridge::post(Command command)
{
    auto lock = std::lock_guard {commandLock};
    commands.add(std::move(command));
}

void DebugBridge::pause()
{
    post([this] { setPaused(true); });
}

void DebugBridge::resume()
{
    post(
        [this]
        {
            debugger.cancelStep();
            setPaused(false);
        });
}

void DebugBridge::step(int cpu)
{
    post(
        [this, cpu]
        {
            if (auto* processor = processorAt(cpu))
            {
                debugger.step(*processor);
                setPaused(true);
                stepRequested = true;
            }
        });
}

void DebugBridge::runTo(int cpu, std::uint32_t address)
{
    post(
        [this, cpu, address]
        {
            if (auto* processor = processorAt(cpu))
            {
                debugger.runTo(*processor, address);
                setPaused(false);
            }
        });
}

void DebugBridge::toggleBreakpoint(int cpu, std::uint32_t address)
{
    post(
        [this, cpu, address]
        {
            if (auto* processor = processorAt(cpu))
                debugger.toggleBreakpoint(*processor, address);
        });
}

void DebugBridge::clearBreakpoints()
{
    post([this] { debugger.clearBreakpoints(); });
}

void DebugBridge::poke(int space, std::uint32_t address, std::uint8_t value)
{
    post(
        [this, space, address, value]
        {
            auto spaces = collectSpaces();

            if (space >= 0 && space < spaces.size())
                spaces[space]->poke(address, value);
        });
}

void DebugBridge::setRegister(int cpu, int index, std::uint32_t value)
{
    post(
        [this, cpu, index, value]
        {
            if (auto* processor = processorAt(cpu))
                processor->setDebugRegister(index, value);
        });
}

void DebugBridge::setGfxColour(int gfxSet, int colour)
{
    post(
        [this, gfxSet, colour]
        {
            if (gfxSet < 0)
                return;

            while (gfxColours.size() <= gfxSet)
                gfxColours.add(0);

            gfxColours[gfxSet] = colour;
        });
}

void DebugBridge::setViewedAddresses(const DebugViewedAddresses& viewedToUse)
{
    if (viewedToUse == postedViewed)
        return;

    postedViewed = viewedToUse;
    post([this, viewedToUse] { viewed = viewedToUse; });
}

void DebugBridge::runCommands()
{
    {
        auto lock = std::lock_guard {commandLock};
        std::swap(commands, running);
    }

    for (auto& command: running)
        command();

    running.clear();
}

bool DebugBridge::takeStepRequest() noexcept
{
    return std::exchange(stepRequested, false);
}

bool DebugBridge::runFrame()
{
    auto finished = debugger.runFrame();

    if (debugger.isStopped())
        setPaused(true);

    return finished;
}

void DebugBridge::setPaused(bool shouldPause) noexcept
{
    paused = shouldPause;
    pausedFlag = shouldPause;
}

Processor* DebugBridge::processorAt(int cpu) const
{
    auto& processors = machine.getProcessors();
    return cpu >= 0 && cpu < processors.size() ? processors[cpu] : nullptr;
}

eacp::Vector<AddressSpace*> DebugBridge::collectSpaces() const
{
    auto spaces = eacp::Vector<AddressSpace*> {};

    for (auto* processor: machine.getProcessors())
        for (auto* space: processor->getAddressSpaces())
            spaces.addIfNotThere(space);

    return spaces;
}

void DebugBridge::publishSnapshot()
{
    if (!visible.load())
        return;

    takeSnapshot(snapshots.getWriteSlot());
    snapshots.publish();
}

void DebugBridge::takeSnapshot(DebugSnapshot& snapshot)
{
    snapshot.frameNumber = machine.getFrameNumber();
    snapshot.paused = paused;
    snapshot.midFrame = debugger.isMidFrame();
    snapshot.stoppedCpu = -1;

    auto& processors = machine.getProcessors();
    auto spaces = collectSpaces();

    if (paused && debugger.isStopped())
    {
        snapshot.stoppedCpu = processors.getIndexOf(debugger.getStoppedProcessor());
        snapshot.stoppedAddress = debugger.getStoppedAddress();
    }

    snapshot.cpus.clear();

    for (auto* processor: processors)
    {
        auto cpu = DebugSnapshot::Cpu {};
        cpu.name = processor->getName();
        cpu.registers = processor->getDebugRegisters();
        cpu.pc = processor->getProgramCounter();
        cpu.flags = processor->getFlagsText();
        cpu.disassembler = processor->getDisassembler();
        cpu.instructionAlignment = processor->getInstructionAlignment();
        cpu.breakpoints = debugger.getBreakpoints(*processor);

        auto programSpaces = processor->getAddressSpaces();

        if (!programSpaces.empty())
            cpu.programSpace = spaces.getIndexOf(programSpaces[0]);

        snapshot.cpus.add(std::move(cpu));
    }

    // Kept the same size from one snapshot to the next, so the copies reuse
    // their storage.
    if (snapshot.spaces.size() != spaces.size())
    {
        snapshot.spaces.clear();

        for (auto i = 0; i < spaces.size(); ++i)
            snapshot.spaces.create();
    }

    for (auto i = 0; i < spaces.size(); ++i)
        takeSpace(*spaces[i], i, snapshot);

    takeVideo(snapshot);
}

// A space of up to maxBytes is copied whole, as it always was. A bigger one
// would cost megabytes a refresh, so only what the windows can show is copied:
// the listing's reach around each program counter that addresses it and
// around the listing's own address, and the memory view's rows. A part looked
// at for the first time shows in the snapshot after it.
void DebugBridge::takeSpace(const AddressSpace& space,
                            int index,
                            DebugSnapshot& snapshot)
{
    auto& copy = snapshot.spaces[index];
    copy.name = space.getName();
    copy.addressBits = space.getAddressBits();
    copy.addressMask = space.getAddressMask();

    auto size = std::uint64_t {copy.addressMask} + 1;
    auto used = 0;

    auto addWindow = [&](std::uint64_t from, std::uint64_t to)
    {
        to = std::min(to, size);

        if (from >= to)
            return;

        if (used == copy.windows.size())
            copy.windows.create();

        auto& window = copy.windows[used++];
        auto count = static_cast<int>(to - from);

        window.start = static_cast<std::uint32_t>(from);
        window.bytes.resize(count, 0);

        for (auto offset = 0; offset < count; ++offset)
            window.bytes[offset] =
                space.peek(window.start + static_cast<std::uint32_t>(offset));
    };

    auto addListingAround = [&](std::uint32_t address)
    {
        address &= copy.addressMask;
        auto before = static_cast<std::uint32_t>(DebugAddresses::listingBytesBefore);
        auto from = address >= before ? address - before : 0u;
        addWindow(from, std::uint64_t {address} + DebugAddresses::listingBytesAfter);
    };

    auto& cpus = snapshot.cpus;

    if (size <= static_cast<std::uint64_t>(DebugSnapshot::maxBytes))
    {
        addWindow(0, size);
    }
    else
    {
        for (auto& cpu: cpus)
            if (cpu.programSpace == index)
                addListingAround(cpu.pc);

        if (viewed.listingCpu >= 0 && viewed.listingCpu < cpus.size()
            && cpus[viewed.listingCpu].programSpace == index)
            addListingAround(viewed.listingAddress);

        if (viewed.memorySpace == index)
        {
            auto from = std::uint64_t {viewed.memoryStart & copy.addressMask};
            auto length = std::min<std::uint64_t>(viewed.memoryLength,
                                                  DebugSnapshot::maxBytes);
            addWindow(from, from + length);
        }
    }

    while (copy.windows.size() > used)
        copy.windows.pop_back();
}

void DebugBridge::takeVideo(DebugSnapshot& snapshot)
{
    auto* views = machine.getDebugViews();

    if (views == nullptr)
    {
        snapshot.palettes.clear();
        snapshot.gfxSets.clear();
        snapshot.tilemaps.clear();
        return;
    }

    snapshot.palettes.clear();

    for (auto& palette: views->getDebugPalettes())
    {
        auto copy = DebugSnapshot::Colours {palette.name, {}};

        for (auto colour: palette.palette->getColours())
            copy.colours.add(colour);

        snapshot.palettes.add(std::move(copy));
    }

    auto gfxSets = views->getDebugGfxSets();

    while (snapshot.gfxSets.size() > gfxSets.size())
        snapshot.gfxSets.pop_back();

    while (snapshot.gfxSets.size() < gfxSets.size())
        snapshot.gfxSets.create();

    for (auto i = 0; i < gfxSets.size(); ++i)
    {
        auto& set = gfxSets[i];
        auto& image = snapshot.gfxSets[i];
        auto colour = i < gfxColours.size() ? gfxColours[i] : 0;

        image.name = set.name;
        image.numColours = std::max(set.numColours, 1);
        image.colour = std::clamp(colour, 0, image.numColours - 1);
        drawGfxSet(set, image.colour, image.picture);
    }

    auto tilemaps = views->getDebugTilemaps();

    while (snapshot.tilemaps.size() > tilemaps.size())
        snapshot.tilemaps.pop_back();

    while (snapshot.tilemaps.size() < tilemaps.size())
        snapshot.tilemaps.create();

    for (auto i = 0; i < tilemaps.size(); ++i)
    {
        auto& tilemap = *tilemaps[i].tilemap;
        auto& image = snapshot.tilemaps[i];
        auto bitmap = IndexedBitmap {tilemap.getWidthInPixels(),
                                     tilemap.getHeightInPixels()};

        auto options = Tilemap::DrawOptions {};
        options.opaque = true;
        tilemap.draw(bitmap, bitmap.getBounds(), options);

        image.name = tilemaps[i].name;
        renderToPicture(bitmap, *tilemaps[i].palette, image.picture);
    }
}
} // namespace Emulate
