#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace natambio::metering
{
struct LiveStereoSnapshot final
{
    std::uint64_t renderedSampleCount = 0;
    float rmsLeft = 0.0f;
    float rmsRight = 0.0f;
    float peakLeft = 0.0f;
    float peakRight = 0.0f;
    float correlation = 0.0f;
    bool signalPresent = false;
    bool telemetryClipped = false;
    bool sanitizedNonFinite = false;
};

/**
 * Bounded, allocation-free stereo analysis for the editor visualization.
 *
 * All covariance terms use one 75 ms per-sample coefficient, so correlation
 * remains mathematically valid and the result does not depend on host block
 * partitioning. Non-finite samples are ignored by the meter only; this class
 * never modifies the audio supplied by the processor.
 */
class LiveStereoMeter final
{
public:
    static constexpr float maximumDisplayGain() noexcept { return 16.0f; }
    static constexpr float silenceGain() noexcept { return 0.0000316227766f; } // -90 dBFS

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = std::isfinite(newSampleRate) && newSampleRate > 0.0
            ? newSampleRate : 48000.0;
        constexpr double energyTimeSeconds = 0.075;
        energyInputCoefficient = 1.0 - std::exp(-1.0 / (sampleRate * energyTimeSeconds));
        peakReleaseMultiplier = std::pow(10.0, -1.0 / sampleRate); // -20 dB/second
        reset();
    }

    void reset() noexcept
    {
        energyLeft = 0.0;
        energyRight = 0.0;
        crossEnergy = 0.0;
        peakLeft = 0.0;
        peakRight = 0.0;
        renderedSampleCount = 0;
    }

    LiveStereoSnapshot process(const float* left,
                               const float* right,
                               int numSamples) noexcept
    {
        if (numSamples <= 0)
            return snapshot(false, false);

        bool clipped = false;
        bool sanitized = false;

        for (int sample = 0; sample < numSamples; ++sample)
        {
            const double l = sanitizeSample(left != nullptr ? left[sample] : 0.0f,
                                            clipped, sanitized);
            const double r = sanitizeSample(right != nullptr ? right[sample] : 0.0f,
                                            clipped, sanitized);

            energyLeft += energyInputCoefficient * (l * l - energyLeft);
            energyRight += energyInputCoefficient * (r * r - energyRight);
            crossEnergy += energyInputCoefficient * (l * r - crossEnergy);

            peakLeft = std::max(std::abs(l), peakLeft * peakReleaseMultiplier);
            peakRight = std::max(std::abs(r), peakRight * peakReleaseMultiplier);
        }

        const auto increment = static_cast<std::uint64_t>(numSamples);
        renderedSampleCount = increment > std::numeric_limits<std::uint64_t>::max() - renderedSampleCount
            ? std::numeric_limits<std::uint64_t>::max()
            : renderedSampleCount + increment;

        flushTinyState();
        return snapshot(clipped, sanitized);
    }

    LiveStereoSnapshot currentSnapshot() const noexcept
    {
        return snapshot(false, false);
    }

private:
    static double sanitizeSample(float value,
                                 bool& clipped,
                                 bool& sanitized) noexcept
    {
        if (! std::isfinite(value))
        {
            sanitized = true;
            return 0.0;
        }

        const double sample = static_cast<double>(value);
        if (std::abs(sample) > 1.0)
            clipped = true;
        return std::clamp(sample,
                          -static_cast<double>(maximumDisplayGain()),
                          static_cast<double>(maximumDisplayGain()));
    }

    LiveStereoSnapshot snapshot(bool clipped, bool sanitized) const noexcept
    {
        LiveStereoSnapshot result;
        result.renderedSampleCount = renderedSampleCount;
        result.rmsLeft = boundedAmplitude(std::sqrt(std::max(0.0, energyLeft)));
        result.rmsRight = boundedAmplitude(std::sqrt(std::max(0.0, energyRight)));
        result.peakLeft = boundedAmplitude(peakLeft);
        result.peakRight = boundedAmplitude(peakRight);

        const double denominator = std::sqrt(std::max(0.0, energyLeft * energyRight));
        const double combinedRms = std::sqrt(std::max(0.0, 0.5 * (energyLeft + energyRight)));
        result.signalPresent = combinedRms >= static_cast<double>(silenceGain());
        if (result.signalPresent && denominator > 1.0e-20)
            result.correlation = static_cast<float>(std::clamp(crossEnergy / denominator, -1.0, 1.0));

        result.telemetryClipped = clipped;
        result.sanitizedNonFinite = sanitized;
        return result;
    }

    static float boundedAmplitude(double value) noexcept
    {
        if (! std::isfinite(value) || value <= 0.0)
            return 0.0f;
        return static_cast<float>(std::min(value,
            static_cast<double>(maximumDisplayGain())));
    }

    void flushTinyState() noexcept
    {
        constexpr double tinyEnergy = 1.0e-30;
        if (energyLeft < tinyEnergy) energyLeft = 0.0;
        if (energyRight < tinyEnergy) energyRight = 0.0;
        if (std::abs(crossEnergy) < tinyEnergy) crossEnergy = 0.0;
        if (peakLeft < 1.0e-15) peakLeft = 0.0;
        if (peakRight < 1.0e-15) peakRight = 0.0;
    }

    double sampleRate = 48000.0;
    double energyInputCoefficient = 1.0 / 3600.0;
    double peakReleaseMultiplier = 0.999952030f;
    double energyLeft = 0.0;
    double energyRight = 0.0;
    double crossEnergy = 0.0;
    double peakLeft = 0.0;
    double peakRight = 0.0;
    std::uint64_t renderedSampleCount = 0;
};
} // namespace natambio::metering
