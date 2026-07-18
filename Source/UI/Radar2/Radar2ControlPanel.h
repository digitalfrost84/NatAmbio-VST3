#pragma once

#include "Radar2StatsComponent.h"
#include "../Radar/XtcRadarComponent.h"
#include "../ClassicRadar/ClassicRadarComponent.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <functional>

class PluginProcessor;

/** Sound-first Radar layout: compact utilities, primary NAE mix, and prominent ILD. */
class Radar2ControlPanel final : public juce::Component
{
public:
    explicit Radar2ControlPanel(PluginProcessor& processor);
    ~Radar2ControlPanel() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void setFieldVisible(bool shouldShow);
    bool isFieldVisible() const noexcept { return fieldVisible; }
    std::function<void(bool)> onFieldVisibilityChanged;

private:
    void configureControls();
    void updateVisualizationMode();

    PluginProcessor& processor;
    Radar2StatsComponent systemStats;
    XtcRadarComponent xtcRadar;
    ClassicRadarComponent classicRadar;

    juce::Label brandLabel;
    juce::Label straplineLabel;
    juce::TextButton fieldToggleButton;

    juce::Label outputTrimLabel;
    juce::Label outputTrimValueLabel;
    juce::Slider outputTrimSlider;
    juce::Label bypassLabel;
    juce::ToggleButton bypassButton;

    juce::Label naeFrontLabel;
    juce::Slider naeFrontSlider;
    juce::Label naeAmbienceLabel;
    juce::Slider naeAmbienceSlider;
    juce::Label naeWindowLabel;
    juce::Slider naeWindowSlider;

    juce::Label xtcIldLabel;
    juce::Slider xtcIldSlider;
    juce::Label xtcAzimuthLabel;
    juce::Slider xtcAzimuthSlider;
    juce::Label xtcItdLabel;
    juce::Slider xtcItdSlider;
    juce::Label xtcAlphaLabel;
    juce::Slider xtcAlphaSlider;
    juce::Label xtcBassRolloffLabel;
    juce::Slider xtcBassRolloffSlider;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputTrimAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> naeFrontAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> naeAmbienceAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> naeWindowAttachment;
    std::unique_ptr<juce::ParameterAttachment> xtcIldAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xtcAzimuthAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xtcItdAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xtcAlphaAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xtcBassRolloffAttachment;

    bool updatingXtcIldFromParameter = false;
    bool xtcIldGestureActive = false;
    bool fieldVisible = false;
    bool showingClassicRadar = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Radar2ControlPanel)
};
