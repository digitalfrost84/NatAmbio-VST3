#include "EditorWindow.h"
#include "../../PluginProcessor.h"
#include "../Theme.h"
#include "../Components/ControlPanel.h"

EditorWindow::EditorWindow(PluginProcessor& p) : processor(p)
{
    // Create the complete legacy control panel.
    controlPanel = std::make_unique<ControlPanel>(processor);
    addAndMakeVisible(controlPanel.get());
    setOpaque(true);
    setSize(Theme::ComponentSize::editorDefaultWidth, Theme::ComponentSize::editorDefaultHeight);
}

EditorWindow::~EditorWindow() = default;

void EditorWindow::paint(juce::Graphics& g)
{
    // Background
    g.fillAll(Theme::Colors::Background());
}

void EditorWindow::resized()
{
    if (controlPanel)
    {
        controlPanel->setBounds(getLocalBounds());
    }
}
