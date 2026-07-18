#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

class PluginProcessor;
class Radar2ControlPanel;
class Radar2LookAndFeel;

namespace Radar2EditorMetrics
{
constexpr int defaultWidth = 910;
constexpr int defaultHeight = 438;
constexpr int minimumWidth = 850;
constexpr int minimumHeight = 409;
constexpr int maximumWidth = 1138;
constexpr int maximumHeight = 548;
constexpr double aspectRatio = 910.0 / 438.0;
constexpr int collapsedWidth = 480;
constexpr int collapsedHeight = 438;
}

class Radar2PluginEditor final : public juce::AudioProcessorEditor
{
public:
    explicit Radar2PluginEditor(PluginProcessor& processor);
    ~Radar2PluginEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void applyFieldVisibility(bool visible, bool resizeWindow);
    PluginProcessor& processor;
    std::unique_ptr<Radar2LookAndFeel> lookAndFeel;
    std::unique_ptr<Radar2ControlPanel> controlPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Radar2PluginEditor)
};
