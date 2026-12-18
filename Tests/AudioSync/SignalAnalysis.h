#pragma once

// Measurement helpers the AudioSync suites share: sine generation, a least-squares
// sine fit (so a residual says both "right frequency" and "clean"), and RMS.

#include <MakeASound/Common/Common.h>
#include <MakeASound/Common/Math.h>

#include <algorithm>
#include <cmath>

namespace AudioSyncTestSignals
{
using MakeASound::Span;
using MakeASound::Vector;

inline double sineAt(double frequency, double sampleRate, std::int64_t index)
{
    auto cycles = frequency * static_cast<double>(index) / sampleRate;
    return std::sin(MakeASound::Math::twoPi<double> * (cycles - std::floor(cycles)));
}

struct SineFit
{
    double amplitude = 0.0;
    double offset = 0.0;
    double residualRms = 0.0;

    // The residual (everything that is not the fitted sine: noise, distortion,
    // aliases, clicks, a wrong frequency) relative to the sine, in dB.
    double residualDb() const
    {
        auto ratio = residualRms / std::max(1e-30, amplitude / std::sqrt(2.0));
        return 20.0 * std::log10(std::max(1e-30, ratio));
    }
};

// Fits a cos(wn) + b sin(wn) + c to `samples` by least squares, for w in
// radians per sample.
inline SineFit fitSine(Span<const float> samples, double omega)
{
    double m[3][3] = {};
    double v[3] = {};

    for (auto n = 0; n < samples.size(); ++n)
    {
        double basis[3] = {std::cos(omega * n), std::sin(omega * n), 1.0};

        for (auto i = 0; i < 3; ++i)
        {
            v[i] += basis[i] * samples[n];

            for (auto j = 0; j < 3; ++j)
                m[i][j] += basis[i] * basis[j];
        }
    }

    auto det3 = [](double a[3][3])
    {
        return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1])
               - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
               + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    };

    auto det = det3(m);
    double solution[3] = {};

    for (auto column = 0; column < 3; ++column)
    {
        double replaced[3][3];

        for (auto i = 0; i < 3; ++i)
            for (auto j = 0; j < 3; ++j)
                replaced[i][j] = j == column ? v[i] : m[i][j];

        solution[column] = det3(replaced) / det;
    }

    auto fit = SineFit {};
    fit.amplitude = std::hypot(solution[0], solution[1]);
    fit.offset = solution[2];

    auto sum = 0.0;

    for (auto n = 0; n < samples.size(); ++n)
    {
        auto model = solution[0] * std::cos(omega * n)
                     + solution[1] * std::sin(omega * n) + solution[2];
        auto error = samples[n] - model;
        sum += error * error;
    }

    fit.residualRms = std::sqrt(sum / std::max(1, samples.size()));
    return fit;
}

inline double rms(Span<const float> samples)
{
    auto sum = 0.0;

    for (auto sample: samples)
        sum += static_cast<double>(sample) * sample;

    return std::sqrt(sum / std::max(1, samples.size()));
}

// The largest |second difference| over `samples`. A sine of amplitude A at w
// radians per sample never exceeds A w^2; a click does, by orders of magnitude.
inline double maxSecondDifference(Span<const float> samples)
{
    auto largest = 0.0;

    for (auto n = 2; n < samples.size(); ++n)
    {
        auto d2 =
            static_cast<double>(samples[n]) - 2.0 * samples[n - 1] + samples[n - 2];
        largest = std::max(largest, std::abs(d2));
    }

    return largest;
}

} // namespace AudioSyncTestSignals
