#pragma once

#include "DSP/Metering/OvrMeterState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

class PluginProcessor;

/** Expanded system strip: compact metadata and one output-peak meter. */
class Radar2StatsComponent final : public juce::Component,
                                   private juce::Timer
{
public:
    explicit Radar2StatsComponent(PluginProcessor& processor);
    ~Radar2StatsComponent() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void setMetersVisible(bool shouldShow);

    int getMeterWidth() const noexcept { return layout.meters[0].getWidth(); }
    std::array<int, 3> getMetadataXPositions() const noexcept
    {
        return { layout.sampleRate.getX(), layout.blockSize.getX(), layout.xrun.getX() };
    }

private:
    enum MeterRow : size_t { ovrRow = 0, meterRowCount = 1 };

    struct Layout
    {
        juce::Rectangle<int> sampleRate;
        juce::Rectangle<int> blockSize;
        juce::Rectangle<int> xrun;
        juce::Rectangle<int> cpu;
        std::array<juce::Rectangle<int>, meterRowCount> labels;
        std::array<juce::Rectangle<int>, meterRowCount> values;
        std::array<juce::Rectangle<int>, meterRowCount> meters;
    };

    void timerCallback() override;
    void computeLayout();
    void updateValues(bool refreshText);
    void smoothMeters();

    PluginProcessor& processor;
    Layout layout;
    OvrMeterState ovrMeter;

    juce::String sampleRateText { "48.0 kHz" };
    juce::String blockSizeText { "-- smp" };
    juce::String cpuText { "idle" };
    juce::String ovrText { "-90.0 dB" };
    juce::String xrunText { "0" };

    std::array<float, meterRowCount> targetMeters { 0.0f };
    std::array<float, meterRowCount> displayMeters { 0.0f };
    std::array<float, meterRowCount> peakMeters { 0.0f };
    std::array<int, meterRowCount> peakHoldTicks { 0 };
    bool overPeakLatched = false;
    bool metersVisible = true;
    int numericRefreshCountdown = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Radar2StatsComponent)
};
