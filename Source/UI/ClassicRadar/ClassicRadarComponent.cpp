#include "ClassicRadarComponent.h"

#include "../../Parameters.h"
#include "../../PluginProcessor.h"
#include "../../Telemetry/NatAmbioTelemetry.h"
#include "../../Telemetry/PcaPresentationTiming.h"
#include "../Theme.h"
#include "ClassicRadarGeometry.h"

#include <algorithm>
#include <cmath>

namespace
{
juce::Point<float> toJuce(natambio::ui::RadarPoint point) noexcept
{
    return { point.x, point.y };
}

natambio::ui::XtcRadarGeometry makeFrontFieldGeometry(float width,
                                                       float height,
                                                       float azimuthDegrees) noexcept
{
    width = std::max(1.0f, std::isfinite(width) ? width : 1.0f);
    height = std::max(1.0f, std::isfinite(height) ? height : 1.0f);
    azimuthDegrees = std::clamp(std::isfinite(azimuthDegrees) ? azimuthDegrees : 20.0f,
                                0.0f, 80.0f);
    const float baselineMargin = juce::jlimit(31.0f, 42.0f, height * 0.16f);
    const float originInset = juce::jlimit(11.0f, 18.0f, height * 0.055f);
    const natambio::ui::RadarPoint listener {
        width * 0.5f, height - baselineMargin - originInset
    };
    // The instrument owns its complete field, so use nearly all available
    // width while retaining a small lane for the SIDE legends.
    // The external section header already provides the title lane in Radar 2.
    // Eighteen pixels still clears the MID legend while allowing the field to
    // use its available width instead of looking like a small dial in a large
    // module.
    const float radius = std::max(8.0f, std::min(width * 0.48f, listener.y - 18.0f));
    const float radians = azimuthDegrees * juce::MathConstants<float>::pi / 180.0f;
    const float sourceDistance = radius * 0.86f;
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

juce::Path makeFrontArc(juce::Point<float> centre, float radius)
{
    juce::Path path;
    constexpr int segments = 72;
    for (int i = 0; i <= segments; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(segments);
        const float angle = -juce::MathConstants<float>::halfPi
                          + norm * juce::MathConstants<float>::pi;
        const auto point = centre + juce::Point<float>(std::sin(angle) * radius,
                                                       -std::cos(angle) * radius);
        if (i == 0) path.startNewSubPath(point);
        else path.lineTo(point);
    }
    return path;
}

juce::Path makeFrontFace(juce::Point<float> centre, float radius)
{
    auto path = makeFrontArc(centre, radius);
    const float inset = juce::jlimit(11.0f, 18.0f, radius * 0.075f);
    path.lineTo(centre.x + radius, centre.y + inset);
    path.lineTo(centre.x - radius, centre.y + inset);
    path.closeSubPath();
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
        const float alpha = juce::jlimit(0.16f, 0.82f,
            0.90f * std::pow(attenuation, static_cast<float>(i) * 0.18f));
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

void drawFrontFieldLabels(juce::Graphics& g,
                          juce::Point<float> centre,
                          float radius,
                          bool showTitle)
{
    g.setColour(Theme::Colors::TextTertiary());

    auto headingFont = Theme::Typography::makeFont(9.5f);
    headingFont.setExtraKerningFactor(0.08f);
    g.setFont(headingFont);
    if (showTitle)
        g.drawText("NAE PCA FIELD", juce::Rectangle<float>(centre.x - 60.0f, 0.0f,
                                                           120.0f, 13.0f).toNearestInt(),
                   juce::Justification::centred, false);

    auto scaleFont = Theme::Typography::makeFont(8.5f);
    scaleFont.setExtraKerningFactor(0.025f);
    g.setFont(scaleFont);
    const float arcTop = centre.y - radius;
    g.drawText("MID", juce::Rectangle<float>(centre.x - 28.0f, arcTop - 16.0f,
                                              56.0f, 14.0f).toNearestInt(),
               juce::Justification::centred, false);
    const float baselineY = centre.y + juce::jlimit(11.0f, 18.0f, radius * 0.075f);
    g.drawText(juce::String::charToString(0x2212) + "SIDE",
               juce::Rectangle<float>(centre.x - radius + 4.0f, baselineY + 1.0f,
                                      44.0f, 14.0f).toNearestInt(),
               juce::Justification::centredLeft, false);
    g.drawText("+SIDE",
               juce::Rectangle<float>(centre.x + radius - 48.0f, baselineY + 1.0f,
                                      44.0f, 14.0f).toNearestInt(),
               juce::Justification::centredRight, false);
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

void drawMidSideGauge(juce::Graphics& g,
                      juce::Rectangle<float> area,
                      float sideEnergyShare,
                      float activity)
{
    sideEnergyShare = juce::jlimit(0.0f, 1.0f, sideEnergyShare);
    activity = juce::jlimit(0.0f, 1.0f, activity);

    auto font = Theme::Typography::makeFont(8.5f);
    font.setExtraKerningFactor(0.025f);
    g.setFont(font);
    g.setColour(Theme::Colors::TextTertiary());

    const float labelWidth = 34.0f;
    g.drawText("MID", area.removeFromLeft(labelWidth).toNearestInt(),
               juce::Justification::centredLeft, false);
    g.drawText("SIDE", area.removeFromRight(labelWidth).toNearestInt(),
               juce::Justification::centredRight, false);

    auto rail = area.reduced(5.0f, 0.0f).withSizeKeepingCentre(area.getWidth() - 10.0f, 2.0f);
    g.setColour(Theme::Colors::Outline().withAlpha(0.68f));
    g.fillRoundedRectangle(rail, 1.0f);

    const float x = rail.getX() + rail.getWidth() * sideEnergyShare;
    const float markerAlpha = 0.16f + 0.84f * std::sqrt(activity);
    g.setColour(Theme::Colors::Primary().withAlpha(markerAlpha));
    g.fillRoundedRectangle(x - 1.5f, rail.getCentreY() - 6.0f,
                           3.0f, 12.0f, 1.5f);
}

juce::Path makePcaEllipse(juce::Point<float> centre,
                          float majorRadius,
                          float axisRatio,
                          float principalMid,
                          float principalSide)
{
    const float norm = std::hypot(principalMid, principalSide);
    if (!std::isfinite(norm) || norm < 1.0e-6f)
        return {};
    principalMid /= norm;
    principalSide /= norm;
    axisRatio = juce::jlimit(0.018f, 1.0f, axisRatio);
    // Display +Side (L-R) toward the listener's left. This mirrors only the
    // visual projection so hard-left and hard-right material lean the way the
    // listener hears them; the PCA values themselves remain unchanged.
    const auto major = juce::Point<float>(-principalSide, -principalMid) * majorRadius;
    const auto minor = juce::Point<float>(-principalMid, principalSide)
                     * (majorRadius * axisRatio);
    juce::Path path;
    constexpr int segments = 128;
    for (int i = 0; i <= segments; ++i)
    {
        const float phase = juce::MathConstants<float>::twoPi
                          * static_cast<float>(i) / static_cast<float>(segments);
        const auto point = centre + major * std::cos(phase) + minor * std::sin(phase);
        if (i == 0) path.startNewSubPath(point); else path.lineTo(point);
    }
    path.closeSubPath();
    return path;
}

juce::Path makeSpectralActivityContour(
    juce::Point<float> centre,
    float majorRadius,
    float axisRatio,
    float principalMid,
    float principalSide,
    const std::array<float, natambio::metering::LiveStereoSpectrum::bandCount>& activityBands)
{
    const float norm = std::hypot(principalMid, principalSide);
    if (!std::isfinite(norm) || norm < 1.0e-6f)
        return {};
    principalMid /= norm;
    principalSide /= norm;
    axisRatio = juce::jlimit(0.018f, 1.0f, axisRatio);
    const auto major = juce::Point<float>(-principalSide, -principalMid) * majorRadius;
    const auto minor = juce::Point<float>(-principalMid, principalSide)
                     * (majorRadius * axisRatio);

    float activityMean = 0.0f;
    for (const float level : activityBands)
        activityMean += level;
    activityMean /= static_cast<float>(activityBands.size());

    constexpr int lastBand = natambio::metering::LiveStereoSpectrum::bandCount - 1;
    constexpr int segments = lastBand * 2;
    const auto contrastedLevel = [lastBand] (const auto& bands,
                                              float mean,
                                              int band) noexcept
    {
        float localMean = 0.0f;
        float localWeight = 0.0f;
        for (int neighbour = -2; neighbour <= 2; ++neighbour)
        {
            const int index = juce::jlimit(0, lastBand, band + neighbour);
            const float weight = neighbour == 0 ? 1.0f
                               : std::abs(neighbour) == 1 ? 0.72f : 0.38f;
            localMean += bands[static_cast<size_t>(index)] * weight;
            localWeight += weight;
        }
        localMean /= localWeight;
        const float level = bands[static_cast<size_t>(band)];
        return juce::jlimit(0.0f, 1.0f,
            0.5f + 5.2f * (level - localMean) + 0.75f * (level - mean));
    };

    std::array<juce::Point<float>, segments> points {};
    for (int i = 0; i < segments; ++i)
    {
        const float unit = static_cast<float>(i) / static_cast<float>(segments);
        const float phase = juce::MathConstants<float>::twoPi * unit;
        auto point = centre + major * std::cos(phase) + minor * std::sin(phase);

        const int band = i <= lastBand ? i : segments - i;
        const float contrasted = contrastedLevel(activityBands, activityMean, band);

        auto radial = point - centre;
        const float radialLength = radial.getDistanceFromOrigin();
        if (radialLength > 1.0e-4f)
        {
            const float displacement = radialLength * (-0.08f + 0.16f * contrasted);
            point += radial * (displacement / radialLength);
        }
        points[static_cast<size_t>(i)] = point;
    }

    // Closed, slightly tensioned Catmull-Rom converted to cubic Beziers. This
    // rounds band-to-band corners without erasing the measured spectral shape.
    juce::Path path;
    path.startNewSubPath(points[0]);
    constexpr float tangentScale = 0.70f / 6.0f;
    for (int i = 0; i < segments; ++i)
    {
        const auto& p0 = points[static_cast<size_t>((i + segments - 1) % segments)];
        const auto& p1 = points[static_cast<size_t>(i)];
        const auto& p2 = points[static_cast<size_t>((i + 1) % segments)];
        const auto& p3 = points[static_cast<size_t>((i + 2) % segments)];
        const auto control1 = p1 + (p2 - p0) * tangentScale;
        const auto control2 = p2 - (p3 - p1) * tangentScale;
        path.cubicTo(control1, control2, p2);
    }
    path.closeSubPath();
    return path;
}
} // namespace

ClassicRadarComponent::ClassicRadarComponent(PluginProcessor& p)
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
        "Visual depth ballistics only. Zero milliseconds shows raw aligned PCA depth.");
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

ClassicRadarComponent::~ClassicRadarComponent()
{
    stopTimer();
}

void ClassicRadarComponent::updateResponseValueLabel()
{
    const int milliseconds = juce::roundToInt(responseSlider.getValue());
    responseValueLabel.setText(milliseconds == 0 ? "RAW"
                                                  : juce::String(milliseconds) + " ms",
                               juce::dontSendNotification);
}

float ClassicRadarComponent::loadOr(const std::atomic<float>* value, float fallback) noexcept
{
    if (value == nullptr)
        return fallback;

    const float loaded = value->load(std::memory_order_relaxed);
    return std::isfinite(loaded) ? loaded : fallback;
}

bool ClassicRadarComponent::easeTowards(float& current, float target) noexcept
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

bool ClassicRadarComponent::smoothTowards(float& current, float target,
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

float ClassicRadarComponent::gainToDisplay(float gain) noexcept
{
    if (! std::isfinite(gain) || gain <= 0.001f)
        return 0.0f;

    const float db = 20.0f * std::log10(gain);
    return juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
}

void ClassicRadarComponent::clearPcaTrail() noexcept
{
    pcaTrail = {};
}

void ClassicRadarComponent::clearPcaPresentationQueue() noexcept
{
    pendingPcaHead = 0;
    pendingPcaCount = 0;
    previousPresentedPca = {};
    presentedPca = {};
    lastQueuedPcaWriterSessionId = 0;
    lastQueuedPcaGeneration = 0;
    lastQueuedPcaActive = false;
}

void ClassicRadarComponent::enqueuePcaSnapshot(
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
            previousPresentedPca = {};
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

bool ClassicRadarComponent::presentDuePcaSnapshots(
    std::uint64_t renderedSampleCount) noexcept
{
    bool advanced = false;
    while (pendingPcaCount > 0)
    {
        const auto& front = pendingPcaSnapshots[pendingPcaHead];
        if (! natambio::telemetry::pcaPresentationIsDue(
                renderedSampleCount, front.presentationSampleCount))
            break;

        previousPresentedPca = presentedPca;
        presentedPca = front;
        pendingPcaHead = (pendingPcaHead + 1) % pcaQueueCapacity;
        --pendingPcaCount;
        advanced = true;
    }
    return advanced;
}

float ClassicRadarComponent::makeCentredDepthExtent() const noexcept
{
    const auto extentFor = [] (const PluginProcessor::RealtimePcaVisualization& value) {
        return natambio::ui::makeDiffuseDepthExtent(
            value.eigenvaluePrimary, value.eigenvalueSecondary);
    };

    if (! presentedPca.valid || ! presentedPca.active)
        return 0.0f;

    if (! previousPresentedPca.valid
        || previousPresentedPca.writerSessionId != presentedPca.writerSessionId
        || previousPresentedPca.presentationSampleCount
            >= presentedPca.presentationSampleCount
        || pendingPcaCount == 0)
        return extentFor(presentedPca);

    const auto& next = pendingPcaSnapshots[pendingPcaHead];
    if (! next.valid || next.writerSessionId != presentedPca.writerSessionId
        || next.presentationSampleCount <= presentedPca.presentationSampleCount)
        return extentFor(presentedPca);

    // The current telemetry stream presents complete PCA windows at their
    // declared audible sample. Scope uses that same discrete presentation;
    // keep the Classic Radar view on the identical timeline rather than
    // reconstructing the retired three-window interpolation helper here.
    juce::ignoreUnused(next);
    return extentFor(presentedPca);
}

bool ClassicRadarComponent::updatePcaTrail(bool addContour) noexcept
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

void ClassicRadarComponent::timerCallback()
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
    bool sampleAdvanced = false;
    if (polledLive.valid)
    {
        const bool sessionChanged = lastWriterSessionId != 0
            && polledLive.writerSessionId != lastWriterSessionId;
        const bool sampleCounterRestarted = lastRenderedSampleCount != 0
            && polledLive.renderedSampleCount < lastRenderedSampleCount;
        if (sessionChanged || sampleCounterRestarted)
            clearPcaTrail();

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
    const bool pcaActivityChanged = lastQueuedPcaGeneration != 0
        && incomingPca.valid
        && incomingPca.active != lastQueuedPcaActive;
    if (pcaSessionChanged || pcaRestarted || (! transportFresh && liveTransportFresh)
        || (pcaActivityChanged && ! incomingPca.active))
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
            || incomingPca.generation != lastQueuedPcaGeneration
            || pcaActivityChanged);
    if (incomingPcaAdvanced)
        enqueuePcaSnapshot(incomingPca);
    if (polledPca.valid)
    {
        lastQueuedPcaWriterSessionId = incomingPca.writerSessionId;
        lastQueuedPcaGeneration = incomingPca.generation;
        lastQueuedPcaActive = incomingPca.active;
    }

    const bool pcaAdvanced = live.valid
        && presentDuePcaSnapshots(live.renderedSampleCount);
    const auto& pca = presentedPca;
    const float responseMs = static_cast<float>(responseSlider.getValue());
    const float targetRadialExtent = pca.valid && pca.active && transportFresh
        ? (responseMs <= 0.0f
            ? natambio::ui::makeDiffuseDepthExtent(
                pca.eigenvaluePrimary, pca.eigenvalueSecondary)
            : makeCentredDepthExtent())
        : 0.0f;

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
    changed |= smoothTowards(displayedPcaMid, targetPcaMid, 0.188f, 0.128f);
    changed |= smoothTowards(displayedPcaSide, targetPcaSide, 0.188f, 0.128f);
    const float pcaNorm = std::hypot(displayedPcaMid, displayedPcaSide);
    if (pcaNorm > 1.0e-6f)
    {
        displayedPcaMid /= pcaNorm;
        displayedPcaSide /= pcaNorm;
    }
    changed |= smoothTowards(displayedPcaAxisRatio, targetPcaRatio, 0.175f, 0.106f);
    changed |= smoothTowards(displayedPcaOpacity, targetPcaOpacity, 0.238f, 0.084f);
    changed |= smoothTowards(displayedPcaConfidence,
                             transportFresh ? targetPcaConfidence : 0.0f,
                             0.151f, 0.051f);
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
    const float responseCoefficient
        = natambio::telemetry::visualBallisticsCoefficient(responseMs, 60.0f);
    if (responseCoefficient >= 0.9999f)
    {
        if (std::abs(displayedRadialExtent - targetRadialExtent) >= 0.001f)
        {
            displayedRadialExtent = targetRadialExtent;
            changed = true;
        }
    }
    else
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

void ClassicRadarComponent::resized()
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

void ClassicRadarComponent::mouseDown(const juce::MouseEvent& event)
{
    const float componentHeight = static_cast<float>(getHeight());
    const float controlsHeight = juce::jlimit(64.0f, 68.0f, componentHeight * 0.22f);
    const float fieldHeight = juce::jmax(80.0f, componentHeight - controlsHeight);
    const auto geometry = makeFrontFieldGeometry(static_cast<float>(getWidth()),
                                                 fieldHeight, displayedAzimuth);
    const auto listener = toJuce(geometry.listener);
    const float hitRadius = juce::jmax(16.0f, geometry.radius * 0.14f);
    if (event.position.getDistanceFrom(listener) <= hitRadius && onListenerClicked)
        onListenerClicked();
}

void ClassicRadarComponent::paint(juce::Graphics& g)
{
    g.fillAll(Theme::Colors::Surface());

    const float componentWidth = static_cast<float>(getWidth());
    const float componentHeight = static_cast<float>(getHeight());
    // Reserve a measured lower register for the readout and response control.
    // It grows only slightly with the host view, leaving the radar dominant.
    const float controlsHeight = juce::jlimit(64.0f, 68.0f, componentHeight * 0.22f);
    const float fieldHeight = juce::jmax(80.0f, componentHeight - controlsHeight);

    // Draw the fixed field as vectors at the peer's native device scale.  A
    // logical-resolution image cache is visibly soft in hosts that embed the
    // VST3 view at 125% or 150% DPI.
    const auto staticGeometry = makeFrontFieldGeometry(
        componentWidth, fieldHeight, 20.0f);
    const auto staticCentre = toJuce(staticGeometry.listener);
    const float staticRadius = staticGeometry.radius;
    const auto staticFace = makeFrontFace(staticCentre, staticRadius);
    auto staticShadow = staticFace;
    staticShadow.applyTransform(juce::AffineTransform::translation(0.0f, 3.0f));
    g.setColour(juce::Colours::black.withAlpha(0.13f));
    g.fillPath(staticShadow);

    juce::ColourGradient faceGradient(Theme::Colors::ValueSurface(),
                                      { staticCentre.x, staticCentre.y - staticRadius },
                                      Theme::Colors::CreamShadow(),
                                      { staticCentre.x, staticCentre.y }, false);
    g.setGradientFill(faceGradient);
    g.fillPath(staticFace);
    g.setColour(Theme::Colors::Outline().withAlpha(0.95f));
    g.strokePath(staticFace, juce::PathStrokeType(
        1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(juce::Colours::white.withAlpha(0.75f));
    g.strokePath(makeFrontArc(staticCentre, staticRadius - 2.0f),
                 juce::PathStrokeType(1.0f));

    g.setColour(Theme::Colors::Outline().withAlpha(0.52f));
    for (float fraction : { 0.30f, 0.54f, 0.77f })
    {
        const float ringRadius = staticRadius * fraction;
        g.strokePath(makeFrontArc(staticCentre, ringRadius), juce::PathStrokeType(1.0f));
    }

    g.setColour(Theme::Colors::Hairline().withAlpha(0.85f));
    g.drawLine(staticCentre.x, staticCentre.y - staticRadius,
               staticCentre.x, staticCentre.y, 1.0f);

    const auto geometry = makeFrontFieldGeometry(
        componentWidth, fieldHeight, displayedAzimuth);
    const auto listener = toJuce(geometry.listener);
    const auto leftSource = toJuce(geometry.leftSource);
    const auto rightSource = toJuce(geometry.rightSource);
    const float scale = juce::jlimit(0.72f, 1.2f, geometry.radius / 110.0f);

    // PCA controls orientation and axis ratio. A separately calibrated,
    // measured RMS/crest extent controls overall reach, so ordinary programme
    // material does not falsely appear pinned to the outside of the field.
    const float liveActivity = std::max(displayedLiveLeft, displayedLiveRight);
    const float pcaVisibility = displayedPcaOpacity
        * (0.30f + 0.70f * std::sqrt(juce::jlimit(0.0f, 1.0f, liveActivity)));

    drawLiveHalo(g, leftSource, 25.0f * scale,
                 displayedLiveLeft);
    drawLiveHalo(g, rightSource, 25.0f * scale,
                 displayedLiveRight);

    if (pcaVisibility > 0.002f)
    {
        const auto face = makeFrontFace(listener, geometry.radius - 1.5f);
        g.saveState();
        g.reduceClipRegion(face);
        const float majorRadius = geometry.radius * juce::jlimit(
            0.18f, 0.94f, displayedRadialExtent);

        const auto ellipse = makePcaEllipse(listener, majorRadius,
                                            displayedPcaAxisRatio,
                                            displayedPcaMid,
                                            displayedPcaSide);
        juce::ColourGradient energy(
            Theme::Colors::Primary().withAlpha(0.24f * pcaVisibility), listener,
            Theme::Colors::Primary().withAlpha(0.015f * pcaVisibility),
            listener + juce::Point<float>(0.0f, -majorRadius), false);
        g.setGradientFill(energy);
        g.fillPath(ellipse);

        // PCA is an unoriented axis, so use actual L/R energy as a restrained
        // perceptual cue. The glow resolves which end of the axis is audible
        // without distorting the measured covariance geometry.
        const float balanceStrength = std::abs(displayedBalance);
        if (balanceStrength > 0.01f)
        {
            const auto glowCentre = listener + juce::Point<float>(
                displayedBalance * majorRadius * 0.30f, -majorRadius * 0.30f);
            juce::ColourGradient directionalGlow(
                Theme::Colors::Primary().withAlpha(
                    0.11f * pcaVisibility * balanceStrength), glowCentre,
                Theme::Colors::Primary().withAlpha(0.0f),
                glowCentre + juce::Point<float>(majorRadius * 0.78f, 0.0f), true);
            g.setGradientFill(directionalGlow);
            g.fillPath(ellipse);
        }

        const auto spectrum = makeSpectralActivityContour(
            listener, majorRadius, displayedPcaAxisRatio,
            displayedPcaMid, displayedPcaSide,
            displayedSpectrumActivity);
        g.setColour(Theme::Colors::PrimaryDark().withAlpha(0.90f * pcaVisibility));
        g.strokePath(spectrum, juce::PathStrokeType(
            1.30f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto principal = juce::Point<float>(-displayedPcaSide, -displayedPcaMid)
                             * majorRadius;
        float confidenceAlpha = juce::jlimit(
            0.0f, 1.0f, (displayedPcaConfidence - 0.08f) / 0.42f);
        confidenceAlpha = confidenceAlpha * confidenceAlpha * (3.0f - 2.0f * confidenceAlpha);
        g.setColour(Theme::Colors::Primary().withAlpha(
            0.30f * pcaVisibility * confidenceAlpha));
        g.drawLine({ listener - principal, listener + principal }, 0.85f);
        g.restoreState();
    }

    g.setColour(Theme::Colors::Rail().withAlpha(0.62f));
    g.drawLine({ leftSource, listener }, 1.05f);
    g.drawLine({ rightSource, listener }, 1.05f);

    const float alphaNorm = juce::jlimit(0.0f, 1.0f,
        (displayedAlpha - PluginParameters::xtcIldAlphaMin)
            / (PluginParameters::xtcIldAlphaMax - PluginParameters::xtcIldAlphaMin));
    const float bend = (8.0f + 13.0f * alphaNorm) * scale;
    const auto leftCancellation = makeCancellationPath(
        leftSource, listener + juce::Point<float>(4.0f * scale, 0.0f), -bend);
    const auto rightCancellation = makeCancellationPath(
        rightSource, listener + juce::Point<float>(-4.0f * scale, 0.0f), bend);

    g.setColour(Theme::Colors::Primary().withAlpha(0.76f));
    const juce::PathStrokeType cancellationStroke(1.2f + 0.8f * alphaNorm,
                                                   juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded);
    g.strokePath(leftCancellation, cancellationStroke);
    g.strokePath(rightCancellation, cancellationStroke);
    drawCancellationMarkers(g, leftCancellation, displayedItdUs, displayedIldDb);
    drawCancellationMarkers(g, rightCancellation, displayedItdUs, displayedIldDb);

    drawSourceMarker(g, leftSource, listener, scale);
    drawSourceMarker(g, rightSource, listener, scale);
    drawOriginReticle(g, listener, scale);

    const float gaugeWidth = juce::jmin(componentWidth * 0.68f,
                                        geometry.radius * 1.46f);
    const juce::Rectangle<float> gaugeArea(
        listener.x - gaugeWidth * 0.5f,
        fieldHeight - 11.0f,
        gaugeWidth, 18.0f);
    drawMidSideGauge(g, gaugeArea, displayedSpread,
                     std::max(displayedLiveLeft, displayedLiveRight));

    // Text is deliberately drawn into the host surface rather than the cached
    // instrument layer, so fractional Windows DPI scaling cannot soften it.
    drawFrontFieldLabels(g, listener, geometry.radius, showFieldTitle);

}
