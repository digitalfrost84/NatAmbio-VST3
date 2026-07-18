#include "ControlPanel.h"
#include "../../PluginProcessor.h"
#include "../../Parameters.h"
#include "../Theme.h"
#include "../LookAndFeel.h"
#include "../../Utilities/DebugLog.h"

#include <algorithm>
#include <array>
#include <cmath>

//==============================================================================
//  Numeric formatting helpers (unchanged behaviour, preserved from prior wiring)
//==============================================================================
namespace
{
    double roundToStep(double value, double step)
    {
        if (step <= 0.0)
            return value;
        auto rounded = std::round(value / step) * step;
        return std::abs(rounded) < 0.0001 ? 0.0 : rounded;
    }

    double parseTextNumber(juce::String text, double step)
    {
        text = text.retainCharacters("-0123456789.,");
        text = text.replaceCharacter(',', '.');
        return roundToStep(text.getDoubleValue(), step);
    }

    juce::String formatNumber(double value, double step, int decimals)
    {
        return juce::String(roundToStep(value, step), decimals);
    }

    void configureValueText(juce::Slider& slider, double step, int decimals)
    {
        slider.textFromValueFunction = [step, decimals] (double v) {
            return formatNumber(v, step, decimals);
        };
        slider.valueFromTextFunction = [step] (const juce::String& t) {
            return parseTextNumber(t, step);
        };
    }

    double xtcIldParameterToDisplay(double attenuationDb)
    {
        return -roundToStep(attenuationDb, PluginParameters::xtcIldStep);
    }

    double xtcIldDisplayToParameter(double displayedGainDb)
    {
        return std::abs(parseTextNumber(juce::String(displayedGainDb), PluginParameters::xtcIldStep));
    }

    float componentScale(const juce::Component& c)
    {
        return juce::jmax(1.0f, juce::Component::getApproximateScaleFactorForComponent(&c));
    }

    float snap(float v, float scale) { return std::round(v * scale) / scale; }
}

//==============================================================================
ControlPanel::ControlPanel(PluginProcessor& p) : processor(p)
{
    DEBUG_LOG("ControlPanel::constructor");
    setupControls();
    setOpaque(true);
}

//==============================================================================
//  Control creation + parameter attachments.
//==============================================================================
void ControlPanel::setupControls()
{
    auto configureRowLabel = [] (juce::Label& label) {
        label.setJustificationType(juce::Justification::centredLeft);
        label.setFont(Theme::Typography::makeFont(12.0f, juce::Font::bold));
        label.setColour(juce::Label::textColourId, Theme::Colors::Ink());
        label.setBorderSize(juce::BorderSize<int>(0));
    };

    auto configureGroupLabel = [] (juce::Label& label) {
        label.setJustificationType(juce::Justification::centredLeft);
        label.setFont(Theme::Typography::makeFont(12.0f, juce::Font::bold));
        label.setColour(juce::Label::textColourId, Theme::Colors::Ink());
        label.setBorderSize(juce::BorderSize<int>(0));
    };

    auto configureUnitLabel = [] (juce::Label& label) {
        label.setJustificationType(juce::Justification::centredLeft);
        label.setFont(Theme::Typography::getMonoFont(11.0f));
        label.setColour(juce::Label::textColourId, Theme::Colors::Ink());
        label.setBorderSize(juce::BorderSize<int>(0));
    };

    auto configureStateLabel = [] (juce::Label& label) {
        label.setJustificationType(juce::Justification::centredLeft);
        label.setFont(Theme::Typography::makeFont(12.0f, juce::Font::bold));
        label.setColour(juce::Label::textColourId, Theme::Colors::Ink());
        label.setBorderSize(juce::BorderSize<int>(0));
    };

    auto configureSlider = [] (juce::Slider& slider) {
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false,
                               NatAmbioLookAndFeel::kValueBoxWidth,
                               NatAmbioLookAndFeel::kValueBoxHeight);
        slider.setMouseDragSensitivity(220);
        slider.setColour(juce::Slider::textBoxTextColourId, juce::Colours::black);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::white);
        slider.setColour(juce::Slider::textBoxOutlineColourId, Theme::Colors::Outline());
        slider.setColour(juce::Slider::textBoxHighlightColourId, Theme::Colors::PrimaryLight());
    };

    // ── DSP telemetry (isolated, opaque sub-component) ───────────────────
    dspStatsComponent = std::make_unique<DSPStatsComponent>(processor);
    addAndMakeVisible(dspStatsComponent.get());

    // ── SYSTEM group ─────────────────────────────────────────────────────
    systemGroupLabel = std::make_unique<juce::Label>("SystemGroup", "SYSTEM");
    configureGroupLabel(*systemGroupLabel);
    addAndMakeVisible(systemGroupLabel.get());

    bypassLabel = std::make_unique<juce::Label>("BypassLabel", "BYPASS");
    configureRowLabel(*bypassLabel);
    addAndMakeVisible(bypassLabel.get());

    bypassButton = std::make_unique<juce::ToggleButton>("");
    addAndMakeVisible(bypassButton.get());
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getAPVTS(), PluginParameters::bypassID, *bypassButton);

    bypassState = std::make_unique<juce::Label>("BypassState", "OFF");
    configureStateLabel(*bypassState);
    addAndMakeVisible(bypassState.get());
    bypassButton->onStateChange = [this] {
        if (bypassState) bypassState->setText(bypassButton->getToggleState() ? "ON" : "OFF",
                                              juce::dontSendNotification);
    };

    outputTrimLabel = std::make_unique<juce::Label>("OutputTrimLabel", "OUTPUT TRIM");
    configureRowLabel(*outputTrimLabel);
    addAndMakeVisible(outputTrimLabel.get());

    outputTrimSlider = std::make_unique<juce::Slider>();
    outputTrimSlider->setRange(PluginParameters::outputTrimMin,
                               PluginParameters::outputTrimMax,
                               PluginParameters::outputTrimStep);
    configureSlider(*outputTrimSlider);
    configureValueText(*outputTrimSlider, PluginParameters::outputTrimStep, 1);
    addAndMakeVisible(outputTrimSlider.get());
    outputTrimAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), PluginParameters::outputTrimID, *outputTrimSlider);

    outputTrimUnit = std::make_unique<juce::Label>("OutputTrimUnit", "dB");
    configureUnitLabel(*outputTrimUnit);
    addAndMakeVisible(outputTrimUnit.get());

    // ── NAE group ────────────────────────────────────────────────────────
    naeGroupLabel = std::make_unique<juce::Label>("NAEGroup", "NAE");
    configureGroupLabel(*naeGroupLabel);
    addAndMakeVisible(naeGroupLabel.get());

    naeFrontGainLabel = std::make_unique<juce::Label>("NAEFrontLabel", "FRONT GAIN");
    configureRowLabel(*naeFrontGainLabel);
    addAndMakeVisible(naeFrontGainLabel.get());

    naeFrontGainSlider = std::make_unique<juce::Slider>();
    naeFrontGainSlider->setRange(PluginParameters::naeFrontGainMin,
                                 PluginParameters::naeFrontGainMax,
                                 PluginParameters::naeFrontGainStep);
    configureSlider(*naeFrontGainSlider);
    configureValueText(*naeFrontGainSlider, PluginParameters::naeFrontGainStep, 1);
    addAndMakeVisible(naeFrontGainSlider.get());
    naeFrontGainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), PluginParameters::naeFrontGainID, *naeFrontGainSlider);

    naeFrontGainUnit = std::make_unique<juce::Label>("NAEFrontUnit", "dB");
    configureUnitLabel(*naeFrontGainUnit);
    addAndMakeVisible(naeFrontGainUnit.get());

    naeAmbienceGainLabel = std::make_unique<juce::Label>("NAEAmbLabel", "AMBIENCE GAIN");
    configureRowLabel(*naeAmbienceGainLabel);
    addAndMakeVisible(naeAmbienceGainLabel.get());

    naeAmbienceGainSlider = std::make_unique<juce::Slider>();
    naeAmbienceGainSlider->setRange(PluginParameters::naeAmbienceGainMin,
                                    PluginParameters::naeAmbienceGainMax,
                                    PluginParameters::naeAmbienceGainStep);
    configureSlider(*naeAmbienceGainSlider);
    configureValueText(*naeAmbienceGainSlider, PluginParameters::naeAmbienceGainStep, 1);
    addAndMakeVisible(naeAmbienceGainSlider.get());
    naeAmbienceGainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), PluginParameters::naeAmbienceGainID, *naeAmbienceGainSlider);

    naeAmbienceGainUnit = std::make_unique<juce::Label>("NAEAmbUnit", "dB");
    configureUnitLabel(*naeAmbienceGainUnit);
    addAndMakeVisible(naeAmbienceGainUnit.get());

    naeWindowLengthLabel = std::make_unique<juce::Label>("NAEWindowLabel", "WINDOW BLOCKS");
    configureRowLabel(*naeWindowLengthLabel);
    addAndMakeVisible(naeWindowLengthLabel.get());

    naeWindowLengthSlider = std::make_unique<juce::Slider>();
    naeWindowLengthSlider->setRange(PluginParameters::naeWindowLengthMin,
                                    PluginParameters::naeWindowLengthMax,
                                    PluginParameters::naeWindowLengthStep);
    configureSlider(*naeWindowLengthSlider);
    configureValueText(*naeWindowLengthSlider, PluginParameters::naeWindowLengthStep, 0);
    addAndMakeVisible(naeWindowLengthSlider.get());
    naeWindowLengthAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), PluginParameters::naeWindowLengthID, *naeWindowLengthSlider);

    // ── XTC group ────────────────────────────────────────────────────────
    xtcGroupLabel = std::make_unique<juce::Label>("XTCGroup", "XTC");
    configureGroupLabel(*xtcGroupLabel);
    addAndMakeVisible(xtcGroupLabel.get());

    xtcAzimuthLabel = std::make_unique<juce::Label>("XTCAzimuthLabel", "AZIMUTH");
    configureRowLabel(*xtcAzimuthLabel);
    addAndMakeVisible(xtcAzimuthLabel.get());

    xtcAzimuthSlider = std::make_unique<juce::Slider>();
    xtcAzimuthSlider->setRange(PluginParameters::xtcAzimuthMin,
                               PluginParameters::xtcAzimuthMax,
                               PluginParameters::xtcAzimuthStep);
    configureSlider(*xtcAzimuthSlider);
    configureValueText(*xtcAzimuthSlider, PluginParameters::xtcAzimuthStep, 0);
    addAndMakeVisible(xtcAzimuthSlider.get());
    xtcAzimuthAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), PluginParameters::xtcAzimuthID, *xtcAzimuthSlider);

    xtcAzimuthUnit = std::make_unique<juce::Label>("XTCAzimuthUnit", "deg");
    configureUnitLabel(*xtcAzimuthUnit);
    addAndMakeVisible(xtcAzimuthUnit.get());

    xtcItdLabel = std::make_unique<juce::Label>("XTCItdLabel", "ITD");
    configureRowLabel(*xtcItdLabel);
    addAndMakeVisible(xtcItdLabel.get());

    xtcItdSlider = std::make_unique<juce::Slider>();
    xtcItdSlider->setRange(PluginParameters::xtcItdMin,
                           PluginParameters::xtcItdMax,
                           PluginParameters::xtcItdStep);
    configureSlider(*xtcItdSlider);
    // ITD is stored in µs; display as ms with 2 decimals to match reference.
    xtcItdSlider->textFromValueFunction = [] (double v) {
        return juce::String(v / 1000.0, 2);
    };
    xtcItdSlider->valueFromTextFunction = [] (const juce::String& t) {
        return parseTextNumber(t, 0.001) * 1000.0;
    };
    addAndMakeVisible(xtcItdSlider.get());
    xtcItdAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), PluginParameters::xtcItdID, *xtcItdSlider);

    xtcItdUnit = std::make_unique<juce::Label>("XTCItdUnit", "ms");
    configureUnitLabel(*xtcItdUnit);
    addAndMakeVisible(xtcItdUnit.get());

    xtcIldLabel = std::make_unique<juce::Label>("XTCIldLabel", "ILD GAIN");
    configureRowLabel(*xtcIldLabel);
    addAndMakeVisible(xtcIldLabel.get());

    xtcIldSlider = std::make_unique<juce::Slider>();
    xtcIldSlider->setRange(-PluginParameters::xtcIldMax,
                           -PluginParameters::xtcIldMin,
                           PluginParameters::xtcIldStep);
    configureSlider(*xtcIldSlider);
    xtcIldSlider->textFromValueFunction = [] (double v) {
        return formatNumber(v, PluginParameters::xtcIldStep, 1);
    };
    xtcIldSlider->valueFromTextFunction = [] (const juce::String& text) {
        auto value = parseTextNumber(text, PluginParameters::xtcIldStep);
        if (value > 0.0) value = -value;
        return juce::jlimit(static_cast<double>(-PluginParameters::xtcIldMax),
                            static_cast<double>(-PluginParameters::xtcIldMin), value);
    };
    xtcIldSlider->onDragStart = [this] {
        if (xtcIldAttachment) { xtcIldAttachment->beginGesture(); xtcIldGestureActive = true; }
    };
    xtcIldSlider->onValueChange = [this] {
        if (updatingXtcIldFromParameter || xtcIldAttachment == nullptr || xtcIldSlider == nullptr)
            return;
        const auto parameterValue = static_cast<float>(xtcIldDisplayToParameter(xtcIldSlider->getValue()));
        if (xtcIldGestureActive) xtcIldAttachment->setValueAsPartOfGesture(parameterValue);
        else                     xtcIldAttachment->setValueAsCompleteGesture(parameterValue);
    };
    xtcIldSlider->onDragEnd = [this] {
        if (xtcIldAttachment && xtcIldGestureActive) xtcIldAttachment->endGesture();
        xtcIldGestureActive = false;
    };
    addAndMakeVisible(xtcIldSlider.get());
    if (auto* parameter = processor.getAPVTS().getParameter(PluginParameters::xtcIldID))
    {
        xtcIldAttachment = std::make_unique<juce::ParameterAttachment>(
            *parameter,
            [this] (float value) {
                if (xtcIldSlider == nullptr) return;
                updatingXtcIldFromParameter = true;
                xtcIldSlider->setValue(xtcIldParameterToDisplay(value), juce::dontSendNotification);
                updatingXtcIldFromParameter = false;
            });
        xtcIldAttachment->sendInitialUpdate();
    }

    xtcIldUnit = std::make_unique<juce::Label>("XTCIldUnit", "dB");
    configureUnitLabel(*xtcIldUnit);
    addAndMakeVisible(xtcIldUnit.get());

    xtcIldAlphaLabel = std::make_unique<juce::Label>("XTCAlphaLabel", "ILD ALPHA");
    configureRowLabel(*xtcIldAlphaLabel);
    addAndMakeVisible(xtcIldAlphaLabel.get());

    xtcIldAlphaSlider = std::make_unique<juce::Slider>();
    xtcIldAlphaSlider->setRange(PluginParameters::xtcIldAlphaMin,
                                PluginParameters::xtcIldAlphaMax,
                                PluginParameters::xtcIldAlphaStep);
    configureSlider(*xtcIldAlphaSlider);
    configureValueText(*xtcIldAlphaSlider, PluginParameters::xtcIldAlphaStep, 2);
    addAndMakeVisible(xtcIldAlphaSlider.get());
    xtcIldAlphaAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), PluginParameters::xtcIldAlphaID, *xtcIldAlphaSlider);

    xtcBassRolloffLabel = std::make_unique<juce::Label>("XTCBassRolloffLabel", "BASS ROLLOFF");
    configureRowLabel(*xtcBassRolloffLabel);
    addAndMakeVisible(xtcBassRolloffLabel.get());

    xtcBassRolloffSlider = std::make_unique<juce::Slider>();
    xtcBassRolloffSlider->setRange(PluginParameters::xtcIldSlopeStartMin,
                                   PluginParameters::xtcIldSlopeStartMax,
                                   PluginParameters::xtcIldSlopeStartStep);
    configureSlider(*xtcBassRolloffSlider);
    configureValueText(*xtcBassRolloffSlider, PluginParameters::xtcIldSlopeStartStep, 0);
    addAndMakeVisible(xtcBassRolloffSlider.get());
    xtcBassRolloffAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), PluginParameters::xtcIldSlopeStartID, *xtcBassRolloffSlider);

    xtcBassRolloffUnit = std::make_unique<juce::Label>("XTCBassRolloffUnit", "Hz");
    configureUnitLabel(*xtcBassRolloffUnit);
    addAndMakeVisible(xtcBassRolloffUnit.get());

    // Force every slider value box through the high-contrast LookAndFeel path.
    const auto refreshValueBox = [] (juce::Slider& slider) {
        slider.setColour(juce::Slider::textBoxTextColourId, juce::Colours::black);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::white);
        slider.setColour(juce::Slider::textBoxOutlineColourId, Theme::Colors::Outline());
        slider.setColour(juce::Slider::textBoxHighlightColourId, Theme::Colors::PrimaryLight());
        slider.lookAndFeelChanged();
    };

    for (auto* slider : { outputTrimSlider.get(), naeFrontGainSlider.get(),
                          naeAmbienceGainSlider.get(), naeWindowLengthSlider.get(),
                          xtcAzimuthSlider.get(), xtcItdSlider.get(), xtcIldSlider.get(),
                          xtcIldAlphaSlider.get(), xtcBassRolloffSlider.get() })
    {
        if (slider != nullptr)
            refreshValueBox(*slider);
    }

    DEBUG_LOG("ControlPanel::setupControls() - controls created and attached");
}

//==============================================================================
//  Static chrome. Never invalidated by the telemetry timer.
//==============================================================================
void ControlPanel::paint(juce::Graphics& g)
{
    const auto scale = componentScale(*this);
    auto bounds = getLocalBounds().toFloat();

    // Chassis.
    g.fillAll(Theme::Colors::Background());

    // Cream faceplate.
    auto faceplate = bounds.reduced(14.0f);
    g.setColour(Theme::Colors::Surface());
    g.fillRoundedRectangle(faceplate, 8.0f);
    g.setColour(Theme::Colors::Outline().withAlpha(0.6f));
    g.drawRoundedRectangle(faceplate, 8.0f, 1.0f);

    // Two-column split with a central hairline divider.
    auto content = faceplate.reduced(26.0f, 22.0f);
    const float columnGap = 40.0f;
    const float leftW = std::floor(content.getWidth() * 0.42f);
    auto leftCol  = content.withWidth(leftW);
    auto rightCol = content.withTrimmedLeft(leftW + columnGap);

    const float dividerX = snap(leftCol.getRight() + columnGap * 0.5f, scale);
    g.setColour(Theme::Colors::Hairline());
    g.drawLine(dividerX, content.getY(), dividerX, content.getBottom(), 1.0f);

    // Section underlines beneath group headers (drawn relationally against
    // the header baselines assigned in resized()).
    auto underline = [&] (juce::Label* header) {
        if (header == nullptr) return;
        const float y = snap((float) header->getBottom() + 4.0f, scale);
        const float x0 = (float) header->getX();
        const float x1 = (header->getRight() > dividerX)
                            ? faceplate.getRight() - 26.0f
                            : dividerX - columnGap * 0.5f - 4.0f;
        g.setColour(Theme::Colors::Ink().withAlpha(0.55f));
        g.drawLine(x0, y, x1, y, 1.0f);
    };
    underline(systemGroupLabel.get());
    underline(naeGroupLabel.get());
    underline(xtcGroupLabel.get());

    // Brand mark tucked below the DSP module, echoing the original NatAmbio
    // faceplate lockup without competing with the controls.
    constexpr float brandBlockH = 68.0f;
    const float dspBottom = dspStatsComponent != nullptr
        ? static_cast<float>(dspStatsComponent->getBottom())
        : faceplate.getBottom() - 24.0f - brandBlockH;
    const float brandY = std::clamp(dspBottom + 22.0f,
                                    content.getY() + 150.0f,
                                    faceplate.getBottom() - 18.0f - brandBlockH);
    g.setColour(Theme::Colors::Ink());
    g.setFont(Theme::Typography::makeFont(36.0f, juce::Font::bold));
    g.drawText("NatAmbio",
               juce::Rectangle<float>(leftCol.getX(), brandY, leftCol.getWidth(), 44.0f)
                   .toNearestInt(),
               juce::Justification::centredLeft, false);
    auto subtitleFont = Theme::Typography::makeFont(13.0f);
    subtitleFont.setExtraKerningFactor(0.22f);
    g.setFont(subtitleFont);
    g.setColour(Theme::Colors::Ink().withAlpha(0.62f));
    g.drawText("NATURAL AMBIENCE",
               juce::Rectangle<float>(leftCol.getX() + 2.0f, brandY + 47.0f, leftCol.getWidth(), 18.0f)
                   .toNearestInt(),
               juce::Justification::centredLeft, false);

}

//==============================================================================
//  Relational layout. All coordinates derived from the current bounds; the
//  only literals are proportional constants and fixed control heights.
//==============================================================================
void ControlPanel::resized()
{
    auto bounds = getLocalBounds();

    // ── Faceplate + two columns ──────────────────────────────────────────
    auto faceplate = bounds.reduced(14);
    auto content   = faceplate.reduced(26, 22);
    const int columnGap = 40;
    const int leftW = (int) std::floor(content.getWidth() * 0.42f);
    auto leftCol  = content.withWidth(leftW);
    auto rightCol = content.withTrimmedLeft(leftW + columnGap);

    // Shared row metrics. Compress only the vertical whitespace near the
    // advertised minimum editor height so every restored XTC row remains
    // usable without shrinking the controls themselves.
    constexpr int kRowH      = 26;   // control row height
    constexpr int kGroupH    = 18;   // group header height
    const float density = juce::jlimit(0.0f, 1.0f,
        (static_cast<float>(content.getHeight()) - 298.0f) / 40.0f);
    const int kRowGap = static_cast<int>(std::lround(4.0f + 4.0f * density));
    const int kGroupGap = static_cast<int>(std::lround(11.0f + 3.0f * density));
    const int kSectionGap = static_cast<int>(std::lround(4.0f + 6.0f * density));
    constexpr int kLabelW    = 120;  // left label column
    constexpr int kUnitW     = 34;
    constexpr int kUnitGap   = 8;
    constexpr int kToggleW   = 44;
    constexpr int kToggleH   = 22;

    // Places a labelled horizontal slider with a trailing value box + unit.
    auto placeSliderRow = [&] (juce::Rectangle<int> area, int y,
                               juce::Label* label, juce::Slider* slider, juce::Label* unit)
    {
        auto row = juce::Rectangle<int>(area.getX(), y, area.getWidth(), kRowH);
        label->setBounds(row.removeFromLeft(kLabelW));

        auto unitArea  = row.removeFromRight(kUnitW);
        row.removeFromRight(kUnitGap);
        // The slider owns [track | value-box]; the LookAndFeel caps the box.
        slider->setBounds(row);
        if (unit) unit->setBounds(unitArea.withY(row.getY()).withHeight(kRowH));
    };

    // Places a labelled toggle switch with a trailing ON/OFF state label.
    auto placeToggleRow = [&] (juce::Rectangle<int> area, int y,
                               juce::Label* label, juce::ToggleButton* toggle, juce::Label* state)
    {
        label->setBounds(area.getX(), y, kLabelW, kRowH);
        toggle->setBounds(area.getX() + kLabelW, y + (kRowH - kToggleH) / 2, kToggleW, kToggleH);
        if (state) state->setBounds(area.getX() + kLabelW + kToggleW + 12, y, 60, kRowH);
    };

    // ────────────────────────── LEFT COLUMN ──────────────────────────────
    int y = leftCol.getY();
    systemGroupLabel->setBounds(leftCol.getX(), y, leftCol.getWidth(), kGroupH);
    y += kGroupH + kGroupGap;

    placeToggleRow(leftCol, y, bypassLabel.get(), bypassButton.get(), bypassState.get());
    y += kRowH + kRowGap;
    placeSliderRow(leftCol, y, outputTrimLabel.get(), outputTrimSlider.get(), outputTrimUnit.get());
    y += kRowH + kRowGap;

    // Compact telemetry block; rows should read as one grouped instrument.
    const int dspTop    = y + 8;
    const int dspHeight = 144;
    if (dspStatsComponent)
        dspStatsComponent->setBounds(leftCol.getX(), dspTop,
                                     leftCol.getWidth(), dspHeight);

    // ────────────────────────── RIGHT COLUMN ─────────────────────────────
    int ry = rightCol.getY();
    naeGroupLabel->setBounds(rightCol.getX(), ry, rightCol.getWidth(), kGroupH);
    ry += kGroupH + kGroupGap;

    placeSliderRow(rightCol, ry, naeFrontGainLabel.get(), naeFrontGainSlider.get(),
                   naeFrontGainUnit.get());
    ry += kRowH + kRowGap;
    placeSliderRow(rightCol, ry, naeAmbienceGainLabel.get(), naeAmbienceGainSlider.get(),
                   naeAmbienceGainUnit.get());
    ry += kRowH + kRowGap;
    placeSliderRow(rightCol, ry, naeWindowLengthLabel.get(), naeWindowLengthSlider.get(), nullptr);
    ry += kRowH + kRowGap + kSectionGap;

    xtcGroupLabel->setBounds(rightCol.getX(), ry, rightCol.getWidth(), kGroupH);
    ry += kGroupH + kGroupGap;

    placeSliderRow(rightCol, ry, xtcAzimuthLabel.get(), xtcAzimuthSlider.get(), xtcAzimuthUnit.get());
    ry += kRowH + kRowGap;
    placeSliderRow(rightCol, ry, xtcItdLabel.get(), xtcItdSlider.get(), xtcItdUnit.get());
    ry += kRowH + kRowGap;
    placeSliderRow(rightCol, ry, xtcIldLabel.get(), xtcIldSlider.get(), xtcIldUnit.get());
    ry += kRowH + kRowGap;
    placeSliderRow(rightCol, ry, xtcIldAlphaLabel.get(), xtcIldAlphaSlider.get(), nullptr);
    ry += kRowH + kRowGap;
    placeSliderRow(rightCol, ry, xtcBassRolloffLabel.get(), xtcBassRolloffSlider.get(),
                   xtcBassRolloffUnit.get());
}
