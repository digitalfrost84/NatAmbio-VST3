#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Parameters.h"
#include "UI/Components/ControlPanel.h"
#include "UI/Components/DSPStatsComponent.h"
#include "UI/Theme.h"
#include "UI/Windows/EditorWindow.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <iostream>
#include <memory>

namespace
{
struct ActiveEditorDeleter
{
    PluginProcessor* processor = nullptr;

    void operator()(juce::AudioProcessorEditor* editor) const
    {
        if (editor != nullptr && processor != nullptr)
            processor->editorBeingDeleted(editor);
        delete editor;
    }
};

template <typename ComponentType>
ComponentType* findFirstComponent(juce::Component& component)
{
    if (auto* match = dynamic_cast<ComponentType*>(&component))
        return match;

    for (int child = 0; child < component.getNumChildComponents(); ++child)
        if (auto* match = findFirstComponent<ComponentType>(
                *component.getChildComponent(child)))
            return match;

    return nullptr;
}

void collectControls(juce::Component& component,
                     int& sliderCount,
                     int& toggleCount,
                     bool& foundSystem,
                     bool& foundNae,
                     bool& foundXtc)
{
    sliderCount += dynamic_cast<juce::Slider*>(&component) != nullptr ? 1 : 0;
    toggleCount += dynamic_cast<juce::ToggleButton*>(&component) != nullptr ? 1 : 0;

    if (auto* label = dynamic_cast<juce::Label*>(&component))
    {
        foundSystem |= label->getText() == "SYSTEM";
        foundNae |= label->getText() == "NAE";
        foundXtc |= label->getText() == "XTC";
    }

    for (int child = 0; child < component.getNumChildComponents(); ++child)
        collectControls(*component.getChildComponent(child), sliderCount, toggleCount,
                        foundSystem, foundNae, foundXtc);
}

bool containsSliderValue(juce::Component& component, double expected)
{
    if (auto* slider = dynamic_cast<juce::Slider*>(&component);
        slider != nullptr && std::abs(slider->getValue() - expected) < 0.001)
        return true;

    for (int child = 0; child < component.getNumChildComponents(); ++child)
        if (containsSliderValue(*component.getChildComponent(child), expected))
            return true;

    return false;
}

juce::Slider* findSliderWithValue(juce::Component& component, double expected)
{
    if (auto* slider = dynamic_cast<juce::Slider*>(&component);
        slider != nullptr && std::abs(slider->getValue() - expected) < 0.001)
        return slider;

    for (int child = 0; child < component.getNumChildComponents(); ++child)
        if (auto* match = findSliderWithValue(*component.getChildComponent(child), expected))
            return match;

    return nullptr;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor processor;
    processor.setPlayConfigDetails(2, 2, 48000.0, 512);
    processor.prepareToPlay(48000.0, 512);

    std::unique_ptr<juce::AudioProcessorEditor, ActiveEditorDeleter> editor(
        processor.createEditorAndMakeActive(), ActiveEditorDeleter { &processor });
    if (editor == nullptr || dynamic_cast<PluginEditor*>(editor.get()) == nullptr)
    {
        std::cerr << "Legacy editor factory returned the wrong implementation\n";
        return 1;
    }

    if (editor->getWidth() != Theme::ComponentSize::editorDefaultWidth
        || editor->getHeight() != Theme::ComponentSize::editorDefaultHeight
        || !editor->isResizable())
    {
        std::cerr << "Legacy editor dimensions or resize contract changed\n";
        return 1;
    }

    auto* window = findFirstComponent<EditorWindow>(*editor);
    auto* controls = findFirstComponent<ControlPanel>(*editor);
    auto* stats = findFirstComponent<DSPStatsComponent>(*editor);
    int sliderCount = 0;
    int toggleCount = 0;
    bool foundSystem = false;
    bool foundNae = false;
    bool foundXtc = false;
    collectControls(*editor, sliderCount, toggleCount, foundSystem, foundNae, foundXtc);

    if (window == nullptr || controls == nullptr || stats == nullptr
        || sliderCount != 9 || toggleCount != 1
        || !foundSystem || !foundNae || !foundXtc)
    {
        std::cerr << "Legacy editor hierarchy or controls are incomplete\n";
        return 1;
    }

    auto* outputTrim = processor.getAPVTS().getParameter(PluginParameters::outputTrimID);
    if (outputTrim == nullptr)
        return 1;
    outputTrim->setValueNotifyingHost(outputTrim->convertTo0to1(5.0f));
    if (!containsSliderValue(*editor, 5.0))
    {
        std::cerr << "Legacy editor parameter attachment is not functional\n";
        return 1;
    }

    auto* bassRolloff = processor.getAPVTS().getParameter(
        PluginParameters::xtcIldSlopeStartID);
    if (bassRolloff == nullptr)
        return 1;
    bassRolloff->setValueNotifyingHost(bassRolloff->convertTo0to1(350.0f));
    if (!containsSliderValue(*editor, 350.0))
    {
        std::cerr << "Legacy Bass Rolloff attachment is not functional\n";
        return 1;
    }

    editor->setSize(Theme::ComponentSize::editorMinWidth,
                    Theme::ComponentSize::editorMinHeight);
    controls = findFirstComponent<ControlPanel>(*editor);
    auto* minimumBassRolloff = findSliderWithValue(*editor, 350.0);
    if (controls == nullptr || minimumBassRolloff == nullptr
        || !controls->getLocalBounds().contains(
            controls->getLocalArea(minimumBassRolloff,
                                   minimumBassRolloff->getLocalBounds())))
    {
        std::cerr << "Legacy Bass Rolloff is clipped at the minimum editor size\n";
        return 1;
    }

    editor->setSize(Theme::ComponentSize::editorDefaultWidth,
                    Theme::ComponentSize::editorDefaultHeight);

    const auto snapshot = editor->createComponentSnapshot(editor->getLocalBounds(), false, 1.0f);
    if (!snapshot.isValid()
        || snapshot.getWidth() != Theme::ComponentSize::editorDefaultWidth
        || snapshot.getHeight() != Theme::ComponentSize::editorDefaultHeight)
    {
        std::cerr << "Legacy editor did not render a valid snapshot\n";
        return 1;
    }

    editor.reset();
    editor.reset(processor.createEditorAndMakeActive());
    if (editor == nullptr || dynamic_cast<PluginEditor*>(editor.get()) == nullptr
        || !containsSliderValue(*editor, 5.0))
    {
        std::cerr << "Legacy editor did not survive recreation\n";
        return 1;
    }

    editor.reset();
    processor.releaseResources();
    std::cout << "PASS: legacy NatAmbio editor rendered and remained attached\n";
    return 0;
}
