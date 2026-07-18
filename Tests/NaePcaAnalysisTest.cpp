#include "DSP/NatAmbio/NaeProcessor.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

namespace
{
constexpr int kBlockSize = 256;

NaeProcessor::PcaAnalysis analyze(float rightPolarity, float gain = 0.25f,
                                  bool rightSilent = false)
{
    NaeProcessor processor(48000, kBlockSize);
    NaeStereoConfig config;
    config.steps_length = kBlockSize;
    std::vector<float> left(kBlockSize), right(kBlockSize), outLeft(kBlockSize), outRight(kBlockSize);
    for (int i = 0; i < kBlockSize; ++i)
    {
        const float value = gain * std::sin(2.0f * 3.14159265358979323846f
                                           * 7.0f * static_cast<float>(i)
                                           / static_cast<float>(kBlockSize));
        left[static_cast<size_t>(i)] = value;
        right[static_cast<size_t>(i)] = rightSilent ? 0.0f : value * rightPolarity;
    }
    processor.process(left.data(), right.data(), outLeft.data(), outRight.data(),
                      kBlockSize, config);
    return processor.getPcaAnalysis();
}

bool near(double a, double b, double epsilon = 1.0e-6)
{
    return std::abs(a - b) <= epsilon;
}
}

int main()
{
    const auto mono = analyze(1.0f);
    const auto inverted = analyze(-1.0f);
    const auto leftOnly = analyze(0.0f, 0.25f, true);
    if (!mono.valid || !inverted.valid || !leftOnly.valid)
    {
        std::cerr << "NAE did not publish a valid PCA analysis\n";
        return 1;
    }
    if (std::abs(mono.principalMid) < 0.999 || std::abs(mono.principalSide) > 1.0e-6
        || mono.eigenvalueSecondary > mono.eigenvaluePrimary * 1.0e-10)
    {
        std::cerr << "Mono PCA endpoint is not the mid axis\n";
        return 1;
    }
    if (std::abs(inverted.principalSide) < 0.999 || std::abs(inverted.principalMid) > 1.0e-6
        || inverted.eigenvalueSecondary > inverted.eigenvaluePrimary * 1.0e-10)
    {
        std::cerr << "Inverted PCA endpoint is not the side axis\n";
        return 1;
    }
    if (std::abs(std::abs(leftOnly.principalMid) - std::sqrt(0.5)) > 1.0e-5
        || std::abs(std::abs(leftOnly.principalSide) - std::sqrt(0.5)) > 1.0e-5)
    {
        std::cerr << "Single-channel PCA endpoint is not 45 degrees\n";
        return 1;
    }

    const auto quiet = analyze(0.35f, 0.0025f);
    const auto normal = analyze(0.35f, 0.25f);
    const double quietRatio = quiet.eigenvalueSecondary / quiet.eigenvaluePrimary;
    const double normalRatio = normal.eigenvalueSecondary / normal.eigenvaluePrimary;
    if (!near(std::abs(quiet.principalMid), std::abs(normal.principalMid), 1.0e-5)
        || !near(std::abs(quiet.principalSide), std::abs(normal.principalSide), 1.0e-5)
        || !near(quietRatio, normalRatio, 1.0e-5))
    {
        std::cerr << "PCA display geometry changes with common signal gain\n";
        return 1;
    }

    NaeProcessor resetProbe(48000, kBlockSize);
    resetProbe.reset();
    if (resetProbe.getPcaAnalysis().valid)
    {
        std::cerr << "Reset did not invalidate PCA analysis\n";
        return 1;
    }
    return 0;
}
