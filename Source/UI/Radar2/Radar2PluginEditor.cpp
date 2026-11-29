#include "Radar2PluginEditor.h"

#include "../../PluginProcessor.h"
#include "../Theme.h"
#include "Radar2ControlPanel.h"
#include "Radar2LookAndFeel.h"

Radar2PluginEditor::Radar2PluginEditor(PluginProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    lookAndFeel = std::make_unique<Radar2LookAndFeel>();
    setLookAndFeel(lookAndFeel.get());

    controlPanel = std::make_unique<Radar2ControlPanel>(processor);
    addAndMakeVisible(controlPanel.get());

    controlPanel->onFieldVisibilityChanged = [this] (bool visible) {
        // Resize immediately for responsive hosts, then repeat the same clean
        // request on the next message-loop turn. Some hosts accept shrinking
        // synchronously but only accept growth after the click callback exits.
        applyFieldVisibility(visible, true);
        juce::Component::SafePointer<Radar2PluginEditor> safeThis(this);
        juce::MessageManager::callAsync([safeThis, visible] {
            if (safeThis != nullptr)
                safeThis->applyFieldVisibility(visible, true);
        });
    };

    setSize(controlPanel->isFieldVisible() ? Radar2EditorMetrics::defaultWidth
                                           : Radar2EditorMetrics::collapsedWidth,
            controlPanel->isFieldVisible() ? Radar2EditorMetrics::defaultHeight
                                           : Radar2EditorMetrics::collapsedHeight);
    setResizable(true, false);
    if (auto* boundsPolicy = getConstrainer())
    {
        boundsPolicy->setMinimumSize(Radar2EditorMetrics::minimumWidth,
                                     Radar2EditorMetrics::minimumHeight);
        boundsPolicy->setMaximumSize(Radar2EditorMetrics::maximumWidth,
                                     Radar2EditorMetrics::maximumHeight);
        boundsPolicy->setFixedAspectRatio(Radar2EditorMetrics::aspectRatio);
    }
    setOpaque(true);
    applyFieldVisibility(controlPanel->isFieldVisible(), true);
}

void Radar2PluginEditor::applyFieldVisibility(bool visible, bool resizeWindow)
{
    const int width = visible ? Radar2EditorMetrics::defaultWidth
                              : Radar2EditorMetrics::collapsedWidth;
    const int height = visible ? Radar2EditorMetrics::defaultHeight
                               : Radar2EditorMetrics::collapsedHeight;
    if (auto* boundsPolicy = getConstrainer())
    {
        const double ratio = static_cast<double>(width) / static_cast<double>(height);
        // Relax the previous mode's bounds first. Otherwise switching from the
        // collapsed 795 px maximum to the expanded view can cause nested or
        // constrained resizeView calls in hosts such as foobar2000.
        boundsPolicy->setMinimumSize(1, 1);
        boundsPolicy->setMaximumSize(Radar2EditorMetrics::maximumWidth,
                                     Radar2EditorMetrics::maximumHeight);
        boundsPolicy->setFixedAspectRatio(ratio);
        if (resizeWindow)
            setSize(width, height);
        boundsPolicy->setMinimumSize(visible ? Radar2EditorMetrics::minimumWidth : 450,
                                     visible ? Radar2EditorMetrics::minimumHeight : 410);
        boundsPolicy->setMaximumSize(visible ? Radar2EditorMetrics::maximumWidth : 720,
                                     visible ? Radar2EditorMetrics::maximumHeight : 656);
    }
    else if (resizeWindow)
        setSize(width, height);
}

Radar2PluginEditor::~Radar2PluginEditor()
{
    setLookAndFeel(nullptr);
    controlPanel.reset();
    lookAndFeel.reset();
    processor.endAbandonedParameterGestures();
}

void Radar2PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(Theme::Colors::Background());
}

void Radar2PluginEditor::resized()
{
    if (controlPanel != nullptr)
        controlPanel->setBounds(getLocalBounds());
}
