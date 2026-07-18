#pragma once

#include "DSP/Metering/OvrMeterState.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

class PluginProcessor;

/**
 * @brief Isolated, high-frequency DSP telemetry read-out.
 *
 * Zero-jitter pipeline requirements (JUCE 8 / Direct2D):
 *  - setOpaque(true) in the constructor so the renderer skips alpha blending
 *    and never composites against the parent faceplate.
 *  - Owns its own juce::Timer. timerCallback() only ever calls repaint() on
 *    *this* component; it never touches the parent editor or sibling controls,
 *    so parameter blocks stay perfectly static.
 *  - Meter values are smoothed at 60 Hz; only this component repaints.
 *
 * Renders five rows (SR, BLOCK, CPU, OVR, XRUN): sans header + label,
 * monospaced value, and a horizontal status meter. All text is high-contrast
 * charcoal (#2B2B2B).
 */
class DSPStatsComponent : public juce::Component,
                          private juce::Timer
{
public:
    explicit DSPStatsComponent(PluginProcessor& processor);
    ~DSPStatsComponent() override = default;

    /** Removes the title strip so the five rows can sit beside a master control. */
    void setCompactMode(bool shouldBeCompact);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

    static constexpr int kNumRows = 5;

private:
    void timerCallback() override;
    void updateValues(bool refreshNumericValues);
    bool smoothMeters();
    int rowAtPoint(juce::Point<int> point) const;

    // Relational row/meter geometry, computed once per resized().
    struct Layout
    {
        juce::Rectangle<int> title;                 // "DSP" heading
        std::array<juce::Rectangle<int>, kNumRows> labelCol;
        std::array<juce::Rectangle<int>, kNumRows> valueCol;
        std::array<juce::Rectangle<int>, kNumRows> meterCol;
        int meterLeft = 0;                          // shared meter x-origin
        int meterWidth = 0;
    };

    void computeLayout();

    PluginProcessor& processor;

    Layout layout;
    bool compactMode = false;
    bool overPeakLatched = false;
    int numericRefreshCountdown = 0;

    static constexpr float kInitialSampleRateMeter = (48000.0f - 8000.0f) / (384000.0f - 8000.0f);

    std::array<juce::String, kNumRows> values { "48.0 kHz", "-- smp", "idle", "0.0 dB", "0" };
    std::array<float,        kNumRows> targetMeters { kInitialSampleRateMeter, 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float,        kNumRows> displayMeters { kInitialSampleRateMeter, 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float,        kNumRows> peakMeters { kInitialSampleRateMeter, 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<int,          kNumRows> peakHoldTicks { 0, 0, 0, 0, 0 };
    OvrMeterState ovrMeter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DSPStatsComponent)
};
