#include "EditorWindow.h"
#include "../../PluginProcessor.h"
#include "../Theme.h"
#include "../Components/ControlPanel.h"
#include "../../Utilities/DebugLog.h"

EditorWindow::EditorWindow(PluginProcessor& p) : processor(p)
{
    DEBUG_LOG("EditorWindow::constructor - initializing window");
    
    // Create the complete legacy control panel.
    controlPanel = std::make_unique<ControlPanel>(processor);
    addAndMakeVisible(controlPanel.get());
    DEBUG_LOG("EditorWindow::constructor - ControlPanel created and added");
    
    setOpaque(true);
    setSize(Theme::ComponentSize::editorDefaultWidth, Theme::ComponentSize::editorDefaultHeight);
    DEBUG_LOG("EditorWindow::constructor - window size set to " + 
              juce::String(Theme::ComponentSize::editorDefaultWidth) + "x" + 
              juce::String(Theme::ComponentSize::editorDefaultHeight));
}

EditorWindow::~EditorWindow() = default;

void EditorWindow::paint(juce::Graphics& g)
{
    DEBUG_LOG("EditorWindow::paint() called");
    // Background
    g.fillAll(Theme::Colors::Background());
}

void EditorWindow::resized()
{
    DEBUG_LOG("EditorWindow::resized() called - bounds: " + 
              juce::String(getWidth()) + "x" + juce::String(getHeight()));
    
    if (controlPanel)
    {
        controlPanel->setBounds(getLocalBounds());
        DEBUG_LOG("EditorWindow::resized() - ControlPanel bounds set");
    }
}
