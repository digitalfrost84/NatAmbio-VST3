#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "UI/Windows/EditorWindow.h"
#include "UI/LookAndFeel.h"
#include "UI/Theme.h"
#include "Utilities/DebugLog.h"

PluginEditor::PluginEditor(PluginProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    DEBUG_LOG("PluginEditor::constructor - initializing editor");
    
    // Create and set custom look and feel
    lookAndFeel = std::make_unique<NatAmbioLookAndFeel>();
    setLookAndFeel(lookAndFeel.get());
    DEBUG_LOG("PluginEditor::constructor - LookAndFeel created");

    editorWindow = std::make_unique<EditorWindow>(processor);
    addAndMakeVisible(editorWindow.get());
    DEBUG_LOG("PluginEditor::constructor - EditorWindow created and added");

    // Set editor size and constraints
    setSize(Theme::ComponentSize::editorDefaultWidth, Theme::ComponentSize::editorDefaultHeight);
    DEBUG_LOG("PluginEditor::constructor - editor size set to " + 
              juce::String(Theme::ComponentSize::editorDefaultWidth) + "x" + 
              juce::String(Theme::ComponentSize::editorDefaultHeight));

    setResizable(true, true);
    if (auto* editorConstrainer = getConstrainer())
    {
        editorConstrainer->setMinimumSize(Theme::ComponentSize::editorMinWidth,
                                          Theme::ComponentSize::editorMinHeight);
        editorConstrainer->setMaximumSize(Theme::ComponentSize::editorMaxWidth,
                                          Theme::ComponentSize::editorMaxHeight);
        editorConstrainer->setFixedAspectRatio(Theme::ComponentSize::editorAspectRatio);
    }
    DEBUG_LOG("PluginEditor::constructor - complete");

    // Snappy GUI for 24/7 use: opaque reduces overdraw/compositing.
    setOpaque(true);
}

PluginEditor::~PluginEditor()
{
    setLookAndFeel(nullptr);
    editorWindow.reset();
    lookAndFeel.reset();
}

void PluginEditor::paint(juce::Graphics& g)
{
    DEBUG_LOG("PluginEditor::paint() called - bounds: " + 
              juce::String(getWidth()) + "x" + juce::String(getHeight()));
    g.fillAll(Theme::Colors::Background());
}

void PluginEditor::resized()
{
    DEBUG_LOG("PluginEditor::resized() called - new bounds: " + 
              juce::String(getWidth()) + "x" + juce::String(getHeight()));
    if (editorWindow)
    {
        editorWindow->setBounds(getLocalBounds());
        DEBUG_LOG("PluginEditor::resized() - EditorWindow bounds set");
    }
}

void PluginEditor::parentHierarchyChanged()
{
    preferNativeRenderer();
}

void PluginEditor::visibilityChanged()
{
    preferNativeRenderer();
}

void PluginEditor::preferNativeRenderer()
{
#if JUCE_WINDOWS
    if (auto* peer = getPeer())
    {
        const auto engines = peer->getAvailableRenderingEngines();
        for (int i = 0; i < engines.size(); ++i)
        {
            if (engines[i].containsIgnoreCase("Direct2D"))
            {
                if (peer->getCurrentRenderingEngine() != i)
                    peer->setCurrentRenderingEngine(i);
                return;
            }
        }
    }
#endif
}
