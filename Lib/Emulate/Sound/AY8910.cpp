#include "AY8910.h"

namespace Emulate
{
namespace
{
constexpr int mixerRegister = 7;
constexpr int firstAmplitudeRegister = 8;
constexpr int envelopeShapeRegister = 13;
constexpr int portARegister = 14;

constexpr std::uint8_t shapeContinue = 0x08;
constexpr std::uint8_t shapeAttack = 0x04;
constexpr std::uint8_t shapeAlternate = 0x02;
constexpr std::uint8_t shapeHold = 0x01;
} // namespace

AY8910::AY8910(std::string_view name,
               Scheduler& scheduler,
               Clock clock,
               int sampleRate,
               Options optionsToUse)
    : SoundDevice(name, scheduler, sampleRate)
    , options(optionsToUse)
    , averager(Clock::fromHz(clock.hz, clock.divider * clockDivider), sampleRate)
{
    reset();
}

void AY8910::reset()
{
    registers.fill(0);
    addressLatch = 0;
    selected = true;
    toneCounters.fill(0);
    toneOutputs.fill(false);
    halfTick = false;
    noiseCounter = 0;
    noiseShift = 1;
    envelopeCounter = 0;
    restartEnvelope();
    averager.reset();
}

void AY8910::writeAddress(std::uint8_t address)
{
    selected = (address >> 4) == options.chipAddress;
    addressLatch = static_cast<std::uint8_t>(address & 0x0F);
}

void AY8910::writeData(std::uint8_t value)
{
    if (selected)
        writeRegister(addressLatch, value);
}

std::uint8_t AY8910::readData()
{
    return selected ? readRegister(addressLatch) : std::uint8_t {0xFF};
}

std::uint8_t AY8910::busAccess(bool bdir, bool bc1, std::uint8_t data)
{
    if (bdir && bc1)
        writeAddress(data);
    else if (bdir)
        writeData(data);
    else if (bc1)
        return readData();

    return 0xFF;
}

void AY8910::writeRegister(int index, std::uint8_t value)
{
    index &= numRegisters - 1;
    value &= registerMasks[index];

    if (index < portARegister)
        update();

    auto previous = registers[index];
    registers[index] = value;

    if (index == envelopeShapeRegister)
        restartEnvelope();

    if (index == mixerRegister)
    {
        // A port switched from input to output drives its latch at once.
        for (auto port = 0; port < 2; ++port)
            if ((value & ~previous) & (0x40 << port))
                pushPort(port);
    }

    if (index >= portARegister && isOutput(index - portARegister))
        pushPort(index - portARegister);
}

std::uint8_t AY8910::readRegister(int index)
{
    index &= numRegisters - 1;

    if (index >= portARegister)
    {
        auto port = index - portARegister;

        if (port < options.numPorts && !isOutput(port))
            return port == 0 ? readPortA() : readPortB();
    }

    return registers[index];
}

bool AY8910::isOutput(int port) const noexcept
{
    return (registers[mixerRegister] & (0x40 << port)) != 0;
}

void AY8910::pushPort(int port)
{
    if (port >= options.numPorts)
        return;

    auto value = registers[portARegister + port];

    if (port == 0)
        writePortA(value);
    else
        writePortB(value);
}

void AY8910::restartEnvelope() noexcept
{
    envelopeCounter = 0;
    envelopeStep = 0;
    envelopeHolding = false;
    envelopeRising = (registers[envelopeShapeRegister] & shapeAttack) != 0;

    auto top = options.fineEnvelope ? 31 : 15;
    envelopeLevel = envelopeRising ? 0 : top;
}

void AY8910::stepEnvelope() noexcept
{
    auto period = registers[11] | (registers[12] << 8);

    if (++envelopeCounter < (period == 0 ? 1 : period))
        return;

    envelopeCounter = 0;

    if (envelopeHolding)
        return;

    auto top = options.fineEnvelope ? 31 : 15;

    if (++envelopeStep <= top)
    {
        envelopeLevel = envelopeRising ? envelopeStep : top - envelopeStep;
        return;
    }

    // The end of a ramp: what happens next is the shape's.
    auto shape = registers[envelopeShapeRegister];

    if ((shape & shapeContinue) == 0)
    {
        envelopeHolding = true;
        envelopeLevel = 0;
    }
    else if ((shape & shapeHold) != 0)
    {
        envelopeHolding = true;
        auto endsHigh = envelopeRising != ((shape & shapeAlternate) != 0);
        envelopeLevel = endsHigh ? top : 0;
    }
    else
    {
        if ((shape & shapeAlternate) != 0)
            envelopeRising = !envelopeRising;

        envelopeStep = 0;
        envelopeLevel = envelopeRising ? 0 : top;
    }
}

void AY8910::stepNoise() noexcept
{
    auto period = static_cast<int>(registers[6]);

    if (++noiseCounter < (period == 0 ? 1 : period))
        return;

    noiseCounter = 0;

    // x^17 + x^14 + 1: bit 0 xor bit 3 feeds bit 16.
    auto feedback = (noiseShift ^ (noiseShift >> 3)) & 1u;
    noiseShift = (noiseShift >> 1) | (feedback << 16);
}

int AY8910::channelVolume(int channel) const noexcept
{
    auto amplitude = registers[firstAmplitudeRegister + channel];

    if ((amplitude & 0x10) != 0)
        return options.fineEnvelope ? fineVolumes[envelopeLevel]
                                    : volumes[envelopeLevel];

    auto level = amplitude & 0x0F;

    if (options.fineEnvelope)
        return level == 0 ? 0 : fineVolumes[level * 2 + 1];

    return volumes[level];
}

int AY8910::step()
{
    for (auto channel = 0; channel < numChannels; ++channel)
    {
        auto period = registers[channel * 2] | (registers[channel * 2 + 1] << 8);
        auto& counter = toneCounters[channel];

        if (++counter >= (period == 0 ? 1 : period))
        {
            counter = 0;
            toneOutputs[channel] = !toneOutputs[channel];
        }
    }

    halfTick = !halfTick;

    if (halfTick)
        stepNoise();

    // The fine envelope steps twice as often, so a ramp takes the same time.
    if (halfTick || options.fineEnvelope)
        stepEnvelope();

    auto mixer = registers[mixerRegister];
    auto noise = (noiseShift & 1u) != 0;
    auto total = 0;

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        auto toneOff = (mixer & (1 << channel)) != 0;
        auto noiseOff = (mixer & (8 << channel)) != 0;

        if ((toneOutputs[channel] || toneOff) && (noise || noiseOff))
            total += channelVolume(channel);
    }

    return total;
}

void AY8910::render(eacp::Span<std::int16_t> output)
{
    averager.render(output, [this] { return step(); });
}

void AY8910::reflect(Miro::Reflector& ref)
{
    SoundDevice::reflect(ref);
    MIRO_FIELDS(ref,
                registers,
                addressLatch,
                selected,
                toneCounters,
                toneOutputs,
                halfTick,
                noiseCounter,
                noiseShift,
                envelopeCounter,
                envelopeStep,
                envelopeLevel,
                envelopeRising,
                envelopeHolding)
    ref["averager"](averager);
}

} // namespace Emulate
