#pragma once

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace natambio::metering
{
class LiveStereoSpectrum final
{
public:
    static constexpr int bandCount = 32;

    static float combineDisplayLevels(float midLevel, float sideLevel) noexcept
    {
        const auto decode = [] (float level) noexcept {
            level = std::clamp(std::isfinite(level) ? level : 0.0f, 0.0f, 1.0f);
            if (level <= 0.0f)
                return 0.0f;
            const float db = displayFloorDb + level * -displayFloorDb;
            return std::pow(10.0f, db / 20.0f);
        };
        const float midAmplitude = decode(midLevel);
        const float sideAmplitude = decode(sideLevel);
        const float amplitude = std::sqrt(midAmplitude * midAmplitude
                                        + sideAmplitude * sideAmplitude);
        if (amplitude <= 0.0f)
            return 0.0f;
        const float db = 20.0f * std::log10(amplitude);
        return std::clamp((db - displayFloorDb) / -displayFloorDb, 0.0f, 1.0f);
    }

    struct Snapshot final
    {
        std::array<float, bandCount> mid {};
        std::array<float, bandCount> side {};
        std::uint64_t generation = 0;
    };

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = std::isfinite(newSampleRate) && newSampleRate > 0.0
            ? newSampleRate : 48000.0;
        for (int i = 0; i < fftSize; ++i)
        {
            const double phase = static_cast<double>(i) / static_cast<double>(fftSize - 1);
            window[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(twoPi * phase));
        }
        const double upperHz = std::min(20000.0, sampleRate * 0.475);
        const double lowerHz = std::min(30.0, upperHz * 0.5);
        for (int band = 0; band < bandCount; ++band)
        {
            const double lo = lowerHz * std::pow(upperHz / lowerHz,
                static_cast<double>(band) / static_cast<double>(bandCount));
            const double hi = lowerHz * std::pow(upperHz / lowerHz,
                static_cast<double>(band + 1) / static_cast<double>(bandCount));
            firstBins[static_cast<size_t>(band)] = std::clamp(
                static_cast<int>(std::floor(lo * fftSize / sampleRate)), 1, fftSize / 2);
            lastBins[static_cast<size_t>(band)] = std::clamp(
                static_cast<int>(std::ceil(hi * fftSize / sampleRate)),
                firstBins[static_cast<size_t>(band)] + 1, fftSize / 2 + 1);
        }
        reset();
    }

    void reset() noexcept
    {
        ringMid.fill(0.0f);
        ringSide.fill(0.0f);
        fftMid.fill(0.0f);
        fftSide.fill(0.0f);
        current = {};
        writePosition = 0;
        samplesSinceTransform = 0;
        samplesReceived = 0;
    }

    Snapshot process(const float* left, const float* right, int numSamples) noexcept
    {
        for (int i = 0; i < std::max(0, numSamples); ++i)
        {
            const float l = sanitize(left != nullptr ? left[i] : 0.0f);
            const float r = sanitize(right != nullptr ? right[i] : 0.0f);
            ringMid[static_cast<size_t>(writePosition)] = 0.5f * (l + r);
            ringSide[static_cast<size_t>(writePosition)] = 0.5f * (l - r);
            writePosition = (writePosition + 1) & (fftSize - 1);
            ++samplesReceived;
            if (++samplesSinceTransform >= hopSize)
            {
                samplesSinceTransform = 0;
                if (samplesReceived >= fftSize)
                    updateSpectrum();
            }
        }
        return current;
    }

    Snapshot currentSnapshot() const noexcept { return current; }

private:
    static constexpr int fftOrder = 11;
    static constexpr int fftSize = 1 << fftOrder;
    static constexpr int hopSize = fftSize / 2;
    static constexpr double twoPi = 6.283185307179586476925286766559;
    static constexpr float displayFloorDb = -72.0f;

    static float sanitize(float value) noexcept
    {
        if (!std::isfinite(value))
            return 0.0f;
        return std::clamp(value, -16.0f, 16.0f);
    }

    void updateSpectrum() noexcept
    {
        fftMid.fill(0.0f);
        fftSide.fill(0.0f);
        for (int i = 0; i < fftSize; ++i)
        {
            const int source = (writePosition + i) & (fftSize - 1);
            const float w = window[static_cast<size_t>(i)];
            fftMid[static_cast<size_t>(i)] = ringMid[static_cast<size_t>(source)] * w;
            fftSide[static_cast<size_t>(i)] = ringSide[static_cast<size_t>(source)] * w;
        }

        fft.performRealOnlyForwardTransform(fftMid.data(), true);
        fft.performRealOnlyForwardTransform(fftSide.data(), true);

        for (int band = 0; band < bandCount; ++band)
        {
            const int firstBin = firstBins[static_cast<size_t>(band)];
            const int lastBin = lastBins[static_cast<size_t>(band)];

            const float midLevel = bandLevel(fftMid, firstBin, lastBin, displayFloorDb);
            const float sideLevel = bandLevel(fftSide, firstBin, lastBin, displayFloorDb);
            smoothBand(current.mid[static_cast<size_t>(band)], midLevel);
            smoothBand(current.side[static_cast<size_t>(band)], sideLevel);
        }
        ++current.generation;
    }

    static float bandLevel(const std::array<float, fftSize * 2>& data,
                           int firstBin, int lastBin, float floorDb) noexcept
    {
        double sum = 0.0;
        for (int bin = firstBin; bin < lastBin; ++bin)
        {
            const double real = data[static_cast<size_t>(2 * bin)];
            const double imag = data[static_cast<size_t>(2 * bin + 1)];
            sum += real * real + imag * imag;
        }
        const double rmsMagnitude = std::sqrt(sum / std::max(1, lastBin - firstBin));
        const double amplitude = rmsMagnitude * (4.0 / static_cast<double>(fftSize));
        const float db = static_cast<float>(20.0 * std::log10(std::max(amplitude, 1.0e-12)));
        return std::clamp((db - floorDb) / -floorDb, 0.0f, 1.0f);
    }

    static void smoothBand(float& currentValue, float target) noexcept
    {
        const float coefficient = target > currentValue ? 0.58f : 0.14f;
        currentValue += coefficient * (target - currentValue);
        if (currentValue < 1.0e-5f)
            currentValue = 0.0f;
    }

    juce::dsp::FFT fft { fftOrder };
    std::array<float, fftSize> ringMid {};
    std::array<float, fftSize> ringSide {};
    std::array<float, fftSize> window {};
    std::array<float, fftSize * 2> fftMid {};
    std::array<float, fftSize * 2> fftSide {};
    std::array<int, bandCount> firstBins {};
    std::array<int, bandCount> lastBins {};
    Snapshot current {};
    double sampleRate = 48000.0;
    int writePosition = 0;
    int samplesSinceTransform = 0;
    std::uint64_t samplesReceived = 0;
};
} // namespace natambio::metering
