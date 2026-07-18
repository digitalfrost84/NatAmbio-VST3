#include "Radar2StatsComponent.h"

#include "../../PluginProcessor.h"
#include "../Theme.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float meterBallistics = 0.226f;
constexpr float peakRelease = 0.018f;
constexpr float snapEpsilon = 0.001f;
constexpr int peakHoldDurationTicks = 18;
constexpr int numericRefreshDivider = 6;

juce::String formatDb(float db)
{
    db = std::isfinite(db)
        ? juce::jlimit(OvrMeterState::silenceDb(), OvrMeterState::displayMaxDb(), db)
        : OvrMeterState::silenceDb();
    const auto rounded = std::round(db * 10.0f) / 10.0f;
    const auto number = (rounded > 0.0f ? "+" : "") + juce::String(rounded, 1);
    return number.paddedLeft(' ', 5) + " dB";
}

void drawReadout(juce::Graphics& g, juce::Rectangle<int> area,
                 const juce::String& label, const juce::String& value)
{
    const int labelWidth = label == "BLOCK" ? 42 : label == "CPU" ? 30 : 26;
    g.setColour(Theme::Colors::Surface().withAlpha(0.98f));
    g.setFont(Theme::Typography::makeFont(11.0f));
    g.drawText(label, area.removeFromLeft(labelWidth), juce::Justification::centredLeft, false);
    g.setFont(Theme::Typography::getMonoFont(11.0f));
    g.drawText(value, area, juce::Justification::centredLeft, false);
}
}

Radar2StatsComponent::Radar2StatsComponent(PluginProcessor& p) : processor(p)
{
    // Composite directly over Radar 2's dark utility rail in every host.
    setOpaque(false);
    setTitle("System monitor");
    setDescription("Sample rate, block size, CPU, output peak, and XRUN status");
    startTimerHz(60);
}

void Radar2StatsComponent::resized()
{
    computeLayout();
}

void Radar2StatsComponent::setMetersVisible(bool shouldShow)
{
    if (metersVisible == shouldShow)
        return;
    metersVisible = shouldShow;
    computeLayout();
    repaint();
}

void Radar2StatsComponent::computeLayout()
{
    auto fullArea = getLocalBounds();

    if (!metersVisible || fullArea.isEmpty())
    {
        layout.sampleRate = {};
        layout.blockSize = {};
        layout.xrun = {};
        layout.cpu = {};
        for (auto& rect : layout.labels) rect = {};
        for (auto& rect : layout.values) rect = {};
        for (auto& rect : layout.meters) rect = {};
        return;
    }

    // Use a compact, centred two-row instrument grid. Keeping both rows in
    // one group makes CPU and OVR read together rather than as separate bands.
    const int rowHeight = juce::jmin(18, fullArea.getHeight() / 2);
    const int rowGap = juce::jmax(2,
        juce::roundToInt(fullArea.getHeight() * 0.06f));
    const int groupHeight = rowHeight * 2 + rowGap;
    auto rowGroup = fullArea.withHeight(juce::jmin(groupHeight, fullArea.getHeight()))
                            .withCentre(fullArea.getCentre());
    auto metadata = rowGroup.removeFromTop(rowHeight);
    rowGroup.removeFromTop(rowGap);
    auto area = rowGroup.removeFromTop(rowHeight);
    // Match the two rows to one shared grid: CPU and OVR values begin on the
    // same axis, while SR begins exactly where the OVR meter starts.
    constexpr int monitorLeadWidth = 101; // 30 label + 66 value + 5 gutter
    layout.cpu = metadata.removeFromLeft(
        juce::jmin(monitorLeadWidth, metadata.getWidth()));
    const int metadataWidth = metadata.getWidth();
    layout.sampleRate = metadata.removeFromLeft(
        juce::roundToInt(metadataWidth * 0.34f));
    layout.blockSize = metadata.removeFromLeft(
        juce::roundToInt(metadataWidth * 0.41f));
    layout.xrun = metadata;

    for (size_t row = 0; row < meterRowCount; ++row)
    {
        const int rowsLeft = static_cast<int>(meterRowCount - row);
        auto rowArea = area.removeFromTop(juce::jmax(1, area.getHeight() / rowsLeft));
        layout.labels[row] = rowArea.removeFromLeft(30);
        layout.values[row] = rowArea.removeFromLeft(66);
        rowArea.removeFromLeft(5);
        layout.meters[row] = rowArea.withHeight(9).withCentre(rowArea.getCentre());
    }
}

void Radar2StatsComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::transparentBlack);

    drawReadout(g, layout.cpu, "CPU", cpuText);
    drawReadout(g, layout.sampleRate, "SR", sampleRateText);
    drawReadout(g, layout.blockSize, "BLOCK", blockSizeText);

    auto xrunArea = layout.xrun;
    g.setColour(Theme::Colors::Surface().withAlpha(0.98f));
    g.setFont(Theme::Typography::makeFont(11.0f));
    g.drawText("XRUN", xrunArea.removeFromLeft(34), juce::Justification::centredLeft, false);
    xrunArea.removeFromLeft(5);
    const bool healthy = xrunText.getLargeIntValue() == 0;
    g.setColour(healthy ? Theme::Colors::Surface().withAlpha(0.98f)
                        : Theme::Colors::Error());
    g.setFont(Theme::Typography::getMonoFont(11.0f));
    g.drawText(xrunText, xrunArea, juce::Justification::centredLeft, false);

    if (!metersVisible)
        return;

    constexpr std::array<const char*, meterRowCount> names { "OVR" };
    const std::array<juce::String, meterRowCount> values { ovrText };
    for (size_t row = 0; row < meterRowCount; ++row)
    {
        g.setColour(Theme::Colors::Surface().withAlpha(0.98f));
        g.setFont(Theme::Typography::makeFont(11.0f));
        g.drawText(names[row], layout.labels[row], juce::Justification::centredLeft, false);
        g.setFont(Theme::Typography::getMonoFont(11.0f));
        g.drawText(values[row], layout.values[row], juce::Justification::centredLeft, false);

        const auto track = layout.meters[row].toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.34f));
        g.fillRect(track);
        g.setColour(Theme::Colors::Surface().withAlpha(0.30f));
        g.drawRect(track, 1.0f);
        g.setColour(Theme::Colors::Surface().withAlpha(0.22f));
        for (float mark : { 0.5f, 0.85f })
        {
            const float markX = track.getX() + mark * track.getWidth();
            g.drawLine(markX, track.getY(), markX, track.getBottom(), 0.8f);
        }

        const auto inner = track.reduced(1.0f);
        const float fill = juce::jlimit(0.0f, 1.0f, displayMeters[row]);
        if (fill > 0.0f)
        {
            // Telemetry stays neutral so orange remains reserved for controls.
            // This warm stone fill is readable on the dark rail without
            // competing with Output Trim or the sound-shaping section.
            g.setColour(Theme::Colors::Surface().withAlpha(0.24f));
            g.fillRect(inner.withWidth(inner.getWidth() * fill));
        }

        const float peak = juce::jlimit(0.0f, 1.0f, peakMeters[row]);
        if (peak > 0.0f)
        {
            const float markerX = inner.getX() + peak * inner.getWidth();
            g.setColour(row == ovrRow && overPeakLatched
                            ? Theme::Colors::Error()
                            : Theme::Colors::Surface().withAlpha(0.90f));
            g.fillRect(markerX - 0.8f, inner.getY(), 1.6f, inner.getHeight());
        }
    }
}

void Radar2StatsComponent::updateValues(bool refreshText)
{
    const auto diagnostics = processor.getRealtimeDiagnostics();
    const double sampleRate = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
    const int blockSize = diagnostics.lastBlockSize > 0 ? diagnostics.lastBlockSize : 0;
    const auto ovr = ovrMeter.update(processor.consumePeakLevel(), diagnostics.processBlockCount);
    overPeakLatched = ovr.overLatched;

    targetMeters[ovrRow] = OvrMeterState::meterNormForDb(ovr.peakDb);
    if (overPeakLatched)
    {
        peakMeters[ovrRow] = ovr.markerNorm;
        peakHoldTicks[ovrRow] = peakHoldDurationTicks;
    }

    if (!refreshText)
        return;

    sampleRateText = juce::String(sampleRate / 1000.0, 1) + " kHz";
    blockSizeText = blockSize > 0 ? juce::String(blockSize) + " smp" : "-- smp";
    cpuText = diagnostics.processBlockCount > 0
        ? juce::String(diagnostics.smoothedCpuPercent, 1).paddedLeft(' ', 5) + " %"
        : "idle";
    ovrText = formatDb(ovr.displayDb);
    xrunText = juce::String(static_cast<juce::uint64>(diagnostics.overBudgetBlockCount));
}

void Radar2StatsComponent::smoothMeters()
{
    for (size_t row = 0; row < meterRowCount; ++row)
    {
        const float delta = targetMeters[row] - displayMeters[row];
        displayMeters[row] = std::abs(delta) <= snapEpsilon
            ? targetMeters[row] : displayMeters[row] + delta * meterBallistics;

        if (targetMeters[row] >= peakMeters[row])
        {
            peakMeters[row] = targetMeters[row];
            peakHoldTicks[row] = peakHoldDurationTicks;
        }
        else if (peakHoldTicks[row] > 0)
        {
            --peakHoldTicks[row];
        }
        else
        {
            const float peakDelta = targetMeters[row] - peakMeters[row];
            peakMeters[row] = std::abs(peakDelta) <= snapEpsilon
                ? targetMeters[row] : peakMeters[row] + peakDelta * peakRelease;
        }
    }
}

void Radar2StatsComponent::timerCallback()
{
    const bool refreshText = numericRefreshCountdown <= 0;
    numericRefreshCountdown = refreshText
        ? numericRefreshDivider - 1 : numericRefreshCountdown - 1;
    updateValues(refreshText);
    smoothMeters();
    repaint();
}

void Radar2StatsComponent::mouseDown(const juce::MouseEvent& event)
{
    if (layout.values[ovrRow].getUnion(layout.meters[ovrRow]).expanded(0, 5)
            .contains(event.getPosition()))
    {
        ovrMeter.clearOverLatch();
        overPeakLatched = false;
        peakMeters[ovrRow] = targetMeters[ovrRow];
        peakHoldTicks[ovrRow] = 0;
    }
    else if (layout.xrun.expanded(0, 5).contains(event.getPosition()))
    {
        processor.resetRealtimeOverBudgetCount();
        xrunText = "0";
    }
    repaint();
}
