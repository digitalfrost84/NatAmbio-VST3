#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

class PluginProcessor;
class EditorWindow;
class NatAmbioLookAndFeel;

/**
 * @brief Main editor window for NatAmbio plugin.
 * 
 * Responsibilities:
 * - Apply custom LookAndFeel
 * - Create editor window hierarchy
 * - Handle resizing with aspect ratio constraint
 * - DPI awareness
 */
class PluginEditor : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor(PluginProcessor& processor);
    ~PluginEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void parentHierarchyChanged() override;
    void visibilityChanged() override;

private:
    void preferNativeRenderer();

    PluginProcessor& processor;

    // Custom look and feel
    std::unique_ptr<NatAmbioLookAndFeel> lookAndFeel;

    std::unique_ptr<EditorWindow> editorWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};
