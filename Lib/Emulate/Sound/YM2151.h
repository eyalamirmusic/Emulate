#pragma once

#include "SoundDevice.h"
#include "StepAverager.h"
#include "../Core/Scheduler.h"

#include <array>
#include <cstdint>
#include <functional>

namespace Emulate
{
// Yamaha YM2151 (OPM) FM operator type M, with its YM3012 DAC.
//
// Eight channels of four sine operators each (M1, M2, C1, C2), connected by
// one of eight algorithms, with feedback on M1. The chip divides its input
// clock by 64 and produces one stereo sample per divided tick (3.579545 MHz
// gives 55.93 kHz); each operator is computed in the log domain, a log-sine
// lookup plus its attenuation, turned back into a linear 14-bit value by an
// exponent table.
//
//   pitch      KC (octave, note) and KF (1/64 semitone) pick a phase step,
//              raised by DT2 (0, +600, +781, +950 cents) and the LFO's PM,
//              offset by DT1 and multiplied by MUL (0 means 1/2)
//   envelope   attack, first decay to D1L, second decay, release; rates from
//              AR/D1R/D2R/RR, raised by the key code through KS; TL and the
//              LFO's AM (where AMS-EN is set) add attenuation
//   LFO        saw, square, triangle or noise, LFRQ the rate, PMD/AMD the
//              depths and each channel's PMS/AMS its sensitivity
//   noise      channel 8's C2 plays a noise square wave when NE is set
//   timers     A: 64 * (1024 - NA) / clock, B: 1024 * (256 - NB) / clock;
//              an enabled overflow sets its status flag and pulls IRQ low
//   CT1/CT2    two output pins set by register 0x1B, for the board to use
//
// Registers: 0x01 test (bit 1 holds the LFO in reset), 0x08 key on (bits 0-2
// the channel, 3-6 M1, C1, M2, C2), 0x0F NE and NFRQ, 0x10/0x11 NA (8 + 2
// bits), 0x12 NB, 0x14 CSM, flag resets, IRQ enables and timer loads, 0x18
// LFRQ, 0x19 PMD (bit 7 set) or AMD, 0x1B CT2, CT1 and the LFO waveform;
// per channel 0x20 RL, FB, CON, 0x28 KC, 0x30 KF, 0x38 PMS and AMS; per
// operator (M1 0-7, M2 8-15, C1 16-23, C2 24-31 from the base) 0x40 DT1 and
// MUL, 0x60 TL, 0x80 KS and AR, 0xA0 AMS-EN and D1R, 0xC0 DT2 and D2R, 0xE0
// D1L and RR.
//
// The outputs go to the YM3012 as floating point: a 10-bit mantissa with a
// 3-bit exponent, so a louder sum keeps fewer low bits. The left and right
// sums, each in that format, are averaged into the framework's mono output.
//
// Every write brings the sound up to the current machine time first, so a
// driver just writes.
class YM2151 : public SoundDevice
{
public:
    static constexpr int numChannels = 8;
    static constexpr int numOperators = 32;
    static constexpr int numRegisters = 256;
    static constexpr int clockDivider = 64;

    // Input clocks the busy flag stays set after a data write.
    static constexpr int busyClocks = 64;

    // The log-sine table: a quarter wave, entry i is -log2(sin((i + 1/2) /
    // 256 * pi / 2)) in 1/256ths, 12 bits. The exponent table: entry i is
    // (2^(i / 256) - 1) * 1024, 10 bits. Both rounded to nearest, as the ROMs
    // on the die.
    static const std::array<std::uint16_t, 256>& getLogSinTable();
    static const std::array<std::uint16_t, 256>& getExpTable();

    // The 20-bit phase step per sample for a key code (octave in bits 4-6,
    // note in bits 0-3), a key fraction (0-63, 1/64 semitone; DT2 and PM add
    // to it), DT1 (0-7) and MUL (0-15).
    static std::uint32_t phaseIncrement(int keyCode,
                                        int keyFraction,
                                        int detune1,
                                        int multiple);

    // The phase step before DT1 and MUL, for a key code and a fraction that
    // may run past 63 (into the next notes) or below 0.
    static std::uint32_t basePhaseIncrement(int keyCode, int keyFraction);

    // The envelope's change (0, 1, 2, 4, 8, or 1/16 of the distance to full
    // volume in attack) at an envelope tick, for a rate 0-63 and the envelope
    // counter.
    static int envelopeIncrement(int rate, std::uint32_t counter) noexcept;

    // The linear operator output (14-bit signed) for a 10-bit phase and a
    // 10-bit attenuation (0.09375 dB steps).
    static int operatorOutput(int phase, int attenuation) noexcept;

    // The YM3012 floating-point conversion of a 16-bit sum: the value with
    // the low bits its exponent drops cleared.
    static int dacOutput(int value) noexcept;

    // `clock` is the chip's input clock (e.g. 3.579545 MHz).
    YM2151(std::string_view name, Scheduler& scheduler, Clock clock, int sampleRate);

    // The bus: A0 low selects the address, high the data. Either port reads
    // the status: bit 7 busy, bit 1 timer B overflow, bit 0 timer A overflow.
    void write(int port, std::uint8_t value);
    std::uint8_t read(int port);

    void writeAddress(std::uint8_t address);
    void writeData(std::uint8_t value);
    std::uint8_t readStatus();

    // Direct register access, bypassing the address latch and busy flag.
    // The chip's registers are write-only; this reads the last value written.
    void writeRegister(int index, std::uint8_t value);
    std::uint8_t getRegister(int index) const noexcept { return registers[index & 0xFF]; }

    // The IRQ output, active while a timer flag is set: called on every
    // change, so a board wires it straight to its CPU's interrupt line.
    std::function<void(bool asserted)> irqChanged = [](bool) {};
    bool isIrqAsserted() const noexcept { return irq; }

    // The CT1/CT2 output pins (register 0x1B bits 6 and 7), called on every
    // change. Boards use them as a bank select or a reset line.
    std::function<void(bool ct1, bool ct2)> controlPinsChanged = [](bool, bool) {};
    bool getCT1() const noexcept { return (registers[0x1B] & 0x40) != 0; }
    bool getCT2() const noexcept { return (registers[0x1B] & 0x80) != 0; }

    // Advances the chip by one sample (clock / 64) and returns the mono
    // level. render() uses it; tests call it to compare sample by sample.
    int step();

    // The last sample's left and right outputs, after the DAC.
    int getLeft() const noexcept { return lastLeft; }
    int getRight() const noexcept { return lastRight; }

    // An operator's envelope attenuation (0 loudest, 1023 silent), by slot
    // (M1 0-7, M2 8-15, C1 16-23, C2 24-31).
    int getEnvelopeLevel(int slot) const noexcept { return operators[slot].level; }

    // The noise LFSR (17 bits) and the LFO's 8-bit phase.
    std::uint32_t getNoiseShift() const noexcept { return noiseShift; }
    int getLfoPhase() const noexcept { return lfoPhase; }

    // The chip's sample index: samples produced since reset.
    std::int64_t getSampleCount() const noexcept { return sampleCount; }

    void reset() override;
    void reflect(Miro::Reflector& ref) override;

protected:
    void render(eacp::Span<std::int16_t> output) override;

private:
    enum EnvelopeState : std::uint8_t
    {
        attack,
        decay,
        sustain,
        release
    };

    struct Operator
    {
        std::uint32_t phase = 0;
        int level = 1023;
        std::uint8_t state = release;
        bool keyRegister = false;
        bool gate = false;
        std::uint8_t keyAge = 2;
        int output = 0;

        void reflect(Miro::Reflector& ref);
    };

    struct Channel
    {
        std::array<int, 2> feedback {};

        void reflect(Miro::Reflector& ref);
    };

    // A channel's sample: the carriers among M1/M2, and among C1/C2.
    struct ChannelOutput
    {
        int modulatorSlots = 0;
        int carrierSlots = 0;
    };

    void writeTimerControl(std::uint8_t value, std::uint8_t previous);
    void startTimerA();
    void startTimerB();
    void onTimerA();
    void onTimerB();
    void setFlag(int bit);
    void updateIrq();

    std::int64_t nextSampleIndex() const noexcept;
    struct LfoOutput
    {
        int am = 0;
        int pm = 0;

        MIRO_REFLECT(am, pm)
    };

    // The LFO steps (0, 1 or 2) at the end of an 8-sample block, for LFRQ.
    int lfoSteps(std::int64_t block, int lfoRate) noexcept;

    void stepLfo() noexcept;
    LfoOutput lfoWaveform() const noexcept;
    void stepNoise() noexcept;
    void stepEnvelopes() noexcept;
    void stepEnvelope(int slot) noexcept;
    void updateGates() noexcept;
    int keyCode(int channel) const noexcept;
    int computeOperator(int slot, int modulation) noexcept;
    ChannelOutput computeChannel(int channel) noexcept;
    int envelopeRate(int slot) const noexcept;
    int attenuation(int slot) const noexcept;

    Scheduler& machineScheduler;
    Clock clock;
    Clock sampleClock;
    StepAverager averager;

    Timer timerA;
    Timer timerB;

    std::array<std::uint8_t, numRegisters> registers {};
    int amDepth = 0;
    int pmDepth = 0;
    std::uint8_t addressLatch = 0;
    Time busyUntil;

    std::array<Operator, numOperators> operators {};
    std::array<Channel, numChannels> channels {};

    std::int64_t sampleCount = 0;
    std::uint32_t envelopeCounter = 0;
    int envelopeDivider = 0;

    int lfoPhase = 0;
    // The 8-sample block of the last LFRQ write, which restarts the LFO's
    // clock divider.
    std::int64_t lfoRateBlock = 0;
    int lfoNoise = 0;
    int amValue = 0;
    int pmValue = 0;

    // Samples from the latch until the operators use the AM and PM values.
    // PM reaches the slots from pmLateSlot on a sample sooner than the rest.
    static constexpr int amDelay = 2;
    static constexpr int pmDelay = 7;
    static constexpr int pmLateSlot = 23;
    std::array<LfoOutput, pmDelay> lfoHistory {};
    int pmValueLateSlots = 0;
    LfoOutput lfoLatched;

    std::uint32_t noiseShift = 1;
    int noiseCounter = 0;
    bool noiseBit = false;

    bool csmKeyOn = false;
    std::int64_t timerAPeriod = 0;
    std::int64_t timerBPeriod = 0;
    std::uint8_t status = 0;
    bool irq = false;

    int leftCarry = 0;
    int rightCarry = 0;
    int lastLeft = 0;
    int lastRight = 0;
};

} // namespace Emulate
