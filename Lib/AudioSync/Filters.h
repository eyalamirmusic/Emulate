#pragma once

#include <MakeASound/Audio/Buffer.h>

namespace MakeASound::AudioSync
{

// One-pole filters with a state per channel, for cleaning up a raw stream (an
// emulated board's 1-bit speaker, a DAC with an offset) before it is played.
// prepare() allocates the state; everything else is allocation-free.

// Removes DC: y[n] = x[n] - x[n-1] + r * y[n-1], a zero at DC and a pole just
// inside it. cutoffHz is roughly the -3 dB point; 5 to 20 Hz leaves the audio
// alone. A cutoff of 0 passes everything.
class DCBlocker
{
public:
    void prepare(double sampleRate, int numChannels, double cutoffHz = 10.0);
    void reset() noexcept;

    float processSample(int channel, float input) noexcept
    {
        auto& state = states[channel];
        auto output = input - state.input + pole * state.output;
        state.input = input;
        state.output = output;
        return output;
    }

    void process(Buffer& buffer) noexcept;

    float getPole() const noexcept { return pole; }

private:
    struct State
    {
        float input = 0.0f;
        float output = 0.0f;
    };

    Vector<State> states;
    float pole = 0.0f;
};

// The RC low-pass: y[n] = y[n-1] + a * (x[n] - y[n-1]), -6 dB per octave above
// cutoffHz (matched to the analogue pole, so the cutoff holds at any rate). A
// cutoff of 0, or at or above Nyquist, passes everything.
class OnePoleLowPass
{
public:
    void prepare(double sampleRate, int numChannels, double cutoffHz);
    void reset() noexcept;

    float processSample(int channel, float input) noexcept
    {
        auto& state = states[channel];
        state += coefficient * (input - state);
        return state;
    }

    void process(Buffer& buffer) noexcept;

    float getCoefficient() const noexcept { return coefficient; }

private:
    Vector<float> states;
    float coefficient = 1.0f;
};

} // namespace MakeASound::AudioSync
