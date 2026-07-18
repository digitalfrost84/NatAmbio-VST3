#include "DSPStatsComponent.h"
#include "../../PluginProcessor.h"
#include "../Theme.h"

#include <algorithm>
#include <cmath>

//==============================================================================
namespace
{
    constexpr std::array<const char*, DSPStatsComponent::kNumRows> kRowNames
        { "SR", "BLOCK", "CPU", "OVR", "XRUN" };

    constexpr int kSrRow = 0;
    constexpr int kOvrRow = 3;
    constexpr int kXrunRow = 4;
    constexpr double kSampleRateMin = 8000.0;
    constexpr double kSampleRateMax = 384000.0;

    // VU-style ballistics: at 60 Hz, this reaches ~99% of a step change in
    // 300 ms. Attack and release intentionally match.
    constexpr float kVuBallisticsCoeff = 0.226f;
    constexpr float kPeakReleaseCoeff  = 0.018f;
    constexpr float kMeterSnapEpsilon  = 0.001f;
    constexpr int kPeakHoldTicks = 18;
    constexpr int kNumericRefreshDivider = 6; // 10 Hz text on the 60 Hz meter timer.

    float componentScale(const juce::Component& c)
    {
        return juce::jmax(1.0f, juce::Component::getApproximateScaleFactorForComponent(&c));
    }

    float snap(float value, float scale) { return std::round(value * scale) / scale; }

    juce::Rectangle<float> snapRect(juce::Rectangle<float> r, float scale)
    {
        const auto x = snap(r.getX(), scale);
        const auto y = snap(r.getY(), scale);
        const auto right = snap(r.getRight(), scale);
        const auto bottom = snap(r.getBottom(), scale);
        return { x, y, right - x, bottom - y };
    }

    juce::String formatDb(float db)
    {
        db = std::isfinite(db)
            ? juce::jlimit(OvrMeterState::silenceDb(), OvrMeterState::displayMaxDb(), db)
            : OvrMeterState::silenceDb();
        const auto rounded = std::round(db * 10.0f) / 10.0f;
        return (rounded > 0.0f ? "+" : "") + juce::String(rounded, 1) + " dB";
    }

    juce::Font controlLabelFont(float height)
    {
        return Theme::Typography::makeFont(height, juce::Font::bold);
    }
}

//==============================================================================
DSPStatsComponent::DSPStatsComponent(PluginProcessor& p) : processor(p)
{
    // JUCE 8 Direct2D optimisation: opaque components bypass alpha blending
    // and are never composited against the parent, eliminating jitter.
    setOpaque(true);
    startTimerHz(60);
}

void DSPStatsComponent::setCompactMode(bool shouldBeCompact)
{
    if (compactMode == shouldBeCompact)
        return;

    compactMode = shouldBeCompact;
    computeLayout();
    repaint();
}

//==============================================================================
void DSPStatsComponent::resized()
{
    computeLayout();
}

void DSPStatsComponent::computeLayout()
{
    auto area = getLocalBounds();

    // ── Heading strip ("DSP") ────────────────────────────────────────────
    if (compactMode)
    {
        layout.title = {};
        area.reduce(0, 2);
    }
    else
    {
        layout.title = area.removeFromTop(18);
        area.removeFromTop(16);
    }

    // ── Column proportions (relational, no magic offsets in paint) ───────
    const int labelW = compactMode ? 42 : 52;   // Longest label width.
    const int valueW = compactMode ? 64 : 70;   // "48.0 kHz"
    const int gap     = compactMode ? 4 : 6;

    layout.meterLeft  = area.getX() + labelW + gap + valueW + gap;
    layout.meterWidth = juce::jmax(40, area.getRight() - layout.meterLeft);

    // ── Scale header row (-60 .. 0) sits directly above the meter column ──
    // ── Six evenly-pitched rows ──────────────────────────────────────────
    const int rowH = juce::jmax(compactMode ? 18 : 22, area.getHeight() / kNumRows);
    for (int i = 0; i < kNumRows; ++i)
    {
        auto row = area.removeFromTop(rowH);
        auto r = row;

        layout.labelCol[(size_t) i] = r.removeFromLeft(labelW);
        r.removeFromLeft(gap);
        layout.valueCol[(size_t) i] = r.removeFromLeft(valueW);

        layout.meterCol[(size_t) i] = juce::Rectangle<int>(
            layout.meterLeft, row.getCentreY() - 4, layout.meterWidth, 8);
    }
}

//==============================================================================
void DSPStatsComponent::paint(juce::Graphics& g)
{
    // Opaque fill guarantees a clean backing surface.
    g.fillAll(Theme::Colors::Surface());

    const auto scale = componentScale(*this);

    // Draw directly into the host surface. Caching these labels into an image
    // made the DSP block softer than the rest of the UI in some VST hosts.
    if (!layout.title.isEmpty())
    {
        g.setColour(Theme::Colors::Ink());
        g.setFont(controlLabelFont(11.5f));
        g.drawText("DSP", layout.title, juce::Justification::centredLeft, false);

        const float underlineY = snap((float) layout.title.getBottom() + 4.0f, scale);
        g.setColour(Theme::Colors::Ink().withAlpha(0.55f));
        g.drawLine(0.0f, underlineY, (float) getWidth(), underlineY, 1.0f);
    }

    for (int i = 0; i < kNumRows; ++i)
    {
        const auto meter = layout.meterCol[(size_t) i].toFloat();

        g.setColour(Theme::Colors::Surface2());
        g.fillRect(snapRect(meter, scale));

        g.setColour(Theme::Colors::Outline());
        g.drawRect(snapRect(meter, scale), 1.0f);

        g.setColour(Theme::Colors::Hairline());
        for (float norm : { 0.4f, 0.8f })
        {
            const float tx = snap(meter.getX() + norm * meter.getWidth(), scale);
            g.drawLine(tx, meter.getY(), tx, meter.getBottom(), 1.0f);
        }
    }

    g.setColour(Theme::Colors::Ink());
    g.setFont(controlLabelFont(10.5f));
    for (int i = 0; i < kNumRows; ++i)
        g.drawText(kRowNames[(size_t) i], layout.labelCol[(size_t) i],
                   juce::Justification::centredLeft, false);

    // ── Monospaced numeric values (charcoal) ─────────────────────────────
    g.setFont(Theme::Typography::getMonoFont(11.0f));
    for (int i = 0; i < kNumRows; ++i)
    {
        const bool warningRow = i == kXrunRow && values[(size_t) i].getLargeIntValue() > 0;
        g.setColour(warningRow ? Theme::Colors::Error() : Theme::Colors::Charcoal());
        g.drawText(values[(size_t) i], layout.valueCol[(size_t) i],
                   juce::Justification::centredLeft, false);

        if (warningRow)
        {
            g.setFont(controlLabelFont(10.5f));
            g.drawText(kRowNames[(size_t) i], layout.labelCol[(size_t) i],
                       juce::Justification::centredLeft, false);
            g.setFont(Theme::Typography::getMonoFont(11.0f));
        }
    }

    // ── Meter fills + end markers ────────────────────────────────────────
    for (int i = 0; i < kNumRows; ++i)
    {
        const auto meter = layout.meterCol[(size_t) i].toFloat().reduced(1.0f);
        const auto fill  = juce::jlimit(0.0f, 1.0f, displayMeters[(size_t) i]);
        const auto peak  = juce::jlimit(0.0f, 1.0f, peakMeters[(size_t) i]);
        const bool latchedOvrMarker = i == kOvrRow && overPeakLatched;
        const auto peakColour = latchedOvrMarker ? Theme::Colors::Error() : Theme::Colors::Primary();

        if (fill > 0.0f)
        {
            g.setColour(Theme::Colors::Charcoal());
            g.fillRect(snapRect(meter.withWidth(meter.getWidth() * fill), scale));
        }

        if (peak > 0.0f)
        {
            if (!latchedOvrMarker && peak > fill + kMeterSnapEpsilon)
            {
                const float fillX = meter.getX() + meter.getWidth() * fill;
                const float peakX = meter.getX() + meter.getWidth() * peak;
                g.setColour(peakColour.withAlpha(0.55f));
                g.fillRect(snapRect(juce::Rectangle<float>(fillX, meter.getY(),
                                                           peakX - fillX, meter.getHeight()), scale));
            }

            const float markerX = meter.getX() + meter.getWidth() * peak;
            g.setColour(peakColour);
            g.fillRect(snapRect(juce::Rectangle<float>(markerX - 0.75f, meter.getY(),
                                                       1.5f, meter.getHeight()), scale));
        }
    }
}

//==============================================================================
void DSPStatsComponent::updateValues(bool refreshNumericValues)
{
    const auto diag       = processor.getRealtimeDiagnostics();
    const double sampleRate = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
    const int    blockSize  = diag.lastBlockSize > 0 ? diag.lastBlockSize : 0;
    const float  cpuPercent = diag.smoothedCpuPercent;
    const float  peak       = processor.consumePeakLevel();
    const auto   ovr        = ovrMeter.update(peak, diag.processBlockCount);
    const float  peakDb     = ovr.peakDb;
    const float  ovrDisplayDb = ovr.displayDb;
    overPeakLatched = ovr.overLatched;

    targetMeters = {
        juce::jlimit(0.0f, 1.0f,
            static_cast<float>((sampleRate - kSampleRateMin) / (kSampleRateMax - kSampleRateMin))),
        juce::jlimit(0.0f, 1.0f, (float) blockSize / 1024.0f),             // BLOCK
        juce::jlimit(0.0f, 1.0f, cpuPercent / 100.0f),                     // CPU
        OvrMeterState::meterNormForDb(peakDb),                             // OVR (-60..+10 dB)
        diag.overBudgetBlockCount > 0 ? 1.0f : 0.0f                        // XRUN
    };

    displayMeters[(size_t) kSrRow] = targetMeters[(size_t) kSrRow];
    peakMeters[(size_t) kSrRow] = targetMeters[(size_t) kSrRow];
    peakHoldTicks[(size_t) kSrRow] = 0;
    if (overPeakLatched)
    {
        peakMeters[(size_t) kOvrRow] = ovr.markerNorm;
        peakHoldTicks[(size_t) kOvrRow] = kPeakHoldTicks;
    }

    if (refreshNumericValues)
    {
        const std::array<juce::String, kNumRows> next {
            juce::String(sampleRate / 1000.0, 1) + " kHz",
            blockSize > 0 ? juce::String(blockSize) + " smp" : "-- smp",
            diag.processBlockCount > 0 ? juce::String(cpuPercent, 1) + " %" : "idle",
            formatDb(ovrDisplayDb),
            juce::String((juce::uint64) diag.overBudgetBlockCount)
        };

        for (size_t i = 0; i < next.size(); ++i)
        {
            if (next[i] != values[i])
                values[i] = next[i];
        }
    }
}

int DSPStatsComponent::rowAtPoint(juce::Point<int> point) const
{
    for (int i = 0; i < kNumRows; ++i)
    {
        auto row = layout.labelCol[(size_t) i]
            .getUnion(layout.valueCol[(size_t) i])
            .getUnion(layout.meterCol[(size_t) i].expanded(0, 8));
        if (row.contains(point))
            return i;
    }

    return -1;
}

void DSPStatsComponent::mouseDown(const juce::MouseEvent& event)
{
    const int row = rowAtPoint(event.getPosition());
    if (row == kOvrRow)
    {
        ovrMeter.clearOverLatch();
        overPeakLatched = false;
        peakMeters[(size_t) kOvrRow] = targetMeters[(size_t) kOvrRow];
        peakHoldTicks[(size_t) kOvrRow] = 0;
        repaint();
    }
    else if (row == kXrunRow)
    {
        processor.resetRealtimeOverBudgetCount();
        values[(size_t) kXrunRow] = "0";
        targetMeters[(size_t) kXrunRow] = 0.0f;
        displayMeters[(size_t) kXrunRow] = 0.0f;
        peakMeters[(size_t) kXrunRow] = 0.0f;
        peakHoldTicks[(size_t) kXrunRow] = 0;
        repaint();
    }
}

bool DSPStatsComponent::smoothMeters()
{
    bool stillAnimating = false;

    for (size_t i = 0; i < displayMeters.size(); ++i)
    {
        const float target = targetMeters[i];
        const float delta  = target - displayMeters[i];

        if (std::abs(delta) <= kMeterSnapEpsilon)
        {
            displayMeters[i] = target;
        }
        else
        {
            displayMeters[i] += delta * kVuBallisticsCoeff;
            stillAnimating = true;
        }

        if (target >= peakMeters[i])
        {
            peakMeters[i] = target;
            peakHoldTicks[i] = kPeakHoldTicks;
            continue;
        }

        if (peakHoldTicks[i] > 0)
        {
            --peakHoldTicks[i];
            stillAnimating = true;
            continue;
        }

        const float peakDelta = target - peakMeters[i];
        if (std::abs(peakDelta) <= kMeterSnapEpsilon)
        {
            peakMeters[i] = target;
            continue;
        }

        peakMeters[i] += peakDelta * kPeakReleaseCoeff;
        stillAnimating = true;
    }

    return stillAnimating;
}

void DSPStatsComponent::timerCallback()
{
    // Repaint ONLY this component. The parent editor / parameter blocks are
    // never invalidated, guaranteeing zero jitter elsewhere.
    const bool refreshNumericValues = numericRefreshCountdown <= 0;
    numericRefreshCountdown = refreshNumericValues
        ? kNumericRefreshDivider - 1 : numericRefreshCountdown - 1;
    updateValues(refreshNumericValues);
    smoothMeters();
    repaint();
}
