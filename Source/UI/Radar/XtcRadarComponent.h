#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../../DSP/Metering/LiveStereoSpectrum.h"
#include "../../PluginProcessor.h"
#include "XtcRadarGeometry.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>

/**
 * Read-only XTC geometry instrument for the alternate Radar editor.
 *
 * Parameter geometry remains distinct from the warm-red stereo output field.
 * The message thread polls bounded processor telemetry; no DSP work or audio
 * storage is performed by the component.
 */
class XtcRadarComponent final : public juce::Component,
                                private juce::Timer
{
public:
    explicit XtcRadarComponent(PluginProcessor& processor);
    ~XtcRadarComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    std::function<void()> onListenerClicked;
    void pollTelemetryForTesting() { timerCallback(); }
    bool isTransportFreshForTesting() const noexcept { return liveTransportFresh; }
    float getRadialExtentForTesting() const noexcept { return displayedRadialExtent; }
    natambio::ui::PcaScopeLayout getScopeLayoutForTesting() const noexcept;
    float getAuraStrengthForTesting() const noexcept
    {
        return programmeEnergyAura.getStrength();
    }
    std::uint64_t getPresentedPcaGenerationForTesting() const noexcept
    {
        return presentedPca.valid ? presentedPca.generation : 0;
    }

private:
    void timerCallback() override;
    void updateResponseValueLabel();
    void clearPcaTrail() noexcept;
    void clearPcaPresentationQueue() noexcept;
    void enqueuePcaSnapshot(const PluginProcessor::RealtimePcaVisualization& snapshot) noexcept;
    bool presentDuePcaSnapshots(std::uint64_t renderedSampleCount) noexcept;
    bool updatePcaTrail(bool addContour) noexcept;

    static float loadOr(const std::atomic<float>* value, float fallback) noexcept;
    static bool easeTowards(float& current, float target) noexcept;
    static bool smoothTowards(float& current, float target,
                              float attack, float release) noexcept;
    static float gainToDisplay(float gain) noexcept;

    struct PcaTrailContour
    {
        float principalMid = 1.0f;
        float principalSide = 0.0f;
        float axisRatio = 0.0f;
        float life = 0.0f;
    };

    PluginProcessor& processor;
    juce::Label responseLabel;
    juce::Slider responseSlider;
    juce::Label responseValueLabel;

    std::atomic<float>* azimuthValue = nullptr;
    std::atomic<float>* itdValue = nullptr;
    std::atomic<float>* ildValue = nullptr;
    std::atomic<float>* alphaValue = nullptr;

    float displayedAzimuth = 20.0f;
    float displayedItdUs = 180.0f;
    float displayedIldDb = 10.0f;
    float displayedAlpha = 1.8f;

    float displayedLiveLeft = 0.0f;
    float displayedLiveRight = 0.0f;
    float displayedLivePeak = 0.0f;
    natambio::ui::ProgrammeEnergyAura programmeEnergyAura;
    float displayedBalance = 0.0f;
    float displayedSpread = 0.0f;
    float displayedCorrelation = 0.0f;
    float displayedRadialExtent = 0.0f;
    float displayedBypassMix = 0.0f;
    float displayedPcaMid = 1.0f;
    float displayedPcaSide = 0.0f;
    float displayedPcaAxisRatio = 0.0f;
    float displayedPcaOpacity = 0.0f;
    float displayedPcaConfidence = 0.0f;
    std::array<float, natambio::metering::LiveStereoSpectrum::bandCount> displayedSpectrumActivity {};
    bool liveTelemetryValid = false;
    bool liveTransportFresh = false;
    PluginProcessor::RealtimeVisualization lastGoodLive;
    PluginProcessor::RealtimePcaVisualization lastGoodPca;
    std::uint64_t lastWriterSessionId = 0;
    std::uint64_t lastRenderedSampleCount = 0;
    static constexpr size_t pcaQueueCapacity = 64;
    std::array<PluginProcessor::RealtimePcaVisualization, pcaQueueCapacity> pendingPcaSnapshots {};
    size_t pendingPcaHead = 0;
    size_t pendingPcaCount = 0;
    PluginProcessor::RealtimePcaVisualization presentedPca;
    std::uint64_t lastQueuedPcaWriterSessionId = 0;
    std::uint64_t lastQueuedPcaGeneration = 0;
    double lastSampleAdvanceMs = 0.0;
    double lastAuraUpdateMs = 0.0;
    std::array<PcaTrailContour, 12> pcaTrail {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(XtcRadarComponent)
};
