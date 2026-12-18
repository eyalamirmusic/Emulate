// Debugger breaks around interrupts: stopping at breakpoints and steps, then
// carrying on, must leave every interrupt, slice and timer where a run that
// never stopped has it. Two processors that talk without telling the
// scheduler, through shared RAM and a sound chip, with a short quantum and a
// cross-processor interrupt, show any slice a break moved in their state,
// picture and audio.

#include <Emulate/CPU/I8080Processor.h>
#include <Emulate/CPU/InterruptLine.h>
#include <Emulate/CPU/Z80Processor.h>
#include <Emulate/Emulate.h>
#include <Emulate/Sound/SN76489.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/Format.h>

#include <cstdint>
#include <initializer_list>

namespace BreakDeterminismTests
{
using namespace nano;
using Emulate::AddressSpace;
using Emulate::Clock;
using Emulate::Debugger;
using Emulate::Time;

namespace
{
// main, an 8080, counts in A, stores the count in shared RAM, writes it to the
// PSG, and every 16th pass raises sub's interrupt:
//
//   0000  INR A          3C          <- loop
//   0001  STA 8000h      32 00 80
//   0004  OUT 01h        D3 01       PSG
//   0006  MOV C,A        4F
//   0007  ANI 0Fh        E6 0F
//   0009  MOV A,C        79
//   000A  JNZ 0000h      C2 00 00
//   000D  OUT 02h        D3 02       raise sub's interrupt
//   000F  JMP 0000h      C3 00 00
//
// sub, a Z80, counts in DE; its handler adds main's count to a total kept in
// shared RAM, writes the total to the PSG, clears its interrupt and stores
// DE, which shows exactly where the interrupt came in:
//
//   0000  IM 1           ED 56
//   0002  EI             FB
//   0003  INC DE         13          <- loop
//   0004  JP 0003h       C3 03 00
//   0038  LD A,(8000h)   3A 00 80    <- handler
//   003B  LD HL,9000h    21 00 90
//   003E  ADD A,(HL)     86
//   003F  LD (HL),A      77
//   0040  OUT (01h),A    D3 01       PSG
//   0042  OUT (00h),A    D3 00       clear the interrupt
//   0044  LD (9002h),DE  ED 53 02 90
//   0048  EI             FB
//   0049  RET            C9
//
// sub runs after main in each slice, so a stop in sub's loop lands in a slice
// main has already raised the interrupt in, before the time it raised it.
class DuoMachine : public Emulate::Machine
{
public:
    static constexpr std::uint32_t raise = 0x000D;
    static constexpr std::uint32_t subLoop = 0x0003;
    static constexpr std::uint32_t handler = 0x0038;

    DuoMachine()
        : Machine(makeInfo())
    {
        load(mainRam,
             0x0000,
             {0x3C, 0x32, 0x00, 0x80, 0xD3, 0x01, 0x4F, 0xE6, 0x0F,
              0x79, 0xC2, 0x00, 0x00, 0xD3, 0x02, 0xC3, 0x00, 0x00});

        load(subRam, 0x0000, {0xED, 0x56, 0xFB, 0x13, 0xC3, 0x03, 0x00});
        load(subRam,
             handler,
             {0x3A, 0x00, 0x80, 0x21, 0x00, 0x90, 0x86, 0x77, 0xD3, 0x01,
              0xD3, 0x00, 0xED, 0x53, 0x02, 0x90, 0xFB, 0xC9});

        mainSpace.mapRam({0x0000, 0x7FFF}, mainRam.getBytes());
        mainSpace.mapRam({0x8000, 0xFFFF}, shared.getBytes());
        subSpace.mapRam({0x0000, 0x7FFF}, subRam.getBytes());
        subSpace.mapRam({0x8000, 0xFFFF}, shared.getBytes());

        mainIo.mapWrite({0x01, 0x01}, [this](std::uint32_t, std::uint8_t value)
                        { psg.write(value); });
        mainIo.mapWrite({0x02, 0x02}, [this](std::uint32_t, std::uint8_t)
                        { subInterrupt.raise(); });
        subIo.mapWrite({0x01, 0x01}, [this](std::uint32_t, std::uint8_t value)
                       { psg.write(value); });
        subIo.mapWrite({0x00, 0x00}, [this](std::uint32_t, std::uint8_t)
                       { subInterrupt.clear(); });

        addProcessor(main);
        addProcessor(sub);
        addDevice(mainRam);
        addDevice(subRam);
        addDevice(shared);
        addSound(psg);

        // Slices short enough that where they fall shows in the results.
        getScheduler().setQuantum(Time::fromMicroseconds(20));
    }

    Emulate::Ram mainRam {"mainRam", 0x8000};
    Emulate::Ram subRam {"subRam", 0x8000};
    Emulate::Ram shared {"shared", 0x8000};
    AddressSpace mainSpace {"mainProgram", 16};
    AddressSpace mainIo {"mainIo", 8};
    AddressSpace subSpace {"subProgram", 16};
    AddressSpace subIo {"subIo", 8};
    Emulate::I8080Processor main {
        "main", Clock::fromHz(2'000'000), mainSpace, mainIo};
    Emulate::Z80Processor sub {"sub", Clock::fromHz(3'000'000), subSpace, subIo};
    Emulate::InterruptLine subInterrupt {
        getScheduler(), sub, Emulate::Z80Processor::interruptLine};
    Emulate::SN76489 psg {
        "psg", getScheduler(), Clock::fromHz(4'000'000), sampleRate};

protected:
    // The counts and the total, so the picture shows them too.
    void renderPicture(Emulate::Picture& picture) override
    {
        auto pixels = picture.getPixels();

        for (auto i = 0; i < pixels.size(); ++i)
            pixels[i] = shared[(i % 2) * 0x1000 + i / 2];
    }

private:
    static constexpr int sampleRate = 48000;

    static void load(Emulate::Ram& ram,
                     int address,
                     std::initializer_list<std::uint8_t> bytes)
    {
        for (auto byte: bytes)
            ram[address++] = byte;
    }

    static Emulate::MachineInfo makeInfo()
    {
        auto info = Emulate::MachineInfo {};
        info.name = "duo";
        info.width = 4;
        info.height = 4;
        info.sampleRate = sampleRate;
        return info;
    }
};

bool hasSound(const Emulate::Frame& frame)
{
    for (auto sample: frame.audio.samples)
        if (sample != 0)
            return true;

    return false;
}

auto tBreaksMoveNothing = test("BreakDeterminism/breaksAndStepsChangeNoResult") = []
{
    auto plain = DuoMachine {};
    auto watched = DuoMachine {};
    auto debugger = Debugger {watched};

    // main stops before raising the interrupt, sub on every pass of its loop
    // and at its handler's start; some stops are stepped on before carrying on.
    debugger.addBreakpoint(watched.main, DuoMachine::raise);
    debugger.addBreakpoint(watched.sub, DuoMachine::subLoop);
    debugger.addBreakpoint(watched.sub, DuoMachine::handler);

    auto stops = 0;
    auto steps = 0;
    auto audioMatches = true;
    auto pictureMatches = true;

    for (auto frame = 0; frame < 4; ++frame)
    {
        plain.runFrame();

        while (!debugger.runFrame())
        {
            ++stops;

            if (stops % 7 == 0)
            {
                debugger.step(*debugger.getStoppedProcessor());
                ++steps;
            }
        }

        audioMatches = audioMatches
                       && plain.getFrame().audio.hash()
                              == watched.getFrame().audio.hash();
        pictureMatches = pictureMatches
                         && plain.getFrame().picture.hash()
                                == watched.getFrame().picture.hash();
    }

    check(stops > 100, eacp::Strings::format("{} stops", stops));
    check(steps > 20);
    check(hasSound(plain.getFrame()));
    check(audioMatches);
    check(pictureMatches);
    check(plain.saveState() == watched.saveState());

    // Where sub's loop was when its last interrupt came in.
    check(plain.shared[0x1002] == watched.shared[0x1002]
          && plain.shared[0x1003] == watched.shared[0x1003]);
};

auto tStopInsideSlice = test("BreakDeterminism/stopPausesTheSliceItIsIn") = []
{
    auto machine = DuoMachine {};
    auto debugger = Debugger {machine};
    auto& scheduler = machine.getScheduler();
    debugger.addBreakpoint(machine.main, DuoMachine::raise);

    check(!debugger.runFrame());
    check(scheduler.isPaused());
    check(scheduler.getCurrentTime() == machine.main.getLocalTime());
    check(scheduler.getSliceTime() <= machine.main.getLocalTime());

    debugger.clearBreakpoints();
    check(debugger.runFrame());
    check(!scheduler.isPaused());
};
} // namespace
} // namespace BreakDeterminismTests
