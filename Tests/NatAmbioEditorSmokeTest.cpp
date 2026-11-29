#include "PluginProcessor.h"
#include "UI/ClassicRadar/ClassicRadarComponent.h"
#include "UI/Radar/XtcRadarComponent.h"
#include "UI/Radar/XtcRadarGeometry.h"
#include "UI/Radar2/Radar2PluginEditor.h"
#include "UI/Radar2/Radar2StatsComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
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

juce::Slider* findSliderNamed(juce::Component& component,
                              const juce::String& name)
{
    if (auto* slider = dynamic_cast<juce::Slider*>(&component);
        slider != nullptr && slider->getName() == name)
        return slider;

    for (int child = 0; child < component.getNumChildComponents(); ++child)
        if (auto* match = findSliderNamed(*component.getChildComponent(child), name))
            return match;

    return nullptr;
}

int solidColourRun(const juce::Image& image, int startX, int y, int direction)
{
    const auto colour = image.getPixelAt(startX, y);
    int x = startX;
    while (x >= 0 && x < image.getWidth()
           && image.getPixelAt(x, y) == colour)
        x += direction;
    return std::abs(x - startX);
}

bool writePresentationSnapshot(juce::Component& component,
                               const juce::File& outputFile)
{
    constexpr float exportScale = 2.0f;
    constexpr float logicalCornerRadius = 8.0f;
    const auto source = component.createComponentSnapshot(
        component.getLocalBounds(), false, exportScale);
    if (!source.isValid())
        return false;

    auto rounded = source.convertedToFormat(juce::Image::ARGB);
    const int radius = juce::roundToInt(logicalCornerRadius * exportScale);
    const auto fadeCornerPixel = [&] (int x, int y, float centreX, float centreY) {
        const float dx = static_cast<float>(x) + 0.5f - centreX;
        const float dy = static_cast<float>(y) + 0.5f - centreY;
        const float coverage = juce::jlimit(
            0.0f, 1.0f, static_cast<float>(radius) + 0.5f - std::hypot(dx, dy));
        if (coverage < 1.0f)
        {
            const auto colour = rounded.getPixelAt(x, y);
            rounded.setPixelAt(x, y, colour.withMultipliedAlpha(coverage));
        }
    };
    for (int y = 0; y < radius; ++y)
    {
        for (int x = 0; x < radius; ++x)
        {
            fadeCornerPixel(x, y, static_cast<float>(radius),
                            static_cast<float>(radius));
            fadeCornerPixel(rounded.getWidth() - 1 - x, y,
                            static_cast<float>(rounded.getWidth() - radius),
                            static_cast<float>(radius));
            fadeCornerPixel(x, rounded.getHeight() - 1 - y,
                            static_cast<float>(radius),
                            static_cast<float>(rounded.getHeight() - radius));
            fadeCornerPixel(rounded.getWidth() - 1 - x,
                            rounded.getHeight() - 1 - y,
                            static_cast<float>(rounded.getWidth() - radius),
                            static_cast<float>(rounded.getHeight() - radius));
        }
    }

    juce::MemoryOutputStream pngData;
    juce::PNGImageFormat png;
    return png.writeImageToStream(rounded, pngData)
        && outputFile.replaceWithData(pngData.getData(), pngData.getDataSize());
}
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor processor;
    processor.setPlayConfigDetails(2, 2, 48000.0, 512);
    processor.prepareToPlay(48000.0, 512);

    std::unique_ptr<juce::AudioProcessorEditor, ActiveEditorDeleter> editor(
        processor.createEditorAndMakeActive(), ActiveEditorDeleter { &processor });
    if (editor == nullptr || dynamic_cast<Radar2PluginEditor*>(editor.get()) == nullptr)
    {
        std::cerr << "NatAmbio editor factory returned the wrong implementation\n";
        return 1;
    }

    if (editor->getWidth() != Radar2EditorMetrics::collapsedWidth
        || editor->getHeight() != Radar2EditorMetrics::collapsedHeight)
    {
        std::cerr << "Unexpected NatAmbio editor dimensions\n";
        return 1;
    }

    int horizontalCount = 0;
    int verticalCount = 0;
    int rotaryCount = 0;
    bool foundBassRolloffLabel = false;
    bool foundLegacyBassLabel = false;
    bool foundLegacyRadiusMode = false;
    bool foundFrontLegend = false;
    bool foundAmbienceLegend = false;
    bool foundLegacyNaeGainLegend = false;
    juce::Label* bassRolloffLegend = nullptr;
    juce::Label* ildLegend = nullptr;
    juce::Label* responseLegend = nullptr;
    juce::Slider* outputTrim = nullptr;
    juce::Slider* frontGain = nullptr;
    juce::Slider* ambienceGain = nullptr;
    juce::Slider* windowBlocks = nullptr;
    juce::Slider* ildGain = nullptr;
    juce::Slider* azimuth = nullptr;
    juce::Slider* itd = nullptr;
    juce::Slider* ildAlpha = nullptr;
    juce::Slider* bassRolloff = nullptr;
    juce::Slider* ambienceBalance = nullptr;
    juce::Slider* frontBalance = nullptr;
    juce::Slider* ildGainRight = nullptr;
    juce::Slider* itdRight = nullptr;
    juce::Slider* radarResponse = nullptr;
    juce::ToggleButton* bypass = nullptr;
    juce::ToggleButton* symCompare = nullptr;
    Radar2StatsComponent* stats = nullptr;
    XtcRadarComponent* radar = nullptr;
    ClassicRadarComponent* classicRadar = nullptr;
    juce::TextButton* fieldToggle = nullptr;

    const auto inspect = [&] (auto&& self, juce::Component& component) -> void {
        if (auto* label = dynamic_cast<juce::Label*>(&component))
        {
            foundBassRolloffLabel |= label->getText() == "BASS ROLLOFF";
            foundLegacyBassLabel |= label->getText().containsIgnoreCase("6 DB/OCT BELOW");
            foundFrontLegend |= label->getText() == "FRONT";
            foundAmbienceLegend |= label->getText() == "AMBIENCE";
            foundLegacyNaeGainLegend |= label->getText() == "FRONT GAIN"
                || label->getText() == "AMBIENCE GAIN";
            if (label->getText() == "BASS ROLLOFF") bassRolloffLegend = label;
            if (label->getText() == "ILD GAIN") ildLegend = label;
            if (label->getText() == "RESPONSE") responseLegend = label;
        }
        if (auto* slider = dynamic_cast<juce::Slider*>(&component))
        {
            switch (slider->getSliderStyle())
            {
                case juce::Slider::LinearHorizontal: ++horizontalCount; break;
                case juce::Slider::LinearVertical: ++verticalCount; break;
                case juce::Slider::RotaryHorizontalVerticalDrag: ++rotaryCount; break;
                default: break;
            }
            if (slider->getName() == "Output Trim") outputTrim = slider;
            if (slider->getName() == "NAE Front Gain") frontGain = slider;
            if (slider->getName() == "NAE Ambience Gain") ambienceGain = slider;
            if (slider->getName() == "NAE Window Blocks") windowBlocks = slider;
            if (slider->getName() == "XTC ILD Gain") ildGain = slider;
            if (slider->getName() == "XTC Azimuth") azimuth = slider;
            if (slider->getName() == "XTC ITD") itd = slider;
            if (slider->getName() == "XTC ILD Alpha") ildAlpha = slider;
            if (slider->getName() == "XTC Bass Rolloff") bassRolloff = slider;
            if (slider->getName() == "NAE Ambience Balance") ambienceBalance = slider;
            if (slider->getName() == "NAE Front Balance") frontBalance = slider;
            if (slider->getName() == "XTC ILD Right") ildGainRight = slider;
            if (slider->getName() == "XTC ITD Right") itdRight = slider;
            if (slider->getName() == "Radar Response") radarResponse = slider;
        }
        if (auto* value = dynamic_cast<Radar2StatsComponent*>(&component)) stats = value;
        if (auto* value = dynamic_cast<XtcRadarComponent*>(&component)) radar = value;
        if (auto* value = dynamic_cast<ClassicRadarComponent*>(&component)) classicRadar = value;
        if (auto* button = dynamic_cast<juce::ToggleButton*>(&component))
        {
            if (button->getName() == "Bypass") bypass = button;
            if (button->getName() == "XTC Symmetric Compare") symCompare = button;
        }
        if (auto* button = dynamic_cast<juce::TextButton*>(&component))
        {
            if (button->getName() == "PCA Field Visibility") fieldToggle = button;
            foundLegacyRadiusMode |= button->getName() == "Radar Radius Mode";
        }
        for (int child = 0; child < component.getNumChildComponents(); ++child)
            self(self, *component.getChildComponent(child));
    };
    inspect(inspect, *editor);

    // Scope and Radar are both retained in the hierarchy so a listener click
    // can switch views without recreating either telemetry component. Only one
    // Response control is visible at a time, but both are real horizontal
    // faders in the editor tree.
    // Nine original faders plus Front and Ambience Balance and the two
    // right-speaker rows (hidden until ASYM is on, but present in the hierarchy).
    if (horizontalCount != 13 || verticalCount != 2 || rotaryCount != 0)
    {
        std::cerr << "NatAmbio must expose nine horizontal and two vertical faders\n";
        return 1;
    }

    if (outputTrim == nullptr || frontGain == nullptr || ambienceGain == nullptr
        || windowBlocks == nullptr || ildGain == nullptr || azimuth == nullptr
        || itd == nullptr || ildAlpha == nullptr || bassRolloff == nullptr
        || ildGainRight == nullptr || itdRight == nullptr
        || ambienceBalance == nullptr || frontBalance == nullptr
        || ildGainRight->isVisible() || itdRight->isVisible()
        || radarResponse == nullptr
        || stats == nullptr || radar == nullptr || classicRadar == nullptr || !foundBassRolloffLabel
        || bassRolloffLegend == nullptr || ildLegend == nullptr
        || responseLegend == nullptr
        || bypass == nullptr || symCompare == nullptr || fieldToggle == nullptr || foundLegacyRadiusMode
        || foundLegacyBassLabel || !foundFrontLegend || !foundAmbienceLegend
        || foundLegacyNaeGainLegend)
    {
        std::cerr << "NatAmbio control hierarchy or Bass Rolloff naming is incomplete\n";
        return 1;
    }

    const auto bassLegendFont = bassRolloffLegend->getFont();
    const auto responseLegendFont = responseLegend->getFont();
    if (std::abs(bassLegendFont.getHeight() - responseLegendFont.getHeight()) > 0.01f
        || bassLegendFont.isBold() != responseLegendFont.isBold()
        || std::abs(bassLegendFont.getExtraKerningFactor()
                    - responseLegendFont.getExtraKerningFactor()) > 0.001f)
    {
        std::cerr << "Radar response typography drifted from parameter legends\n";
        return 1;
    }

    if (radarResponse->getMinimum() != 0.0
        || radarResponse->getMaximum() != 600.0
        || radarResponse->getValue() != 300.0
        || radarResponse->getY() < radar->getHeight() * 3 / 4
        || radarResponse->getWidth() < radar->getWidth() / 2)
    {
        std::cerr << "Radar response control has lost its lower visual hierarchy\n";
        return 1;
    }

    if (stats->isOpaque())
    {
        std::cerr << "NatAmbio header statistics must composite transparently\n";
        return 1;
    }

    const auto collapsedMetadataX = stats->getMetadataXPositions();
    if (collapsedMetadataX != std::array<int, 3> { 0, 0, 0 })
    {
        std::cerr << "NatAmbio compact view must not expose expanded system metadata\n";
        return 1;
    }
    const int collapsedFoldX = editor->getLocalArea(
        fieldToggle, fieldToggle->getLocalBounds()).getCentreX();
    const int collapsedFoldY = editor->getLocalArea(
        fieldToggle, fieldToggle->getLocalBounds()).getCentreY();
    const auto collapsedGripSnapshot = editor->createComponentSnapshot(
        editor->getLocalBounds(), false, 1.0f);
    const int collapsedLeftGrip = solidColourRun(
        collapsedGripSnapshot, collapsedFoldX, collapsedFoldY + 8, -1);
    const std::array<juce::Rectangle<int>, 8> collapsedControlBounds {
        frontGain->getBounds(), ambienceGain->getBounds(), windowBlocks->getBounds(),
        ildGain->getBounds(), azimuth->getBounds(), itd->getBounds(),
        ildAlpha->getBounds(), bassRolloff->getBounds()
    };

    if (radar->isVisible() || classicRadar->isVisible() || stats->getMeterWidth() != 0
        || outputTrim->isVisible() || bypass->isVisible()
        || fieldToggle->getButtonText() != ">")
    {
        std::cerr << "NatAmbio must open in its compact sound-control view\n";
        return 1;
    }

    fieldToggle->onClick();
    const int expandedFoldX = editor->getLocalArea(
        fieldToggle, fieldToggle->getLocalBounds()).getCentreX();
    const int expandedFoldY = editor->getLocalArea(
        fieldToggle, fieldToggle->getLocalBounds()).getCentreY();
    const auto expandedGripSnapshot = editor->createComponentSnapshot(
        editor->getLocalBounds(), false, 1.0f);
    const int expandedLeftGrip = solidColourRun(
        expandedGripSnapshot, expandedFoldX, expandedFoldY + 8, -1);
    const int expandedRightGrip = solidColourRun(
        expandedGripSnapshot, expandedFoldX, expandedFoldY + 8, 1);
    const std::array<juce::Rectangle<int>, 8> expandedControlBounds {
        frontGain->getBounds(), ambienceGain->getBounds(), windowBlocks->getBounds(),
        ildGain->getBounds(), azimuth->getBounds(), itd->getBounds(),
        ildAlpha->getBounds(), bassRolloff->getBounds()
    };
    if (editor->getWidth() != Radar2EditorMetrics::defaultWidth
        || editor->getHeight() != Radar2EditorMetrics::defaultHeight
        || !radar->isVisible() || classicRadar->isVisible() || stats->getMeterWidth() < 150
        || !outputTrim->isVisible() || !bypass->isVisible()
        || fieldToggle->getButtonText() != "<"
        || stats->getMetadataXPositions() == collapsedMetadataX
        || expandedFoldX != collapsedFoldX
        || std::abs(expandedLeftGrip - collapsedLeftGrip) > 1
        || std::abs(expandedRightGrip - collapsedLeftGrip) > 1
        || expandedControlBounds != collapsedControlBounds)
    {
        std::cerr << "NatAmbio field expansion moved the fold axis or control panel\n";
        return 1;
    }

    if (! radar->onListenerClicked)
    {
        std::cerr << "NatAmbio Scope view lost its listener-reticle switch\n";
        return 1;
    }
    radar->onListenerClicked();
    if (radar->isVisible() || ! classicRadar->isVisible())
    {
        std::cerr << "NatAmbio listener-reticle switch did not reveal Radar\n";
        return 1;
    }
    if (! classicRadar->onListenerClicked)
    {
        std::cerr << "NatAmbio Radar view lost its listener-reticle switch\n";
        return 1;
    }
    classicRadar->onListenerClicked();
    if (! radar->isVisible() || classicRadar->isVisible())
    {
        std::cerr << "NatAmbio listener-reticle switch did not restore Scope\n";
        return 1;
    }

    if (frontGain->getX() >= ambienceGain->getX()
        || frontGain->getBounds().intersects(ambienceGain->getBounds())
        || outputTrim->getWidth() >= ildGain->getWidth()
        || stats->getWidth() <= outputTrim->getWidth()
        || stats->getMeterWidth() < 150
        || !static_cast<bool>(outputTrim->getProperties().getWithDefault(
            "natambioDarkValue", false))
        || static_cast<int>(ildGain->getProperties().getWithDefault(
            "natambioRailInset", 0)) != 8
        || outputTrim->getBottom() >= frontGain->getY()
        || stats->getBottom() >= frontGain->getY()
        || radar->getBounds().intersects(ildGain->getBounds())
        || radar->getBounds().intersects(bassRolloff->getBounds())
        || radar->getHeight() < 290
        || std::abs(windowBlocks->getBottom() - bassRolloff->getBottom()) > 2)
    {
        std::cerr << "NatAmbio visual hierarchy or region isolation regressed\n";
        return 1;
    }

    const auto scopeLayout = radar->getScopeLayoutForTesting();
    const float railSpan = scopeLayout.railRight.x - scopeLayout.railLeft.x;
    const float speakerSpan = scopeLayout.rightSource.x - scopeLayout.leftSource.x;
    if (std::abs(railSpan - speakerSpan) > 0.01f
        || std::abs(scopeLayout.railLeft.x - scopeLayout.leftSource.x) > 0.01f
        || std::abs(scopeLayout.railRight.x - scopeLayout.rightSource.x) > 0.01f
        || scopeLayout.railY + 16.0f >= scopeLayout.aperture.y
        || scopeLayout.aperture.y >= scopeLayout.listener.y
        || scopeLayout.listener.y >= static_cast<float>(radarResponse->getY())
        || scopeLayout.telemetry.topCentre.y <= scopeLayout.railY
        || scopeLayout.telemetry.topCentre.y
                >= scopeLayout.telemetry.bottomCentre.y
        || scopeLayout.telemetry.bottomCentre.y
                >= static_cast<float>(radarResponse->getY())
        || scopeLayout.telemetry.fieldHalfSpan <= 0.0f
        || scopeLayout.telemetry.fieldHalfSpan
                >= scopeLayout.telemetry.latticeHalfSpan
        || std::abs(scopeLayout.outerHalfWidth
                    - scopeLayout.telemetry.latticeHalfSpan) > 0.01f
        || natambio::ui::pcaFieldReach
                + natambio::ui::pcaAuraMaxExtension >= 1.0f)
    {
        std::cerr << "Radar scope rail, aperture, field, or response order regressed\n";
        return 1;
    }

    const std::array<int, 4> xtcControlGaps {
        azimuth->getY() - ildGain->getBottom(),
        itd->getY() - azimuth->getBottom(),
        ildAlpha->getY() - itd->getBottom(),
        bassRolloff->getY() - ildAlpha->getBottom()
    };
    const auto [smallestXtcGap, largestXtcGap] = std::minmax_element(
        xtcControlGaps.begin(), xtcControlGaps.end());
    if (ildGain->getHeight() != bassRolloff->getHeight()
        || *smallestXtcGap < 20
        || *largestXtcGap - *smallestXtcGap > 1)
    {
        std::cerr << "XTC control blocks lost their equal compact rhythm\n";
        return 1;
    }

    const auto ildRail = ildGain->getLookAndFeel().getSliderLayout(*ildGain).sliderBounds;
    const auto responseRail = radarResponse->getLookAndFeel()
                                  .getSliderLayout(*radarResponse).sliderBounds;
    const auto ildRailInEditor = editor->getLocalArea(ildGain, ildRail);
    const auto responseRailInEditor = editor->getLocalArea(radarResponse, responseRail);
    const auto ildLegendInEditor = editor->getLocalArea(
        ildLegend, ildLegend->getLocalBounds());
    const auto responseLegendInEditor = editor->getLocalArea(
        responseLegend, responseLegend->getLocalBounds());
    const int ildMetadataToRail = ildRailInEditor.getCentreY()
                                - ildLegendInEditor.getCentreY();
    const int responseMetadataToRail = responseRailInEditor.getCentreY()
                                     - responseLegendInEditor.getCentreY();
    if (std::abs(ildMetadataToRail - responseMetadataToRail) > 3)
    {
        std::cerr << "Response and XTC metadata-to-rail spacing diverged\n";
        return 1;
    }

    const auto responseInEditor = editor->getLocalArea(
        radarResponse, radarResponse->getLocalBounds());
    const auto windowInEditor = editor->getLocalArea(
        windowBlocks, windowBlocks->getLocalBounds());
    if (responseInEditor.getWidth() < radar->getWidth() * 7 / 10
        || responseInEditor.getWidth() > radar->getWidth() * 82 / 100
        || std::abs(responseInEditor.getBottom() - windowInEditor.getBottom()) > 2)
    {
        std::cerr << "Radar lower-register proportions regressed\n";
        return 1;
    }

    if (!static_cast<bool>(windowBlocks->getProperties().getWithDefault(
            "natambioDetents", false))
        || static_cast<int>(windowBlocks->getProperties().getWithDefault(
            "natambioDetentCount", 0)) != 20
        || bassRolloff->getTextFromValue(200.0) != "200 Hz"
        || !bassRolloff->getDescription().containsIgnoreCase("6 dB per octave"))
    {
        std::cerr << "NatAmbio stepped memory or Bass Rolloff semantics regressed\n";
        return 1;
    }

    if (frontGain->getMinimum() != -6.0 || frontGain->getMaximum() != 6.0
        || ambienceGain->getMinimum() != -6.0 || ambienceGain->getMaximum() != 6.0)
    {
        std::cerr << "NatAmbio NAE gains must remain symmetric around 0 dB\n";
        return 1;
    }

    // Some hosts render alternating small blocks in bursts, then play from
    // an output buffer for substantially longer than one UI frame. The Radar
    // must retain the last honest PCA state across that gap instead of treating
    // 180 ms without a callback as stopped transport.
    juce::AudioBuffer<float> burstAudio(2, 278);
    juce::MidiBuffer burstMidi;
    double phase = 0.0;
    for (int block = 0; block < 48; ++block)
    {
        const int blockSize = (block & 1) == 0 ? 278 : 277;
        burstAudio.setSize(2, blockSize, false, false, false);
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const float left = 0.28f * std::sin(static_cast<float>(phase));
            const float right = 0.16f * std::sin(static_cast<float>(phase + 0.37));
            burstAudio.setSample(0, sample, left);
            burstAudio.setSample(1, sample, right);
            phase += 2.0 * juce::MathConstants<double>::pi * 330.0 / 48000.0;
        }
        processor.processBlock(burstAudio, burstMidi);
        radar->pollTelemetryForTesting();
    }
    const float extentBeforeBufferedGap = radar->getRadialExtentForTesting();
    if (!radar->isTransportFreshForTesting()
        || std::abs(extentBeforeBufferedGap - natambio::ui::pcaFieldReach) > 0.01f
        || radar->getAuraStrengthForTesting() > 0.05f)
    {
        std::cerr << "Radar did not preserve its fixed PCA core at steady level\n";
        return 1;
    }
    juce::Thread::sleep(650);
    radar->pollTelemetryForTesting();
    if (!radar->isTransportFreshForTesting()
        || radar->getRadialExtentForTesting() < extentBeforeBufferedGap * 0.9f)
    {
        std::cerr << "Radar expired during a buffered host callback gap\n";
        return 1;
    }

    auto snapshot = editor->createComponentSnapshot(editor->getLocalBounds(), false, 1.0f);
    if (!snapshot.isValid()
        || snapshot.getWidth() != Radar2EditorMetrics::defaultWidth
        || snapshot.getHeight() != Radar2EditorMetrics::defaultHeight
        || snapshot.getPixelAt(0, 0).getAlpha() == 0)
    {
        std::cerr << "NatAmbio editor did not render a valid opaque snapshot\n";
        return 1;
    }

    if (argc > 1)
    {
        const juce::File outputFile(argv[1]);
        if (!writePresentationSnapshot(*editor, outputFile))
        {
            std::cerr << "Could not write NatAmbio editor snapshot\n";
            return 1;
        }
    }

    editor->setSize(Radar2EditorMetrics::minimumWidth, Radar2EditorMetrics::minimumHeight);
    if (stats->getMeterWidth() < 130
        || radar->getBounds().intersects(ildGain->getBounds())
        || radar->getBounds().intersects(bassRolloff->getBounds()))
    {
        std::cerr << "Minimum NatAmbio layout collapsed or overlapped\n";
        return 1;
    }

    fieldToggle->onClick();
    if (editor->getWidth() != Radar2EditorMetrics::collapsedWidth
        || editor->getHeight() != Radar2EditorMetrics::collapsedHeight
        || radar->isVisible() || stats->getMeterWidth() != 0
        || outputTrim->isVisible() || bypass->isVisible()
        || fieldToggle->getButtonText() != ">")
    {
        std::cerr << "NatAmbio field did not collapse as one complete module\n";
        return 1;
    }

    if (stats->getMetadataXPositions() != collapsedMetadataX)
    {
        std::cerr << "NatAmbio compact view retained expanded system metadata\n";
        return 1;
    }

    if (argc > 2)
    {
        const juce::File outputFile(argv[2]);
        if (!writePresentationSnapshot(*editor, outputFile))
            return 1;
    }

    fieldToggle->onClick();
    if (editor->getWidth() != Radar2EditorMetrics::defaultWidth || !radar->isVisible())
    {
        std::cerr << "NatAmbio field did not restore\n";
        return 1;
    }

    radarResponse->setValue(120.0, juce::sendNotificationSync);
    if (processor.getRadarResponseMs() != 120.0f)
    {
        std::cerr << "Radar response did not reach processor-owned UI state\n";
        return 1;
    }

    editor.reset();
    editor.reset(processor.createEditorAndMakeActive());
    auto* reopenedResponse = editor != nullptr
        ? findSliderNamed(*editor, "Radar Response") : nullptr;
    auto* reopenedRadar = editor != nullptr
        ? findFirstComponent<XtcRadarComponent>(*editor) : nullptr;
    if (reopenedResponse == nullptr || reopenedRadar == nullptr
        || reopenedResponse->getValue() != 120.0)
    {
        std::cerr << "Radar response did not survive editor recreation\n";
        return 1;
    }

    juce::MemoryBlock responseState;
    processor.getStateInformation(responseState);
    processor.setRadarResponseMs(PluginState::radarResponseDefaultMs);
    reopenedRadar->pollTelemetryForTesting();
    if (reopenedResponse->getValue() != PluginState::radarResponseDefaultMs)
    {
        std::cerr << "Open Radar editor did not follow processor UI state\n";
        return 1;
    }

    processor.setStateInformation(responseState.getData(),
                                  static_cast<int>(responseState.getSize()));
    reopenedRadar->pollTelemetryForTesting();
    if (reopenedResponse->getValue() != 120.0)
    {
        std::cerr << "Open Radar editor did not follow late host state restoration\n";
        return 1;
    }

    editor.reset();
    processor.releaseResources();
    std::cout << "PASS: NatAmbio sound-first editor rendered\n";
    return 0;
}
