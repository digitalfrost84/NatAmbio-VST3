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

struct PcaTelemetryFrame
{
    RadarPoint topCentre;
    RadarPoint bottomCentre;
    float depth = 0.0f;
    float fieldHalfSpan = 0.0f;
    float latticeHalfSpan = 0.0f;
    float directionRadius = 0.0f;
};

struct PcaFieldCrossSection
{
    RadarPoint centre;
    float halfWidth = 0.0f;
    float leftWidth = 0.0f;
    float rightWidth = 0.0f;
};

struct PcaLatticeFan
{
    RadarPoint start;
    RadarPoint control1;
    RadarPoint control2;
    RadarPoint end;
};

struct PcaScopeLayout
{
    RadarPoint aperture;
    RadarPoint listener;
    RadarPoint leftSource;
    RadarPoint rightSource;
    RadarPoint railLeft;
    RadarPoint railRight;
    float railY = 0.0f;
    float depth = 0.0f;
    float speakerHalfSpan = 0.0f;
    float outerHalfWidth = 0.0f;
    PcaTelemetryFrame telemetry;
};

struct StereoFieldState
{
    float balance = 0.0f; // -1 left, +1 right
    float spread = 0.0f;  // 0 mono, 1 anti-phase
};

// The PCA body has a neutral forward position. Stereo covariance can describe
// direction and coherence, but it cannot measure perceived source distance.
inline constexpr float pcaFieldReach = 0.88f;

// Programme energy may add a restrained outer aura, but never moves or hides
// the fixed PCA body.  The aura is relative to the recent programme rather
// than an estimate of acoustic loudness or source distance.
inline constexpr float pcaAuraMaxExtension = 0.08f;
inline constexpr float pcaAuraOnsetDb = 1.0f;
inline constexpr float pcaAuraFullDb = 8.0f;
inline constexpr float pcaAuraWarmupSeconds = 1.0f;
inline constexpr float pcaAuraBaseline99Seconds = 20.0f;
inline constexpr float pcaAuraAttack99Seconds = 0.30f;
inline constexpr float pcaAuraRelease99Seconds = 0.70f;

inline RadarPoint makePcaProjectionOrigin(const XtcRadarGeometry& geometry) noexcept
{
    const float leftX = std::isfinite(geometry.leftSource.x)
        ? geometry.leftSource.x : 0.0f;
    const float rightX = std::isfinite(geometry.rightSource.x)
        ? geometry.rightSource.x : leftX;
    const float leftY = std::isfinite(geometry.leftSource.y)
        ? geometry.leftSource.y : 0.0f;
    const float rightY = std::isfinite(geometry.rightSource.y)
        ? geometry.rightSource.y : leftY;
    return { 0.5f * (leftX + rightX), 0.5f * (leftY + rightY) };
}

inline float makePcaProjectionDepth(const XtcRadarGeometry& geometry) noexcept
{
    const auto aperture = makePcaProjectionOrigin(geometry);
    const float listenerY = std::isfinite(geometry.listener.y)
        ? geometry.listener.y : aperture.y;
    return std::max(0.0f, listenerY - aperture.y);
}

/**
 * Places the signed PCA direction in the listener's frame of reference.
 *
 * PCA eigenvectors are axes, so their global sign is arbitrary. Canonicalize
 * toward positive Mid before converting the Side/Mid ratio to a bearing. This
 * makes Mid point forward and preserves the listener's left/right bearing.
 * A nearly pure Side axis has no stable left/right sign, so channel balance
 * supplies the final tie-breaker. The target uses the fixed telemetry frame,
 * not the configured speaker positions.
 */
inline float makeSignedPcaLateral(float principalMid,
                                  float principalSide,
                                  float balance) noexcept
{
    principalMid = std::isfinite(principalMid) ? principalMid : 1.0f;
    principalSide = std::isfinite(principalSide) ? principalSide : 0.0f;
    balance = std::clamp(std::isfinite(balance) ? balance : 0.0f,
                         -1.0f, 1.0f);

    const float norm = std::hypot(principalMid, principalSide);
    if (! std::isfinite(norm) || norm <= 1.0e-6f)
        return 0.0f;

    principalMid /= norm;
    principalSide /= norm;
    if (principalMid < 0.0f)
    {
        principalMid = -principalMid;
        principalSide = -principalSide;
    }

    const float ratioLateral = std::clamp(
        -principalSide / std::max(principalMid, 1.0e-5f), -1.0f, 1.0f);
    float midReliability = std::clamp(
        (principalMid - 0.04f) / 0.12f, 0.0f, 1.0f);
    midReliability = midReliability * midReliability
        * (3.0f - 2.0f * midReliability);
    return balance + (ratioLateral - balance) * midReliability;
}

inline RadarPoint makeListenerDirectionTarget(const PcaScopeLayout& layout,
                                               float principalMid,
                                               float principalSide,
                                               float balance) noexcept
{
    const float lateral = makeSignedPcaLateral(
        principalMid, principalSide, balance);
    constexpr float maxBearing = 55.0f * 3.14159265358979323846f / 180.0f;
    const float bearing = std::atan(lateral) * (maxBearing / (3.14159265358979323846f * 0.25f));
    const float clampedBearing = std::clamp(bearing, -maxBearing, maxBearing);
    return {
        layout.listener.x + std::sin(clampedBearing)
            * layout.telemetry.directionRadius,
        layout.listener.y - std::cos(clampedBearing)
            * layout.telemetry.directionRadius
    };
}

inline PcaTelemetryFrame makePcaTelemetryFrame(float width,
                                                float height) noexcept
{
    const auto finiteOr = [] (float value, float fallback) noexcept {
        return std::isfinite(value) ? value : fallback;
    };

    width = std::max(1.0f, finiteOr(width, 1.0f));
    height = std::max(1.0f, finiteOr(height, 1.0f));
    const float centreX = width * 0.5f;
    const float sideMargin = std::min(
        width * 0.48f, std::clamp(width * 0.045f, 18.0f, 28.0f));
    const float latticeHalfSpan = std::max(0.5f, centreX - sideMargin);
    const float railY = std::min(
        height * 0.35f, std::clamp(height * 0.07f, 17.0f, 25.0f));
    const float bottomMargin = std::min(
        height * 0.25f, std::clamp(height * 0.055f, 16.0f, 24.0f));
    const float bottomY = std::max(0.5f, height - bottomMargin);
    const float latestTop = std::max(0.5f, bottomY - 1.0f);
    const float minimumTop = std::min(latestTop, railY + 32.0f);
    const float topY = std::clamp(
        std::max(height * 0.26f, minimumTop), 0.5f, latestTop);
    const float depth = std::max(0.0f, bottomY - topY);
    const float fieldHalfSpan = std::max(0.5f, latticeHalfSpan * 0.56f);

    return {
        { centreX, topY },
        { centreX, bottomY },
        depth,
        fieldHalfSpan,
        latticeHalfSpan,
        std::max(0.0f, std::min(depth * 0.90f,
                                latticeHalfSpan * 1.05f))
    };
}

inline PcaLatticeFan makePcaLatticeFan(const PcaTelemetryFrame& frame,
                                       bool rightSide,
                                       float fanPosition) noexcept
{
    fanPosition = std::clamp(
        std::isfinite(fanPosition) ? fanPosition : 0.0f, 0.0f, 1.0f);
    const float side = rightSide ? 1.0f : -1.0f;
    const float sourceOffset = frame.fieldHalfSpan * 0.82f;
    const float endOffset = frame.latticeHalfSpan
        * (0.24f + 0.70f * fanPosition);
    const float firstControlOffset = sourceOffset
        + frame.latticeHalfSpan * (0.10f + 0.24f * fanPosition);
    const float secondControlOffset = frame.latticeHalfSpan
        * (0.30f + 0.76f * fanPosition);

    return {
        { frame.topCentre.x + side * sourceOffset,
          frame.topCentre.y },
        { frame.topCentre.x + side * firstControlOffset,
          frame.topCentre.y + frame.depth * (0.16f + 0.05f * fanPosition) },
        { frame.bottomCentre.x + side * secondControlOffset,
          frame.topCentre.y + frame.depth * (0.66f + 0.07f * fanPosition) },
        { frame.bottomCentre.x + side * endOffset,
          frame.bottomCentre.y }
    };
}

inline float makePcaFieldHalfWidth(const PcaTelemetryFrame& frame,
                                   float depthFraction,
                                   float axisRatio) noexcept
{
    depthFraction = std::clamp(
        std::isfinite(depthFraction) ? depthFraction : 0.0f, 0.0f, 1.0f);
    axisRatio = std::clamp(
        std::isfinite(axisRatio) ? axisRatio : 0.018f, 0.018f, 1.0f);
    // Treat the display floor as a truly coherent field.  Applying a power
    // directly to the clamped 0.018 floor made even mono material inherit a
    // substantial diffuse width and produced a nearly static, fat trapezoid.
    const float normalizedRatio = (axisRatio - 0.018f) / (1.0f - 0.018f);
    const float roundness = std::pow(
        std::clamp(normalizedRatio, 0.0f, 1.0f), 0.62f);
    const float depthEase = depthFraction * depthFraction
        * (3.0f - 2.0f * depthFraction);
    const float topProfile = 0.34f + 0.96f * roundness;
    const float tailProfile = 0.12f + 0.32f * roundness;
    const float belly = (0.025f + 0.115f * roundness)
        * std::sin(3.14159265358979323846f * depthFraction);
    const float profile = topProfile
        + (tailProfile - topProfile) * depthEase + belly;
    return std::clamp(frame.fieldHalfSpan * profile,
                      frame.fieldHalfSpan * 0.10f,
                      frame.latticeHalfSpan * 0.94f);
}

inline PcaFieldCrossSection makePcaFieldCrossSection(
    const PcaTelemetryFrame& frame,
    float depthFraction,
    float reach,
    float axisRatio,
    float signedLateral) noexcept
{
    depthFraction = std::clamp(
        std::isfinite(depthFraction) ? depthFraction : 0.0f, 0.0f, 1.0f);
    reach = std::clamp(
        std::isfinite(reach) ? reach : pcaFieldReach, 0.05f, 0.995f);
    signedLateral = std::clamp(
        std::isfinite(signedLateral) ? signedLateral : 0.0f, -1.0f, 1.0f);
    const float depthEase = depthFraction * depthFraction
        * (3.0f - 2.0f * depthFraction);
    // A little direction is visible at the source edge and then develops
    // toward the listener.  The body retains an open tail and never has to
    // converge on the listener reticle.
    const float drift = 0.10f + 0.90f * depthEase;
    const float halfWidth = makePcaFieldHalfWidth(
        frame, depthFraction, axisRatio);
    const float widthBias = signedLateral * (0.04f + 0.14f * drift);
    return {
        {
            frame.topCentre.x + signedLateral
                * frame.fieldHalfSpan * 0.58f * drift,
            frame.topCentre.y + frame.depth * reach * depthFraction
        },
        halfWidth,
        halfWidth * (1.0f - widthBias),
        halfWidth * (1.0f + widthBias)
    };
}

/**
 * Maps the measured Mid/Side PCA axis into the front-to-listener display.
 * +Mid points down toward the listener; +Side (L-R) points toward the
 * listener's left. PCA axes remain unoriented, so reversing both input signs
 * describes the same visible axis.
 */
inline RadarPoint makePcaProjectionVector(float principalMid,
                                          float principalSide,
                                          float extent) noexcept
{
    if (! std::isfinite(principalMid) || ! std::isfinite(principalSide)
        || ! std::isfinite(extent) || extent <= 0.0f)
        return {};

    const float norm = std::hypot(principalMid, principalSide);
    if (! std::isfinite(norm) || norm <= 1.0e-6f)
        return {};

    extent = std::max(0.0f, extent);
    return { -principalSide * extent / norm,
              principalMid * extent / norm };
}

inline float pcaAuraCoefficient99(float settlingSeconds,
                                  float elapsedSeconds) noexcept
{
    if (! std::isfinite(elapsedSeconds) || elapsedSeconds <= 0.0f)
        return 0.0f;
    if (! std::isfinite(settlingSeconds) || settlingSeconds <= 0.0f)
        return 1.0f;

    return std::clamp(1.0f - std::pow(0.01f, elapsedSeconds / settlingSeconds),
                      0.0f, 1.0f);
}

inline float pcaAuraTargetForRelativeDb(float relativeDb) noexcept
{
    if (! std::isfinite(relativeDb))
        return 0.0f;

    float normalized = std::clamp(
        (relativeDb - pcaAuraOnsetDb) / (pcaAuraFullDb - pcaAuraOnsetDb),
        0.0f, 1.0f);
    return normalized * normalized * (3.0f - 2.0f * normalized);
}

/**
 * Slowly learns the current programme level and follows only positive relative
 * energy. The baseline freezes when audio is silent or telemetry is stale.
 */
class ProgrammeEnergyAura
{
public:
    void reset() noexcept
    {
        baselineDb = 0.0f;
        strength = 0.0f;
        baselineAgeSeconds = 0.0f;
        baselineValid = false;
    }

    bool update(float rmsLeft, float rmsRight,
                bool active, float elapsedSeconds) noexcept
    {
        const float previousStrength = strength;
        const float previousBaseline = baselineDb;
        const bool previouslyValid = baselineValid;

        elapsedSeconds = std::isfinite(elapsedSeconds)
            ? std::clamp(elapsedSeconds, 0.0f, 0.10f) : 0.0f;

        const bool finiteRms = std::isfinite(rmsLeft) && std::isfinite(rmsRight)
            && rmsLeft >= 0.0f && rmsRight >= 0.0f;
        const double combinedPower = finiteRms
            ? 0.5 * (static_cast<double>(rmsLeft) * rmsLeft
                   + static_cast<double>(rmsRight) * rmsRight)
            : 0.0;
        const bool measurementValid = active && finiteRms
            && std::isfinite(combinedPower) && combinedPower > 1.0e-20;

        if (! measurementValid)
        {
            const float release = pcaAuraCoefficient99(
                pcaAuraRelease99Seconds, elapsedSeconds);
            strength += (0.0f - strength) * release;
            if (strength < 1.0e-5f)
                strength = 0.0f;
        }
        else
        {
            const float levelDb = static_cast<float>(10.0 * std::log10(combinedPower));
            if (! baselineValid)
            {
                baselineDb = levelDb;
                strength = 0.0f;
                baselineAgeSeconds = std::min(pcaAuraWarmupSeconds,
                                              elapsedSeconds);
                baselineValid = true;
            }
            else if (baselineAgeSeconds < pcaAuraWarmupSeconds)
            {
                // Let the RMS meter settle before interpreting a rising startup
                // envelope as a programme accent.
                baselineDb = levelDb;
                strength = 0.0f;
                baselineAgeSeconds = std::min(
                    pcaAuraWarmupSeconds,
                    baselineAgeSeconds + elapsedSeconds);
            }
            else
            {
                const float target = pcaAuraTargetForRelativeDb(levelDb - baselineDb);
                const float response = pcaAuraCoefficient99(
                    target > strength ? pcaAuraAttack99Seconds
                                      : pcaAuraRelease99Seconds,
                    elapsedSeconds);
                strength += (target - strength) * response;
                strength = std::clamp(std::isfinite(strength) ? strength : 0.0f,
                                      0.0f, 1.0f);

                const float baselineResponse = pcaAuraCoefficient99(
                    pcaAuraBaseline99Seconds, elapsedSeconds);
                baselineDb += (levelDb - baselineDb) * baselineResponse;
                if (! std::isfinite(baselineDb))
                    reset();
            }
        }

        return baselineValid != previouslyValid
            || std::abs(strength - previousStrength) > 1.0e-6f
            || std::abs(baselineDb - previousBaseline) > 1.0e-6f;
    }

    bool hasBaseline() const noexcept { return baselineValid; }
    float getBaselineDb() const noexcept { return baselineDb; }
    float getStrength() const noexcept { return strength; }

private:
    float baselineDb = 0.0f;
    float strength = 0.0f;
    float baselineAgeSeconds = 0.0f;
    bool baselineValid = false;
};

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
    const float listenerClearance = std::min(
        std::clamp(height * 0.07f, 16.0f, 20.0f), height * 0.24f);
    const RadarPoint listener {
        width * 0.5f,
        std::max(0.1f, height - listenerClearance)
    };
    // This is a bearing diagram, not a reconstruction of speaker distance.
    // Keep sources on one fixed depth line so changing azimuth never implies
    // that the loudspeakers moved nearer to or farther from the listener.
    const float forward = std::max(0.1f, std::min(
        listener.y - 18.0f, height * 0.62f));
    const float lateral = std::min(width * 0.45f,
                                   std::tan(radians) * forward);
    const float radius = forward;

    return {
        listener,
        { listener.x - lateral, listener.y - forward },
        { listener.x + lateral, listener.y - forward },
        radius,
        azimuthDegrees
    };
}

inline PcaScopeLayout makePcaScopeLayout(const XtcRadarGeometry& geometry,
                                         float width,
                                         float height) noexcept
{
    const auto finiteOr = [] (float value, float fallback) noexcept {
        return std::isfinite(value) ? value : fallback;
    };

    width = std::max(1.0f, finiteOr(width, 1.0f));
    height = std::max(1.0f, finiteOr(height, 1.0f));
    const auto aperture = makePcaProjectionOrigin(geometry);
    const float depth = makePcaProjectionDepth(geometry);
    const float speakerHalfSpan = std::max(
        0.0f, 0.5f * std::abs(finiteOr(geometry.rightSource.x, aperture.x)
                            - finiteOr(geometry.leftSource.x, aperture.x)));
    const auto telemetry = makePcaTelemetryFrame(width, height);
    const float outerHalfWidth = telemetry.latticeHalfSpan;
    const float railY = std::clamp(height * 0.07f, 17.0f, 25.0f);

    return {
        aperture,
        geometry.listener,
        geometry.leftSource,
        geometry.rightSource,
        { geometry.leftSource.x, railY },
        { geometry.rightSource.x, railY },
        railY,
        depth,
        speakerHalfSpan,
        outerHalfWidth,
        telemetry
    };
}
} // namespace natambio::ui
