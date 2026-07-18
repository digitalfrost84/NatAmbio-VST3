#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class PluginProcessor;
class ControlPanel;

/**
 * @brief Top-level editor window component.
 * 
 * Hierarchy: EditorWindow owns the complete legacy ControlPanel.
 * 
 * Manages:
 * - DPI awareness
 * - Resizing with aspect ratio constraint
 * - Layout of main sections
 * - Communication with PluginProcessor
 */
class EditorWindow : public juce::Component
{
public:
    explicit EditorWindow(PluginProcessor& processor);
    ~EditorWindow() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    PluginProcessor& processor;

    // UI Components
    std::unique_ptr<ControlPanel> controlPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditorWindow)
};
