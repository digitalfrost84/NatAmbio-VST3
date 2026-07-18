#pragma once

#include <algorithm>
#include <cmath>

namespace natambio::ui
{
struct RadarPoint
{
    float x = 0.0f;
    float y = 0.0f;
};

struct XtcRadarGeometry
{
    RadarPoint listener;
    RadarPoint leftSource;
    RadarPoint rightSource;
    float radius = 0.0f;
    float azimuthDegrees = 0.0f;
};

struct StereoFieldState
{
    float balance = 0.0f; // -1 left, +1 right
    float spread = 0.0f;  // 0 mono, 1 anti-phase
};

/**
 * Maps measured output level to the PCA field's radial extent.
 *
 * Ordinary reach follows short-term RMS on a fixed -48..-6 dBFS scale. A
 * separate, bounded extension is available only when the signal is both near
 * full scale and has appreciable crest factor. This keeps normal programme
 * material inside the source ring while allowing real transients to cross it.
 */
inline float makeRadialEnergyExtent(float rmsLeft, float rmsRight,
                                    float peakLeft, float peakRight) noexcept
{
    const auto positiveFinite = [] (float value) noexcept {
        return std::isfinite(value) ? std::max(0.0f, value) : 0.0f;
    };
    rmsLeft = positiveFinite(rmsLeft);
    rmsRight = positiveFinite(rmsRight);
    peakLeft = positiveFinite(peakLeft);
    peakRight = positiveFinite(peakRight);

    const double rms = std::sqrt(0.5 * (static_cast<double>(rmsLeft) * rmsLeft
                                      + static_cast<double>(rmsRight) * rmsRight));
    const double peak = std::max(static_cast<double>(peakLeft),
                                 static_cast<double>(peakRight));
    if (rms <= 1.0e-9 && peak <= 1.0e-9)
        return 0.0f;

    const double rmsDb = 20.0 * std::log10(std::max(rms, 1.0e-9));
    const double peakDb = 20.0 * std::log10(std::max(peak, 1.0e-9));
    double level = std::clamp((rmsDb + 48.0) / 42.0, 0.0, 1.0);
    level = level * level * (3.0 - 2.0 * level);
    const double steadyExtent = 0.26 + 0.44 * level;

    const double crestDb = peakDb - rmsDb;
    const double peakNearFullScale = std::clamp((peakDb + 6.0) / 6.0, 0.0, 1.0);
    const double transientCrest = std::clamp((crestDb - 6.0) / 10.0, 0.0, 1.0);
    const double transientExtension = 0.24 * peakNearFullScale * transientCrest;
    return static_cast<float>(std::clamp(steadyExtent + transientExtension,
                                         0.0, 0.94));
}

/**
 * Level-invariant inferred depth from the NAE PCA decomposition.
 *
 * sqrt(lambda2/lambda1) is the ambient/secondary-to-main amplitude ratio. It
 * is not physical distance, so the calibrated range stays inside the source
 * ring and is presented only as a direct-to-diffuse comparison mode.
 */
inline float makeDiffuseDepthExtent(float eigenvaluePrimary,
                                    float eigenvalueSecondary) noexcept
{
    eigenvaluePrimary = std::isfinite(eigenvaluePrimary)
        ? std::max(0.0f, eigenvaluePrimary) : 0.0f;
    eigenvalueSecondary = std::isfinite(eigenvalueSecondary)
        ? std::max(0.0f, eigenvalueSecondary) : 0.0f;
    if (eigenvaluePrimary <= 1.0e-20f)
        return 0.0f;

    const float amplitudeRatio = std::sqrt(std::clamp(
        eigenvalueSecondary / eigenvaluePrimary, 0.0f, 1.0f));
    return 0.34f + 0.46f * amplitudeRatio;
}

/**
 * Derives level-invariant stereo geometry from channel energy and correlation.
 * Multiplying both channels by any finite positive gain leaves this state
 * unchanged; absolute level belongs only to visibility and metering.
 */
inline StereoFieldState makeStereoFieldState(float rmsLeft,
                                             float rmsRight,
                                             float correlation) noexcept
{
    rmsLeft = std::isfinite(rmsLeft) ? std::max(0.0f, rmsLeft) : 0.0f;
    rmsRight = std::isfinite(rmsRight) ? std::max(0.0f, rmsRight) : 0.0f;
    correlation = std::clamp(std::isfinite(correlation) ? correlation : 0.0f,
                             -1.0f, 1.0f);

    const double leftPower = static_cast<double>(rmsLeft) * rmsLeft;
    const double rightPower = static_cast<double>(rmsRight) * rmsRight;
    const double totalPower = leftPower + rightPower;
    if (! std::isfinite(totalPower) || totalPower <= 1.0e-20)
        return {};

    const double balance = (rightPower - leftPower) / totalPower;
    const double normalizedCross = 2.0 * correlation
        * static_cast<double>(rmsLeft) * rmsRight / totalPower;
    return {
        static_cast<float>(std::clamp(balance, -1.0, 1.0)),
        static_cast<float>(std::clamp(0.5 * (1.0 - normalizedCross), 0.0, 1.0))
    };
}

/**
 * Computes the symmetric XTC source bearings used by the Radar UI.
 *
 * NatAmbio's azimuth is a source bearing, not a movable listener position.
 * Keeping this geometry independent of JUCE makes the visual contract easy to
 * test on every platform without relying on renderer-specific pixels.
 */
inline XtcRadarGeometry makeXtcRadarGeometry(float width,
                                             float height,
                                             float azimuthDegrees) noexcept
{
    const auto finiteOr = [] (float value, float fallback) noexcept {
        return std::isfinite(value) ? value : fallback;
    };

    width = std::max(1.0f, finiteOr(width, 1.0f));
    height = std::max(1.0f, finiteOr(height, 1.0f));
    azimuthDegrees = std::clamp(finiteOr(azimuthDegrees, 20.0f), 0.0f, 80.0f);

    constexpr float pi = 3.14159265358979323846f;
    const float radians = azimuthDegrees * pi / 180.0f;
    const float radius = 0.42f * std::min(width, height);
    const float sourceDistance = radius * 0.88f;
    const RadarPoint listener { width * 0.5f, height * 0.53f };
    const float lateral = std::sin(radians) * sourceDistance;
    const float forward = std::cos(radians) * sourceDistance;

    return {
        listener,
        { listener.x - lateral, listener.y - forward },
        { listener.x + lateral, listener.y - forward },
        radius,
        azimuthDegrees
    };
}
} // namespace natambio::ui
