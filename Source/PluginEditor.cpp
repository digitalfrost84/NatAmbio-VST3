#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "UI/Windows/EditorWindow.h"
#include "UI/LookAndFeel.h"
#include "UI/Theme.h"

PluginEditor::PluginEditor(PluginProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    // Create and set custom look and feel
    lookAndFeel = std::make_unique<NatAmbioLookAndFeel>();
    setLookAndFeel(lookAndFeel.get());
    editorWindow = std::make_unique<EditorWindow>(processor);
    addAndMakeVisible(editorWindow.get());

    // Set editor size and constraints
    setSize(Theme::ComponentSize::editorDefaultWidth, Theme::ComponentSize::editorDefaultHeight);
    setResizable(true, true);
    if (auto* editorConstrainer = getConstrainer())
    {
        editorConstrainer->setMinimumSize(Theme::ComponentSize::editorMinWidth,
                                          Theme::ComponentSize::editorMinHeight);
        editorConstrainer->setMaximumSize(Theme::ComponentSize::editorMaxWidth,
                                          Theme::ComponentSize::editorMaxHeight);
        editorConstrainer->setFixedAspectRatio(Theme::ComponentSize::editorAspectRatio);
    }
    // Snappy GUI for 24/7 use: opaque reduces overdraw/compositing.
    setOpaque(true);
}

PluginEditor::~PluginEditor()
{
    setLookAndFeel(nullptr);
    editorWindow.reset();
    lookAndFeel.reset();
    processor.endAbandonedParameterGestures();
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(Theme::Colors::Background());
}

void PluginEditor::resized()
{
    if (editorWindow)
    {
        editorWindow->setBounds(getLocalBounds());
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
