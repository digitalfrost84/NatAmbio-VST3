#pragma once

#include "../Radar/RadarLookAndFeel.h"

/** Radar 2 keeps the Radar faceplate language and adds paired vertical mix faders. */
class Radar2LookAndFeel final : public RadarLookAndFeel
{
public:
    Radar2LookAndFeel() = default;

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          juce::Slider::SliderStyle style, juce::Slider& slider) override;
    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&,
                              bool, bool) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Radar2LookAndFeel)
};
