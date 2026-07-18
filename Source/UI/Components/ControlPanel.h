#ifndef CONTROL_PANEL_H
#define CONTROL_PANEL_H

#include "DSPStatsComponent.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

class PluginProcessor;

/**
 * @brief Control panel for NatAmbio plugin (upstream-aligned parameters).
 * 
 * Exposed controls:
 * - Output Trim: -12 to +6 dB (global output level)
 * - Bypass: on/off (disable all processing)
 * - NAE Front Gain: -6 to +6 dB (principal component)
 * - NAE Ambience Gain: -6 to +6 dB (ambient component)
 * - NAE Window Blocks: covariance window in host blocks
 * - XTC Azimuth: 10 to 30° (virtual listening position)
 * - XTC ITD: 80 to 300 µs (interaural time delay)
 * - XTC ILD: 3 to 20 dB (interaural level difference)
 * - XTC ILD Alpha: 1.0 to 2.5 (ILD filter shape)
 * - XTC Bass Rolloff: 60 to 500 Hz (low-frequency XTC reduction)
 * 
 * Layout: Vertical form with left labels and right controls.
 */
class ControlPanel : public juce::Component
{
public:
    explicit ControlPanel(PluginProcessor& processor);
    ~ControlPanel() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    PluginProcessor& processor;

    std::unique_ptr<DSPStatsComponent> dspStatsComponent;
    std::unique_ptr<juce::Label> systemGroupLabel;
    std::unique_ptr<juce::Label> naeGroupLabel;
    std::unique_ptr<juce::Label> xtcGroupLabel;

    // Global controls
    std::unique_ptr<juce::Label> outputTrimLabel;
    std::unique_ptr<juce::Slider> outputTrimSlider;
    std::unique_ptr<juce::Label> outputTrimUnit;
    std::unique_ptr<juce::Label> bypassLabel;
    std::unique_ptr<juce::ToggleButton> bypassButton;
    std::unique_ptr<juce::Label> bypassState;

    // NAE controls
    std::unique_ptr<juce::Label> naeFrontGainLabel;
    std::unique_ptr<juce::Slider> naeFrontGainSlider;
    std::unique_ptr<juce::Label> naeFrontGainUnit;
    std::unique_ptr<juce::Label> naeAmbienceGainLabel;
    std::unique_ptr<juce::Slider> naeAmbienceGainSlider;
    std::unique_ptr<juce::Label> naeAmbienceGainUnit;
    std::unique_ptr<juce::Label> naeWindowLengthLabel;
    std::unique_ptr<juce::Slider> naeWindowLengthSlider;

    // XTC controls
    std::unique_ptr<juce::Label> xtcAzimuthLabel;
    std::unique_ptr<juce::Slider> xtcAzimuthSlider;
    std::unique_ptr<juce::Label> xtcAzimuthUnit;
    std::unique_ptr<juce::Label> xtcItdLabel;
    std::unique_ptr<juce::Slider> xtcItdSlider;
    std::unique_ptr<juce::Label> xtcItdUnit;
    std::unique_ptr<juce::Label> xtcIldLabel;
    std::unique_ptr<juce::Slider> xtcIldSlider;
    std::unique_ptr<juce::Label> xtcIldUnit;
    std::unique_ptr<juce::Label> xtcIldAlphaLabel;
    std::unique_ptr<juce::Slider> xtcIldAlphaSlider;
    std::unique_ptr<juce::Label> xtcBassRolloffLabel;
    std::unique_ptr<juce::Slider> xtcBassRolloffSlider;
    std::unique_ptr<juce::Label> xtcBassRolloffUnit;

    // APVTS Attachments
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputTrimAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> naeFrontGainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> naeAmbienceGainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> naeWindowLengthAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xtcAzimuthAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xtcItdAttachment;
    std::unique_ptr<juce::ParameterAttachment> xtcIldAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xtcIldAlphaAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xtcBassRolloffAttachment;

    bool updatingXtcIldFromParameter = false;
    bool xtcIldGestureActive = false;

    void setupControls();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlPanel)
};

#endif // CONTROL_PANEL_H
