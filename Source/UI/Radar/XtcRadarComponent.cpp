#include "XtcRadarComponent.h"

#include "../../Parameters.h"
#include "../../PluginProcessor.h"
#include "../../Telemetry/NatAmbioTelemetry.h"
#include "../../Telemetry/PcaPresentationTiming.h"
#include "../Theme.h"
#include "XtcRadarGeometry.h"

#include <algorithm>
#include <cmath>

namespace
{
// Fixed screen projection of the measured M/S covariance plane. These values
// never follow level, speaker azimuth, or programme content: Side is given more
// lateral room, while the forward Mid extent stops 65% of the way from the
// speaker aperture to the listener.
constexpr float pcaSideDisplayScale = 1.20f;
constexpr float pcaMidDisplayScale = 0.78f;
constexpr float pcaClosestListenerFraction = 0.65f;
constexpr float pcaFieldOpacity = 0.63f;
// The listener-facing PCA axis is deliberately quieter than the field. It is
// an orientation cue rather than a second graphical object.
constexpr float listenerCueLengthScale = 0.64f;
constexpr float listenerCueStrokeWidth = 0.54f;
constexpr float listenerCueOpacity = 0.48f;

juce::Point<float> toJuce(natambio::ui::RadarPoint point) noexcept
{
    return { point.x, point.y };
}

float radarFieldHeight(float componentHeight) noexcept
{
    componentHeight = std::max(
        1.0f, std::isfinite(componentHeight) ? componentHeight : 1.0f);
    const float controlsHeight = juce::jlimit(
        64.0f, 68.0f, componentHeight * 0.22f);
    return juce::jmax(80.0f, componentHeight - controlsHeight);
}

juce::Path makeEllipticalRadarArc(juce::Point<float> listener,
                                  float radiusX,
                                  float radiusY,
                                  float radiusFraction)
{
    radiusX = juce::jmax(1.0f, radiusX);
    radiusY = juce::jmax(1.0f, radiusY);
    radiusFraction = juce::jlimit(0.0f, 1.0f, radiusFraction);

    juce::Path path;
    constexpr int segments = 128;
    for (int i = 0; i <= segments; ++i)
    {
        const float unit = static_cast<float>(i) / static_cast<float>(segments);
        const float beta = -juce::MathConstants<float>::halfPi
                         + juce::MathConstants<float>::pi * unit;
        const auto point = listener + juce::Point<float>(
            std::sin(beta) * radiusX * radiusFraction,
            -std::cos(beta) * radiusY * radiusFraction);
        if (i == 0) path.startNewSubPath(point); else path.lineTo(point);
    }
    return path;
}

juce::Path makeListenerDirectionPath(const natambio::ui::PcaScopeLayout& layout,
                                     float principalMid,
                                     float principalSide)
{
    const auto listener = toJuce(layout.listener);
    principalMid = std::isfinite(principalMid) ? principalMid : 1.0f;
    principalSide = std::isfinite(principalSide) ? principalSide : 0.0f;
    const float covarianceNorm = std::hypot(principalMid, principalSide);
    if (! std::isfinite(covarianceNorm) || covarianceNorm <= 1.0e-6f)
        return {};

    principalMid /= covarianceNorm;
    principalSide /= covarianceNorm;

    // A PCA eigenvector is an unoriented axis. Canonicalize its sign toward
    // positive Mid, then reflect only Mid to show the same axis from the
    // listener side. The Side orientation and the cloud's fixed M/S screen
    // scaling remain identical; there is no bearing remap or balance fallback.
    if (principalMid < 0.0f)
    {
        principalMid = -principalMid;
        principalSide = -principalSide;
    }

    auto reflected = juce::Point<float>(
        -principalSide * pcaSideDisplayScale,
        -principalMid * pcaMidDisplayScale);
    const float displayNorm = reflected.getDistanceFromOrigin();
    if (! std::isfinite(displayNorm) || displayNorm <= 1.0e-6f)
        return {};

    reflected *= (layout.telemetry.directionRadius * listenerCueLengthScale)
               / displayNorm;
    juce::Path path;
    path.startNewSubPath(listener);
    path.lineTo(listener + reflected);
    return path;
}

void drawSourceMarker(juce::Graphics& g,
                      juce::Point<float> position,
                      juce::Point<float> listener,
                      float scale)
{
    const float angle = std::atan2(listener.y - position.y, listener.x - position.x);
    const auto transform = juce::AffineTransform::rotation(angle)
                               .translated(position.x, position.y);
    juce::Path cabinet;
    cabinet.addRoundedRectangle(-9.0f * scale, -6.0f * scale,
                                 14.5f * scale, 12.0f * scale, 2.2f * scale);
    cabinet.applyTransform(transform);

    juce::Path baffle;
    baffle.startNewSubPath(4.8f * scale, -5.2f * scale);
    baffle.lineTo(9.0f * scale, -3.9f * scale);
    baffle.lineTo(9.0f * scale, 3.9f * scale);
    baffle.lineTo(4.8f * scale, 5.2f * scale);
    baffle.closeSubPath();
    baffle.applyTransform(transform);

    auto shadow = cabinet;
    shadow.addPath(baffle);
    shadow.applyTransform(juce::AffineTransform::translation(1.8f * scale,
                                                              2.2f * scale));
    g.setColour(juce::Colours::black.withAlpha(0.28f));
    g.fillPath(shadow);

    juce::ColourGradient face(Theme::Colors::Charcoal().brighter(0.18f),
                              position + juce::Point<float>(-3.0f * scale,
                                                            -7.0f * scale),
                              Theme::Colors::Charcoal().darker(0.34f),
                              position + juce::Point<float>(3.0f * scale,
                                                            7.0f * scale), false);
    g.setGradientFill(face);
    g.fillPath(cabinet);
    g.setColour(Theme::Colors::Surface().withAlpha(0.68f));
    g.strokePath(cabinet, juce::PathStrokeType(0.9f));

    juce::ColourGradient baffleFace(Theme::Colors::Charcoal().brighter(0.04f),
                                    position - juce::Point<float>(0.0f, 5.0f * scale),
                                    Theme::Colors::Charcoal().darker(0.52f),
                                    position + juce::Point<float>(0.0f, 5.0f * scale), false);
    g.setGradientFill(baffleFace);
    g.fillPath(baffle);
    g.setColour(Theme::Colors::Surface().withAlpha(0.48f));
    g.strokePath(baffle, juce::PathStrokeType(0.75f));

    const auto topLeft = juce::Point<float>(-5.8f * scale, -4.8f * scale)
                             .transformedBy(transform);
    const auto topRight = juce::Point<float>(4.6f * scale, -4.8f * scale)
                              .transformedBy(transform);
    g.setColour(juce::Colours::white.withAlpha(0.28f));
    g.drawLine({ topLeft, topRight }, juce::jmax(0.65f, 0.75f * scale));

    const auto lowerLeft = juce::Point<float>(-5.8f * scale, 4.8f * scale)
                               .transformedBy(transform);
    const auto lowerRight = juce::Point<float>(4.6f * scale, 4.8f * scale)
                                .transformedBy(transform);
    g.setColour(juce::Colours::black.withAlpha(0.38f));
    g.drawLine({ lowerLeft, lowerRight }, juce::jmax(0.7f, 0.85f * scale));

    const auto driver = juce::Point<float>(7.05f * scale, 0.0f)
                            .transformedBy(transform);
    const float driverRadius = 1.55f * scale;
    g.setColour(juce::Colours::black.withAlpha(0.68f));
    g.fillEllipse(driver.x - driverRadius, driver.y - driverRadius,
                  driverRadius * 2.0f, driverRadius * 2.0f);
    g.setColour(Theme::Colors::Surface().withAlpha(0.32f));
    g.drawEllipse(driver.x - driverRadius, driver.y - driverRadius,
                  driverRadius * 2.0f, driverRadius * 2.0f,
                  juce::jmax(0.55f, 0.65f * scale));
}

juce::Path makeCancellationPath(juce::Point<float> source,
                                juce::Point<float> destination,
                                float bend)
{
    juce::Path path;
    path.startNewSubPath(source);
    const auto delta = destination - source;
    const float deltaLength = juce::jmax(0.0001f, std::sqrt(delta.x * delta.x + delta.y * delta.y));
    const auto normal = juce::Point<float>(-delta.y / deltaLength * std::abs(bend),
                                            delta.x / deltaLength * std::abs(bend));
    const auto c1 = source + delta * 0.34f + normal * (bend < 0.0f ? -1.0f : 1.0f);
    const auto c2 = source + delta * 0.72f + normal * (bend < 0.0f ? -0.45f : 0.45f);
    path.cubicTo(c1, c2, destination);
    return path;
}

void drawCancellationMarkers(juce::Graphics& g,
                             const juce::Path& path,
                             float itdUs,
                             float ildDb)
{
    const float itdNorm = juce::jlimit(0.0f, 1.0f,
        (itdUs - PluginParameters::xtcItdMin)
            / (PluginParameters::xtcItdMax - PluginParameters::xtcItdMin));
    const int markerCount = 7 - juce::roundToInt(itdNorm * 3.0f);
    const float attenuation = std::pow(10.0f, -std::abs(ildDb) / 20.0f);
    const float pathLength = path.getLength();

    for (int i = 1; i <= markerCount; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(markerCount + 1);
        const auto point = path.getPointAlongPath(pathLength * t);
        const float alpha = juce::jlimit(0.12f, 0.55f,
            0.62f * std::pow(attenuation, static_cast<float>(i) * 0.18f));
        const float radius = i == 1 ? 2.4f : 1.7f;
        g.setColour(Theme::Colors::Primary().withAlpha(alpha));
        g.fillEllipse(point.x - radius, point.y - radius, radius * 2.0f, radius * 2.0f);
    }
}

void drawLiveHalo(juce::Graphics& g,
                  juce::Point<float> centre,
                  float radius,
                  float intensity)
{
    intensity = juce::jlimit(0.0f, 1.0f, intensity);
    if (intensity <= 0.002f)
        return;

    const auto accent = Theme::Colors::Primary();
    juce::ColourGradient halo(accent.withAlpha(0.30f * intensity), centre,
                              accent.withAlpha(0.0f),
                              centre + juce::Point<float>(radius, 0.0f), true);
    halo.addColour(0.42, accent.withAlpha(0.16f * intensity));
    g.setGradientFill(halo);
    g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
}

void drawOriginReticle(juce::Graphics& g,
                       juce::Point<float> origin,
                       float scale)
{
    const float radius = 7.2f * scale;
    g.setColour(juce::Colours::black.withAlpha(0.20f));
    g.fillEllipse(origin.x - radius + 1.2f * scale,
                  origin.y - radius + 1.8f * scale,
                  radius * 2.0f, radius * 2.0f);

    juce::ColourGradient medallion(
        Theme::Colors::ValueSurface().brighter(0.10f),
        origin + juce::Point<float>(-4.0f * scale, -5.0f * scale),
        Theme::Colors::CreamShadow().darker(0.06f),
        origin + juce::Point<float>(4.0f * scale, 6.0f * scale), false);
    g.setGradientFill(medallion);
    g.fillEllipse(origin.x - radius, origin.y - radius,
                  radius * 2.0f, radius * 2.0f);
    g.setColour(Theme::Colors::Charcoal().withAlpha(0.76f));
    g.drawEllipse(origin.x - radius, origin.y - radius,
                  radius * 2.0f, radius * 2.0f,
                  juce::jmax(0.8f, 0.9f * scale));

    // Embossed head seen from above. Ears and a small forward nose establish
    // orientation without turning the origin into a face or restroom glyph.
    const float headW = 6.0f * scale;
    const float headH = 7.4f * scale;
    const juce::Rectangle<float> head(origin.x - headW * 0.5f,
                                      origin.y - 3.7f * scale,
                                      headW, headH);
    const float relief = 0.8f * scale;
    g.setColour(juce::Colours::black.withAlpha(0.22f));
    g.fillEllipse(head.translated(relief, relief));
    g.setColour(Theme::Colors::Charcoal().withAlpha(0.86f));
    g.fillEllipse(head);
    g.setColour(juce::Colours::white.withAlpha(0.22f));
    g.drawEllipse(head.reduced(0.45f * scale), juce::jmax(0.55f, 0.65f * scale));

    const float earRadius = 1.0f * scale;
    g.setColour(Theme::Colors::Charcoal().withAlpha(0.78f));
    g.fillEllipse(origin.x - headW * 0.5f - earRadius,
                  origin.y - earRadius,
                  earRadius * 2.0f, earRadius * 2.0f);
    g.fillEllipse(origin.x + headW * 0.5f - earRadius,
                  origin.y - earRadius,
                  earRadius * 2.0f, earRadius * 2.0f);

    juce::Path nose;
    nose.addTriangle(origin.x - 1.1f * scale, origin.y - 3.3f * scale,
                     origin.x + 1.1f * scale, origin.y - 3.3f * scale,
                     origin.x, origin.y - 5.0f * scale);
    g.fillPath(nose);
}

} // namespace

XtcRadarComponent::XtcRadarComponent(PluginProcessor& p)
    : processor(p)
{
    auto& state = processor.getAPVTS();
    azimuthValue = state.getRawParameterValue(PluginParameters::xtcAzimuthID);
    itdValue = state.getRawParameterValue(PluginParameters::xtcItdID);
    ildValue = state.getRawParameterValue(PluginParameters::xtcIldID);
    alphaValue = state.getRawParameterValue(PluginParameters::xtcIldAlphaID);

    displayedAzimuth = loadOr(azimuthValue, PluginParameters::xtcAzimuthDefault);
    displayedItdUs = loadOr(itdValue, PluginParameters::xtcItdDefault);
    displayedIldDb = loadOr(ildValue, PluginParameters::xtcIldDefault);
    displayedAlpha = loadOr(alphaValue, PluginParameters::xtcIldAlphaDefault);

    responseLabel.setText("RESPONSE", juce::dontSendNotification);
    auto responseLegendFont = Theme::Typography::makeFont(10.0f);
    responseLegendFont.setExtraKerningFactor(0.035f);
    responseLabel.setFont(responseLegendFont);
    responseLabel.setJustificationType(juce::Justification::centredLeft);
    responseLabel.setColour(juce::Label::textColourId, Theme::Colors::Ink());
    responseLabel.setBorderSize({});
    responseLabel.setInterceptsMouseClicks(false, false);

    responseSlider.setName("Radar Response");
    responseSlider.setTitle("Radar visual response");
    responseSlider.setDescription(
        "Visual PCA geometry ballistics only. Zero milliseconds shows raw aligned PCA geometry.");
    responseSlider.setTooltip(
        "Visual settling time only. Zero milliseconds shows RAW; audio is unchanged.");
    responseSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    responseSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    responseSlider.setRange(PluginState::radarResponseMinimumMs,
                            PluginState::radarResponseMaximumMs,
                            PluginState::radarResponseStepMs);
    responseSlider.setValue(processor.getRadarResponseMs(), juce::dontSendNotification);
    responseSlider.setDoubleClickReturnValue(true, PluginState::radarResponseDefaultMs);
    responseSlider.getProperties().set("natambioRailInset", 5);

    responseValueLabel.setFont(Theme::Typography::makeFont(10.0f));
    responseValueLabel.setJustificationType(juce::Justification::centredRight);
    responseValueLabel.setColour(juce::Label::textColourId, Theme::Colors::ValueInk());
    responseValueLabel.setBorderSize({});
    responseValueLabel.setInterceptsMouseClicks(false, false);
    responseSlider.onValueChange = [this] {
        processor.setRadarResponseMs(static_cast<float>(responseSlider.getValue()));
        updateResponseValueLabel();
    };
    updateResponseValueLabel();

    addAndMakeVisible(responseLabel);
    addAndMakeVisible(responseSlider);
    addAndMakeVisible(responseValueLabel);

    setOpaque(true);
    setTitle("XTC geometry and measured stereo output");
    setDescription("XTC source bearings, NAE covariance, and measured Mid/Side energy proportion");
    startTimerHz(60);
}

XtcRadarComponent::~XtcRadarComponent()
{
    stopTimer();
}

void XtcRadarComponent::updateResponseValueLabel()
{
    const int milliseconds = juce::roundToInt(responseSlider.getValue());
    responseValueLabel.setText(milliseconds == 0 ? "RAW"
                                                  : juce::String(milliseconds) + " ms",
                               juce::dontSendNotification);
}

float XtcRadarComponent::loadOr(const std::atomic<float>* value, float fallback) noexcept
{
    if (value == nullptr)
        return fallback;

    const float loaded = value->load(std::memory_order_relaxed);
    return std::isfinite(loaded) ? loaded : fallback;
}

bool XtcRadarComponent::easeTowards(float& current, float target) noexcept
{
    if (! std::isfinite(target))
        return false;

    const float delta = target - current;
    if (std::abs(delta) < 0.001f)
    {
        current = target;
        return false;
    }

    // Same time constant as the former 30 Hz / 0.22 response at 60 Hz.
    current += delta * 0.117f;
    return true;
}

bool XtcRadarComponent::smoothTowards(float& current, float target,
                                      float attack, float release) noexcept
{
    if (! std::isfinite(target))
        target = 0.0f;

    const float delta = target - current;
    if (std::abs(delta) < 0.001f)
    {
        current = target;
        return false;
    }

    current += delta * (target > current ? attack : release);
    return true;
}

float XtcRadarComponent::gainToDisplay(float gain) noexcept
{
    if (! std::isfinite(gain) || gain <= 0.001f)
        return 0.0f;

    const float db = 20.0f * std::log10(gain);
    return juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
}

void XtcRadarComponent::clearPcaTrail() noexcept
{
    pcaTrail = {};
}

void XtcRadarComponent::clearPcaPresentationQueue() noexcept
{
    pendingPcaHead = 0;
    pendingPcaCount = 0;
    presentedPca = {};
    lastQueuedPcaWriterSessionId = 0;
    lastQueuedPcaGeneration = 0;
}

void XtcRadarComponent::enqueuePcaSnapshot(
    const PluginProcessor::RealtimePcaVisualization& snapshot) noexcept
{
    if (! snapshot.valid || snapshot.presentationSampleCount == 0)
        return;

    if (pendingPcaCount > 0)
    {
        const size_t tail = (pendingPcaHead + pendingPcaCount - 1) % pcaQueueCapacity;
        if (snapshot.presentationSampleCount
                <= pendingPcaSnapshots[tail].presentationSampleCount)
        {
            // A window/latency change can move the presentation point backwards.
            // Start a new ordered timeline rather than presenting stale geometry.
            pendingPcaHead = 0;
            pendingPcaCount = 0;
            presentedPca = {};
        }
    }

    if (pendingPcaCount == pcaQueueCapacity)
    {
        pendingPcaHead = (pendingPcaHead + 1) % pcaQueueCapacity;
        --pendingPcaCount;
    }

    const size_t tail = (pendingPcaHead + pendingPcaCount) % pcaQueueCapacity;
    pendingPcaSnapshots[tail] = snapshot;
    ++pendingPcaCount;
}

bool XtcRadarComponent::presentDuePcaSnapshots(
    std::uint64_t renderedSampleCount) noexcept
{
    bool advanced = false;
    while (pendingPcaCount > 0)
    {
        const auto& front = pendingPcaSnapshots[pendingPcaHead];
        if (! natambio::telemetry::pcaPresentationIsDue(
                renderedSampleCount, front.presentationSampleCount))
            break;

        presentedPca = front;
        pendingPcaHead = (pendingPcaHead + 1) % pcaQueueCapacity;
        --pendingPcaCount;
        advanced = true;
    }
    return advanced;
}

bool XtcRadarComponent::updatePcaTrail(bool addContour) noexcept
{
    bool changed = false;
    for (auto& contour : pcaTrail)
    {
        if (contour.life <= 0.0f)
            continue;
        contour.life *= 0.938f;
        if (contour.life < 0.015f)
            contour.life = 0.0f;
        changed = true;
    }

    if (addContour)
    {
        for (size_t i = pcaTrail.size() - 1; i > 0; --i)
            pcaTrail[i] = pcaTrail[i - 1];
        pcaTrail[0] = { displayedPcaMid, displayedPcaSide,
                        displayedPcaAxisRatio, 1.0f };
        changed = true;
    }
    return changed;
}

void XtcRadarComponent::timerCallback()
{
    const double savedResponseMs = processor.getRadarResponseMs();
    if (responseSlider.getValue() != savedResponseMs)
    {
        responseSlider.setValue(savedResponseMs, juce::dontSendNotification);
        updateResponseValueLabel();
    }

    const float targetAzimuth = juce::jlimit(PluginParameters::xtcAzimuthMin,
                                             PluginParameters::xtcAzimuthMax,
                                             loadOr(azimuthValue, PluginParameters::xtcAzimuthDefault));
    const float targetItd = juce::jlimit(PluginParameters::xtcItdMin,
                                         PluginParameters::xtcItdMax,
                                         loadOr(itdValue, PluginParameters::xtcItdDefault));
    const float targetIld = juce::jlimit(PluginParameters::xtcIldMin,
                                         PluginParameters::xtcIldMax,
                                         loadOr(ildValue, PluginParameters::xtcIldDefault));
    const float targetAlpha = juce::jlimit(PluginParameters::xtcIldAlphaMin,
                                           PluginParameters::xtcIldAlphaMax,
                                           loadOr(alphaValue, PluginParameters::xtcIldAlphaDefault));

    bool changed = easeTowards(displayedAzimuth, targetAzimuth)
                 | easeTowards(displayedItdUs, targetItd)
                 | easeTowards(displayedIldDb, targetIld)
                 | easeTowards(displayedAlpha, targetAlpha);

    const auto polledLive = processor.getRealtimeVisualization();
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    float auraElapsedSeconds = 1.0f / 60.0f;
    if (lastAuraUpdateMs > 0.0)
    {
        const double elapsed = (nowMs - lastAuraUpdateMs) * 0.001;
        if (std::isfinite(elapsed) && elapsed > 0.0)
            auraElapsedSeconds = std::clamp(static_cast<float>(elapsed),
                                            0.001f, 0.10f);
    }
    lastAuraUpdateMs = nowMs;
    bool sampleAdvanced = false;
    if (polledLive.valid)
    {
        const bool sessionChanged = lastWriterSessionId != 0
            && polledLive.writerSessionId != lastWriterSessionId;
        const bool sampleCounterRestarted = lastRenderedSampleCount != 0
            && polledLive.renderedSampleCount < lastRenderedSampleCount;
        if (sessionChanged || sampleCounterRestarted)
        {
            clearPcaTrail();
            programmeEnergyAura.reset();
        }

        sampleAdvanced = polledLive.writerSessionId != lastWriterSessionId
            || polledLive.renderedSampleCount != lastRenderedSampleCount;
        if (sampleAdvanced)
            lastSampleAdvanceMs = nowMs;
        lastWriterSessionId = polledLive.writerSessionId;
        lastRenderedSampleCount = polledLive.renderedSampleCount;
        lastGoodLive = polledLive;
    }
    const auto& live = lastGoodLive;

    const bool transportFresh = live.valid && lastSampleAdvanceMs > 0.0
        && nowMs - lastSampleAdvanceMs
            <= static_cast<double>(natambio::telemetry::kStaleAfterMs);
    const float targetLeft = transportFresh ? gainToDisplay(live.rmsLeft) : 0.0f;
    const float targetRight = transportFresh ? gainToDisplay(live.rmsRight) : 0.0f;
    const float targetPeak = transportFresh
        ? std::max(gainToDisplay(live.peakLeft), gainToDisplay(live.peakRight)) : 0.0f;
    const bool programmeActive = transportFresh
        && (live.flags & natambio::telemetry::liveSignalPresent) != 0;
    changed |= programmeEnergyAura.update(live.rmsLeft, live.rmsRight,
                                           programmeActive, auraElapsedSeconds);
    const auto polledPca = processor.getRealtimePcaVisualization();
    if (polledPca.valid)
        lastGoodPca = polledPca;
    const auto& incomingPca = lastGoodPca;
    const bool pcaSessionChanged = lastQueuedPcaWriterSessionId != 0
        && incomingPca.valid
        && incomingPca.writerSessionId != lastQueuedPcaWriterSessionId;
    const bool pcaRestarted = lastQueuedPcaGeneration != 0
        && incomingPca.valid
        && incomingPca.generation < lastQueuedPcaGeneration;
    if (pcaSessionChanged || pcaRestarted || (! transportFresh && liveTransportFresh))
    {
        clearPcaTrail();
        clearPcaPresentationQueue();
    }

    const bool pcaMatchesLiveWriter = incomingPca.valid && live.valid
        && incomingPca.writerSessionId == live.writerSessionId;
    if (presentedPca.valid && live.valid
        && presentedPca.writerSessionId != live.writerSessionId)
        clearPcaPresentationQueue();

    const bool incomingPcaAdvanced = transportFresh && pcaMatchesLiveWriter
        && incomingPca.active
        && (incomingPca.writerSessionId != lastQueuedPcaWriterSessionId
            || incomingPca.generation != lastQueuedPcaGeneration);
    if (incomingPcaAdvanced)
        enqueuePcaSnapshot(incomingPca);
    if (polledPca.valid)
    {
        lastQueuedPcaWriterSessionId = incomingPca.writerSessionId;
        lastQueuedPcaGeneration = incomingPca.generation;
    }

    const bool pcaAdvanced = live.valid
        && presentDuePcaSnapshots(live.renderedSampleCount);
    const auto& pca = presentedPca;
    const float responseMs = static_cast<float>(responseSlider.getValue());
    const float responseCoefficient
        = natambio::telemetry::visualBallisticsCoefficient(responseMs, 60.0f);
    const float targetRadialExtent = pca.valid && pca.active && transportFresh
        && pca.eigenvaluePrimary > 1.0e-20f
        ? natambio::ui::pcaFieldReach : 0.0f;

    float targetPcaMid = displayedPcaMid;
    float targetPcaSide = displayedPcaSide;
    float targetPcaRatio = displayedPcaAxisRatio;
    float targetPcaConfidence = 0.0f;
    if (pca.valid && pca.active && pca.eigenvaluePrimary > 1.0e-20f)
    {
        const float eigenvalueSum = pca.eigenvaluePrimary + pca.eigenvalueSecondary;
        if (eigenvalueSum > 1.0e-20f)
            targetPcaConfidence = juce::jlimit(
                0.0f, 1.0f,
                (pca.eigenvaluePrimary - pca.eigenvalueSecondary) / eigenvalueSum);

        // When both PCA axes carry nearly equal energy, the principal direction
        // is mathematically ambiguous. Hold the last meaningful bearing instead
        // of letting tiny covariance changes spin the compass around.
        if (targetPcaConfidence >= 0.16f)
        {
            targetPcaMid = pca.principalMid;
            targetPcaSide = pca.principalSide;
            if (targetPcaMid * displayedPcaMid + targetPcaSide * displayedPcaSide < 0.0f)
            {
                targetPcaMid = -targetPcaMid;
                targetPcaSide = -targetPcaSide;
            }
        }
        targetPcaRatio = std::sqrt(juce::jlimit(
            0.0f, 1.0f, pca.eigenvalueSecondary / pca.eigenvaluePrimary));
    }
    const float targetPcaOpacity = pca.valid && pca.active && transportFresh ? 1.0f : 0.0f;
    changed |= smoothTowards(displayedPcaMid, targetPcaMid,
                             responseCoefficient, responseCoefficient);
    changed |= smoothTowards(displayedPcaSide, targetPcaSide,
                             responseCoefficient, responseCoefficient);
    const float pcaNorm = std::hypot(displayedPcaMid, displayedPcaSide);
    if (pcaNorm > 1.0e-6f)
    {
        displayedPcaMid /= pcaNorm;
        displayedPcaSide /= pcaNorm;
    }
    changed |= smoothTowards(displayedPcaAxisRatio, targetPcaRatio,
                             responseCoefficient, responseCoefficient);
    changed |= smoothTowards(displayedPcaOpacity, targetPcaOpacity, 0.238f, 0.084f);
    changed |= smoothTowards(displayedPcaConfidence,
                             transportFresh ? targetPcaConfidence : 0.0f,
                             responseCoefficient, responseCoefficient);
    float targetBalance = 0.0f;
    float targetSpread = 0.0f;
    float targetCorrelation = 0.0f;
    if (transportFresh)
    {
        const auto field = natambio::ui::makeStereoFieldState(
            live.rmsLeft, live.rmsRight, live.correlation);
        targetBalance = field.balance;
        targetSpread = field.spread;
        targetCorrelation = juce::jlimit(-1.0f, 1.0f, live.correlation);
    }

    changed |= smoothTowards(displayedLiveLeft, targetLeft, 0.352f, 0.084f);
    changed |= smoothTowards(displayedLiveRight, targetRight, 0.352f, 0.084f);
    changed |= smoothTowards(displayedLivePeak, targetPeak, 0.471f, 0.051f);
    changed |= smoothTowards(displayedRadialExtent, targetRadialExtent,
                             responseCoefficient, responseCoefficient);
    changed |= smoothTowards(displayedBalance, targetBalance, 0.151f, 0.106f);
    changed |= smoothTowards(displayedSpread, targetSpread, 0.134f, 0.095f);
    changed |= smoothTowards(displayedCorrelation, targetCorrelation, 0.134f, 0.095f);
    changed |= smoothTowards(displayedBypassMix,
                             transportFresh ? live.bypassDryMix : 0.0f,
                             0.163f, 0.106f);
    for (size_t i = 0; i < displayedSpectrumActivity.size(); ++i)
    {
        const float target = transportFresh
            ? natambio::metering::LiveStereoSpectrum::combineDisplayLevels(
                live.spectrumMid[i], live.spectrumSide[i])
            : 0.0f;
        changed |= smoothTowards(displayedSpectrumActivity[i], target, 0.384f, 0.084f);
    }

    if (liveTelemetryValid != polledLive.valid || liveTransportFresh != transportFresh)
        changed = true;
    liveTelemetryValid = polledLive.valid;
    liveTransportFresh = transportFresh;
    changed |= updatePcaTrail(pcaAdvanced && transportFresh);
    if (changed)
        repaint();
}

void XtcRadarComponent::resized()
{
    // RESPONSE is a proper two-level instrument: metadata above, one useful
    // uninterrupted rail below.  Packing both labels into the rail's row made
    // a nominally long control look shorter than the quiet MID/SIDE readout.
    const int availableWidth = juce::jmax(1, getWidth() - 20);
    const int controlWidth = juce::jlimit(
        juce::jmin(260, availableWidth), juce::jmin(320, availableWidth),
        juce::roundToInt(static_cast<float>(getWidth()) * 0.76f));
    auto control = juce::Rectangle<int>((getWidth() - controlWidth) / 2,
                                        juce::jmax(0, getHeight() - 40),
                                        controlWidth,
                                        juce::jmin(40, getHeight()));
    auto metadata = control.removeFromTop(juce::jmin(18, control.getHeight()));
    responseLabel.setBounds(metadata.removeFromLeft(metadata.getWidth() / 2));
    responseValueLabel.setBounds(metadata);
    responseSlider.setBounds(control);
}

void XtcRadarComponent::mouseDown(const juce::MouseEvent& event)
{
    const auto scope = getScopeLayoutForTesting();
    const auto listener = toJuce(scope.listener);
    const float hitRadius = juce::jmax(16.0f, scope.telemetry.directionRadius * 0.16f);
    if (event.position.getDistanceFrom(listener) <= hitRadius && onListenerClicked)
        onListenerClicked();
}

natambio::ui::PcaScopeLayout
XtcRadarComponent::getScopeLayoutForTesting() const noexcept
{
    const float width = static_cast<float>(getWidth());
    const float fieldHeight = radarFieldHeight(static_cast<float>(getHeight()));
    const auto geometry = natambio::ui::makeXtcRadarGeometry(
        width, fieldHeight, displayedAzimuth);
    return natambio::ui::makePcaScopeLayout(geometry, width, fieldHeight);
}

void XtcRadarComponent::paint(juce::Graphics& g)
{
    g.fillAll(Theme::Colors::Surface());

    const float componentWidth = static_cast<float>(getWidth());
    const float componentHeight = static_cast<float>(getHeight());
    // Reserve a measured lower register for the readout and response control.
    // It grows only slightly with the host view, leaving the radar dominant.
    const float fieldHeight = radarFieldHeight(componentHeight);

    // Draw directly at the peer's native device scale. A logical-resolution
    // image cache is visibly soft in hosts that embed the view at fractional DPI.
    const auto geometry = natambio::ui::makeXtcRadarGeometry(
        componentWidth, fieldHeight, displayedAzimuth);
    const auto scope = natambio::ui::makePcaScopeLayout(
        geometry, componentWidth, fieldHeight);
    const auto listener = toJuce(geometry.listener);
    const auto leftSource = toJuce(geometry.leftSource);
    const auto rightSource = toJuce(geometry.rightSource);
    const float scale = juce::jlimit(0.72f, 1.2f, geometry.radius / 110.0f);

    // A genuine fixed 180-degree radar frame.  It depends only on the editor
    // rectangle: XTC azimuth moves the cabinet overlay, never this reference.
    const float radarRadiusX = scope.telemetry.latticeHalfSpan * 0.98f;
    const float radarRadiusY = scope.telemetry.depth * 0.98f;
    const auto latticeColour = Theme::Colors::Outline().darker(0.025f);
    const auto radarLeft = listener - juce::Point<float>(radarRadiusX, 0.0f);
    const auto radarRight = listener + juce::Point<float>(radarRadiusX, 0.0f);

    for (const float radiusFraction : { 0.24f, 0.43f, 0.62f, 0.81f, 1.0f })
    {
        const float emphasis = radiusFraction >= 0.99f ? 1.0f : 0.68f;
        juce::ColourGradient arcFade(
            latticeColour.withAlpha(0.0f), radarLeft,
            latticeColour.withAlpha(0.0f), radarRight, false);
        arcFade.addColour(0.10, latticeColour.withAlpha(0.18f * emphasis));
        arcFade.addColour(0.30, latticeColour.withAlpha(0.36f * emphasis));
        arcFade.addColour(0.50, latticeColour.withAlpha(0.46f * emphasis));
        arcFade.addColour(0.70, latticeColour.withAlpha(0.36f * emphasis));
        arcFade.addColour(0.90, latticeColour.withAlpha(0.18f * emphasis));
        g.setGradientFill(arcFade);
        g.strokePath(makeEllipticalRadarArc(
                         listener, radarRadiusX, radarRadiusY, radiusFraction),
                     juce::PathStrokeType(radiusFraction >= 0.99f ? 0.92f : 0.70f));
    }

    for (const float degrees : { -75.0f, -50.0f, -25.0f, 0.0f,
                                  25.0f, 50.0f, 75.0f })
    {
        const float beta = juce::degreesToRadians(degrees);
        const auto end = listener + juce::Point<float>(
            std::sin(beta) * radarRadiusX,
            -std::cos(beta) * radarRadiusY);
        const auto start = listener + (end - listener) * 0.08f;
        juce::ColourGradient spokeFade(
            latticeColour.withAlpha(0.052f), start,
            latticeColour.withAlpha(0.23f), end, false);
        spokeFade.addColour(0.55, latticeColour.withAlpha(0.18f));
        g.setGradientFill(spokeFade);
        g.drawLine({ start, end }, degrees == 0.0f ? 0.78f : 0.66f);
    }

    // Valid measured PCA remains legible independently of listening level.
    // Loudness is already represented by the speaker halos and output meter.
    const float pcaVisibility = displayedPcaOpacity;

    if (pcaVisibility > 0.002f)
    {
        // The measured half-covariance field starts just behind the speaker
        // midpoint and opens into the listener-facing hemisphere. Its scale is
        // fixed: level and configured speaker azimuth never change its reach.
        const auto cloudOrigin = toJuce(scope.aperture)
            - juce::Point<float>(0.0f, 8.0f * scale);
        const float availableDepth = juce::jmax(
            1.0f, listener.y - cloudOrigin.y);
        const float majorRadius = juce::jmin(
            availableDepth * pcaClosestListenerFraction / pcaMidDisplayScale,
            radarRadiusX * 0.94f / pcaSideDisplayScale);

        struct DensityState
        {
            float mid = 1.0f;
            float side = 0.0f;
            float inverseMinorVariance = 1.0f;
            float weight = 0.0f;
        };

        const auto makeDensityState = [] (float mid, float side,
                                          float axisRatio, float weight)
        {
            DensityState state;
            const float norm = std::hypot(mid, side);
            if (! std::isfinite(norm) || norm < 1.0e-6f)
                return state;
            axisRatio = juce::jlimit(0.018f, 1.0f, axisRatio);
            state.mid = mid / norm;
            state.side = side / norm;
            state.inverseMinorVariance = 1.0f / (axisRatio * axisRatio);
            state.weight = juce::jmax(0.0f, weight);
            return state;
        };

        // Current telemetry dominates; three real older frames provide subtle
        // motion persistence without introducing additional contour edges.
        std::array<DensityState, 4> densityStates {
            makeDensityState(displayedPcaMid, displayedPcaSide,
                             displayedPcaAxisRatio, 1.0f),
            makeDensityState(pcaTrail[2].principalMid,
                             pcaTrail[2].principalSide,
                             pcaTrail[2].axisRatio,
                             0.10f * pcaTrail[2].life * pcaTrail[2].life),
            makeDensityState(pcaTrail[5].principalMid,
                             pcaTrail[5].principalSide,
                             pcaTrail[5].axisRatio,
                             0.055f * pcaTrail[5].life * pcaTrail[5].life),
            makeDensityState(pcaTrail[9].principalMid,
                             pcaTrail[9].principalSide,
                             pcaTrail[9].axisRatio,
                             0.025f * pcaTrail[9].life * pcaTrail[9].life)
        };
        float densityWeightSum = 0.0f;
        for (const auto& state : densityStates)
            densityWeightSum += state.weight;
        const float inverseDensityWeight
            = 1.0f / juce::jmax(1.0f, densityWeightSum);

        const float cloudHalfWidth = majorRadius * pcaSideDisplayScale * 1.22f;
        const float cloudDepth = majorRadius * pcaMidDisplayScale * 1.22f;
        // Reveal a restrained part of the same covariance disc behind the
        // speaker aperture. This is one continuous M/S projection, not a
        // second halo or a claim that stereo forms a 360-degree sound field.
        constexpr float rearDiscFraction = 0.34f;
        const float rearDepth = cloudDepth * rearDiscFraction;
        auto cloudBounds = juce::Rectangle<float>(
            cloudOrigin.x - cloudHalfWidth, cloudOrigin.y - rearDepth,
            cloudHalfWidth * 2.0f,
            cloudDepth + rearDepth).getSmallestIntegerContainer();
        cloudBounds = cloudBounds.getIntersection(juce::Rectangle<int>(
            0, 0, getWidth(), juce::roundToInt(fieldHeight)));

        if (! cloudBounds.isEmpty())
        {
            juce::Image densityImage(juce::Image::ARGB,
                                     cloudBounds.getWidth(),
                                     cloudBounds.getHeight(), true);
            juce::Image::BitmapData pixels(
                densityImage, juce::Image::BitmapData::writeOnly);
            const auto cloudColour = juce::Colour(0xFFD43B18);
            constexpr std::array<int, 16> bayer4x4 {
                 0,  8,  2, 10,
                12,  4, 14,  6,
                 3, 11,  1,  9,
                15,  7, 13,  5
            };
            const auto smoothStep = [] (float low, float high, float value)
            {
                const float t = juce::jlimit(
                    0.0f, 1.0f, (value - low) / (high - low));
                return t * t * (3.0f - 2.0f * t);
            };

            for (int y = 0; y < cloudBounds.getHeight(); ++y)
            {
                const float screenY = static_cast<float>(cloudBounds.getY() + y)
                                    + 0.5f;
                const float displayMid = (screenY - cloudOrigin.y)
                    / (majorRadius * pcaMidDisplayScale);
                if (displayMid <= -rearDiscFraction)
                    continue;

                const float hemisphereFade = smoothStep(
                    -rearDiscFraction, 0.035f, displayMid);

                for (int x = 0; x < cloudBounds.getWidth(); ++x)
                {
                    const float screenX = static_cast<float>(cloudBounds.getX() + x)
                                        + 0.5f;
                    const float side = -(screenX - cloudOrigin.x)
                        / (majorRadius * pcaSideDisplayScale);
                    float density = 0.0f;

                    for (const auto& state : densityStates)
                    {
                        if (state.weight <= 0.0f)
                            continue;
                        const float primary = displayMid * state.mid
                                            + side * state.side;
                        const float secondary = -displayMid * state.side
                                              + side * state.mid;
                        const float distanceSquared = primary * primary
                            + secondary * secondary
                                * state.inverseMinorVariance;
                        const float radius = std::sqrt(distanceSquared);
                        const float edgeFade = 1.0f - smoothStep(
                            0.84f, 1.18f, radius);
                        density += state.weight
                            * std::exp(-1.45f * distanceSquared) * edgeFade;
                    }

                    density = juce::jlimit(
                        0.0f, 1.0f, density * inverseDensityWeight);
                    float alpha = pcaFieldOpacity * pcaVisibility
                                * density * hemisphereFade;
                    if (alpha <= 0.001f)
                        continue;

                    const int pattern = bayer4x4[static_cast<size_t>(
                        ((cloudBounds.getY() + y) & 3) * 4
                            + ((cloudBounds.getX() + x) & 3))];
                    alpha = juce::jlimit(
                        0.0f, 1.0f,
                        alpha + (static_cast<float>(pattern) - 7.5f)
                            / (16.0f * 255.0f));
                    pixels.setPixelColour(x, y, cloudColour.withAlpha(alpha));
                }
            }

            g.drawImageAt(densityImage, cloudBounds.getX(), cloudBounds.getY());
        }

    }

    drawLiveHalo(g, leftSource, 25.0f * scale, displayedLiveLeft);
    drawLiveHalo(g, rightSource, 25.0f * scale, displayedLiveRight);

    // Configured XTC geometry is a separate overlay on top of the measured
    // covariance density. It never clips, steers, or supplies field boundaries.
    g.setColour(Theme::Colors::Rail().withAlpha(0.56f));
    g.drawLine({ leftSource, listener }, 0.95f);
    g.drawLine({ rightSource, listener }, 0.95f);

    const float alphaNorm = juce::jlimit(0.0f, 1.0f,
        (displayedAlpha - PluginParameters::xtcIldAlphaMin)
            / (PluginParameters::xtcIldAlphaMax - PluginParameters::xtcIldAlphaMin));
    const float bend = (8.0f + 13.0f * alphaNorm) * scale;
    const auto leftCancellation = makeCancellationPath(
        leftSource, listener + juce::Point<float>(4.0f * scale, 0.0f), -bend);
    const auto rightCancellation = makeCancellationPath(
        rightSource, listener + juce::Point<float>(-4.0f * scale, 0.0f), bend);

    g.setColour(Theme::Colors::Primary().withAlpha(0.36f));
    const juce::PathStrokeType cancellationStroke(0.75f + 0.30f * alphaNorm,
                                                   juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded);
    g.strokePath(leftCancellation, cancellationStroke);
    g.strokePath(rightCancellation, cancellationStroke);
    drawCancellationMarkers(g, leftCancellation, displayedItdUs, displayedIldDb);
    drawCancellationMarkers(g, rightCancellation, displayedItdUs, displayedIldDb);

    if (pcaVisibility > 0.002f)
    {
        // A separate listener-facing M/S cue. It does not define the speaker-side
        // PCA density and is not presented as a physical source arrow.
        float confidenceAlpha = juce::jlimit(
            0.0f, 1.0f, (displayedPcaConfidence - 0.08f) / 0.42f);
        confidenceAlpha = confidenceAlpha * confidenceAlpha
                        * (3.0f - 2.0f * confidenceAlpha);
        const auto listenerCue = makeListenerDirectionPath(
            scope, displayedPcaMid, displayedPcaSide);
        g.setColour(Theme::Colors::PrimaryDark().withAlpha(
            listenerCueOpacity * pcaVisibility * confidenceAlpha));
        g.strokePath(listenerCue, juce::PathStrokeType(
            listenerCueStrokeWidth, juce::PathStrokeType::curved,
            juce::PathStrokeType::rounded));
    }

    drawSourceMarker(g, leftSource, listener, scale);
    drawSourceMarker(g, rightSource, listener, scale);
    drawOriginReticle(g, listener, scale);

}
