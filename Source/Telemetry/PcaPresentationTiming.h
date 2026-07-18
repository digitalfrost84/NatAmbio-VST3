#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace natambio::telemetry
{
/** Return the output-sample position at which a PCA window centre is heard. */
inline std::uint64_t pcaPresentationSample(std::uint64_t analysisSampleCount,
                                           int algorithmLatencySamples,
                                           int analysisWindowSamples) noexcept
{
    const auto latency = static_cast<std::uint64_t>(
        std::max(0, algorithmLatencySamples));
    const auto centreAge = static_cast<std::uint64_t>(
        std::max(0, analysisWindowSamples) / 2);
    const auto lookAhead = latency > centreAge ? latency - centreAge : 0u;
    const auto maximum = std::numeric_limits<std::uint64_t>::max();
    return analysisSampleCount > maximum - lookAhead
        ? maximum : analysisSampleCount + lookAhead;
}

inline bool pcaPresentationIsDue(std::uint64_t renderedSampleCount,
                                 std::uint64_t presentationSampleCount) noexcept
{
    return presentationSampleCount != 0
        && renderedSampleCount >= presentationSampleCount;
}

/** Per-frame coefficient for a visual response that reaches 99% at the set time. */
inline float visualBallisticsCoefficient(float responseMs,
                                         float refreshHz) noexcept
{
    if (! std::isfinite(responseMs) || responseMs <= 0.0f
        || ! std::isfinite(refreshHz) || refreshHz <= 0.0f)
        return 1.0f;

    const float coefficient = 1.0f - std::exp(
        -std::log(100.0f) * 1000.0f / (responseMs * refreshHz));
    return std::clamp(coefficient, 0.0f, 1.0f);
}
} // namespace natambio::telemetry
