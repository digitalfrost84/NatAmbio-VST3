#include "Radar2ControlPanel.h"

#include "../../Parameters.h"
#include "../../PluginProcessor.h"
#include "../Theme.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
constexpr float referenceWidth = 910.0f;
constexpr float collapsedReferenceWidth = 480.0f;
// Keep the editor's logical height even so 150% Windows scaling does not
// expose a half-pixel row of the host background at the bottom edge.
constexpr float referenceHeight = 438.0f;

struct PanelLayout
{
    juce::Rectangle<int> header;
    juce::Rectangle<int> headerTop;
    juce::Rectangle<int> system;
    int headerDividerX = 0;
    juce::Rectangle<int> faceplate;
    juce::Rectangle<int> sidebar;
    juce::Rectangle<int> content;
    juce::Rectangle<int> nae;
    juce::Rectangle<int> xtc;
    juce::Rectangle<int> radar;
};

PanelLayout makeLayout(juce::Rectangle<int> bounds, bool fieldVisible)
{
    PanelLayout layout;
    const float scale = juce::jmax(0.5f, juce::jmin(
        static_cast<float>(bounds.getWidth()) / (fieldVisible ? referenceWidth : collapsedReferenceWidth),
        static_cast<float>(bounds.getHeight()) / referenceHeight));
    const auto px = [scale] (float value) {
        return juce::jmax(1, juce::roundToInt(value * scale));
    };

    layout.header = bounds.removeFromTop(px(62.0f));
    layout.headerTop = layout.header;
    layout.system = layout.header.reduced(px(24.0f), px(8.0f));
    layout.faceplate = bounds.reduced(px(7.0f));
    // Match the compact faceplate's outer black margin exactly. The chevron
    // is centred inside this seam in both collapsed and expanded states.
    const int sidebarWidth = px(7.0f);
    if (!fieldVisible)
        layout.sidebar = { layout.faceplate.getRight(),
                           layout.faceplate.getY(), sidebarWidth,
                           layout.faceplate.getHeight() };
    layout.content = layout.faceplate.reduced(px(18.0f), px(13.0f));

    const int gap = px(18.0f);
    // Expansion appends the radar to the compact 480 px control panel. Keep
    // every control rectangle and the fold axis identical in both states.
    auto controlColumns = layout.content;
    if (fieldVisible)
    {
        constexpr float collapsedContentWidth = collapsedReferenceWidth
            - 2.0f * (7.0f + 18.0f);
        controlColumns.setWidth(juce::jmin(controlColumns.getWidth(),
                                           px(collapsedContentWidth)));
    }

    const int usableControlWidth = controlColumns.getWidth() - gap;
    layout.nae = controlColumns.removeFromLeft(
        juce::roundToInt(usableControlWidth * 0.36f));
    controlColumns.removeFromLeft(gap);
    layout.xtc = controlColumns;

    if (fieldVisible)
    {
        const int foldLeft = px(collapsedReferenceWidth - 7.0f);
        layout.sidebar = { foldLeft, layout.faceplate.getY(),
                           sidebarWidth, layout.faceplate.getHeight() };
        layout.headerDividerX = layout.sidebar.getCentreX();
        layout.radar = layout.content.withLeft(layout.sidebar.getRight())
                                      .withTrimmedLeft(px(18.0f));
    }
    return layout;
}

double roundToStep(double value, double step)
{
    if (step <= 0.0)
        return value;
    const auto rounded = std::round(value / step) * step;
    return std::abs(rounded) < 0.0001 ? 0.0 : rounded;
}

double parseNumber(juce::String text, double step)
{
    text = text.retainCharacters("-0123456789.,").replaceCharacter(',', '.');
    return roundToStep(text.getDoubleValue(), step);
}

juce::String dbText(double value, double step)
{
    return juce::String(roundToStep(value, step), 1) + " dB";
}

// Output balance: positive attenuates the left speaker feed, so the text names
// the side the image moves toward.
juce::String balanceText(double value, double step)
{
    const auto rounded = roundToStep(value, step);
    if (std::abs(rounded) < 0.0001)
        return "C";
    return juce::String(rounded > 0.0 ? "R " : "L ")
        + juce::String(std::abs(rounded), 1) + " dB";
}

double parseBalance(juce::String text, double step)
{
    const bool left = text.containsIgnoreCase("L");
    const double magnitude = std::abs(parseNumber(text, step));
    return left ? -magnitude : magnitude;
}

juce::String microsecondsText(double value)
{
    return juce::String(juce::roundToInt(value)) + " "
        + juce::String::charToString(0x00b5) + "s";
}

double parseMicroseconds(juce::String text)
{
    const bool enteredMilliseconds = text.containsIgnoreCase("ms");
    text = text.retainCharacters("-0123456789.,").replaceCharacter(',', '.');
    double value = text.getDoubleValue();
    if (enteredMilliseconds)
        value *= 1000.0;
    return roundToStep(value, PluginParameters::xtcItdStep);
}

void configureLegend(juce::Label& label, const juce::String& text,
                     juce::Justification justification = juce::Justification::centredLeft)
{
    label.setText(text, juce::dontSendNotification);
    label.setJustificationType(justification);
    auto font = Theme::Typography::makeFont(10.0f);
    font.setExtraKerningFactor(0.035f);
    label.setFont(font);
    label.setColour(juce::Label::textColourId, Theme::Colors::Ink());
    label.setBorderSize({});
    label.setInterceptsMouseClicks(false, false);
}

void configureHorizontal(juce::Slider& slider,
                         double minimum, double maximum, double step,
                         int valueBoxWidth)
{
    slider.setRange(minimum, maximum, step);
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, valueBoxWidth, 18);
    slider.setTextBoxIsEditable(false);
    slider.setMouseDragSensitivity(220);
    slider.setPopupDisplayEnabled(false, false, nullptr);
    slider.getProperties().set("natambioInlineValue", true);
}

void configureVertical(juce::Slider& slider,
                       double minimum, double maximum, double step,
                       int valueBoxWidth)
{
    slider.setRange(minimum, maximum, step);
    slider.setSliderStyle(juce::Slider::LinearVertical);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, valueBoxWidth, 18);
    slider.setTextBoxIsEditable(false);
    slider.setMouseDragSensitivity(220);
    slider.setPopupDisplayEnabled(false, false, nullptr);
    slider.getProperties().set("natambioInlineValue", false);
}

void drawSectionHeader(juce::Graphics& g, juce::Rectangle<int> area,
                       const juce::String& text)
{
    auto title = area.removeFromTop(20);
    auto font = Theme::Typography::makeFont(11.5f);
    font.setExtraKerningFactor(0.04f);
    g.setFont(font);
    g.setColour(Theme::Colors::Ink());
    g.drawText(text, title, juce::Justification::centredLeft, false);
    g.setColour(Theme::Colors::Ink().withAlpha(0.58f));
    g.drawLine(static_cast<float>(title.getX()), static_cast<float>(title.getBottom() + 4),
               static_cast<float>(title.getRight()), static_cast<float>(title.getBottom() + 4), 1.0f);
}
}

Radar2ControlPanel::Radar2ControlPanel(PluginProcessor& p)
    : processor(p), systemStats(p), xtcRadar(p), classicRadar(p)
{
    configureControls();
    classicRadar.setShowFieldTitle(false);
    const auto toggleVisualizationMode = [this] {
        showingClassicRadar = ! showingClassicRadar;
        updateVisualizationMode();
        resized();
        repaint();
    };
    xtcRadar.onListenerClicked = toggleVisualizationMode;
    classicRadar.onListenerClicked = toggleVisualizationMode;
    fieldVisible = false;
    setFieldVisible(fieldVisible);
    setOpaque(true);
}

void Radar2ControlPanel::configureControls()
{
    brandLabel.setText("NatAmbio", juce::dontSendNotification);
    brandLabel.setFont(Theme::Typography::makeFont(28.0f, juce::Font::bold));
    brandLabel.setJustificationType(juce::Justification::centredLeft);
    brandLabel.setColour(juce::Label::textColourId, Theme::Colors::Surface());
    brandLabel.setBorderSize({});

    straplineLabel.setText("NATURAL AMBIENCE", juce::dontSendNotification);
    auto straplineFont = Theme::Typography::makeFont(8.5f);
    straplineFont.setExtraKerningFactor(0.24f);
    straplineFont.setHorizontalScale(1.05f);
    straplineLabel.setFont(straplineFont);
    straplineLabel.setMinimumHorizontalScale(1.0f);
    straplineLabel.setJustificationType(juce::Justification::centredLeft);
    straplineLabel.setColour(juce::Label::textColourId, Theme::Colors::Surface().withAlpha(0.86f));
    straplineLabel.setBorderSize({});

    fieldToggleButton.setName("PCA Field Visibility");
    fieldToggleButton.getProperties().set("natambioSidebar", true);
    fieldToggleButton.onClick = [this] {
        setFieldVisible(!fieldVisible);
        if (onFieldVisibilityChanged)
            onFieldVisibilityChanged(fieldVisible);
    };

    configureLegend(outputTrimLabel, "OUTPUT TRIM");
    outputTrimLabel.setFont(Theme::Typography::getMonoFont(11.0f));
    outputTrimLabel.setMinimumHorizontalScale(1.0f);
    outputTrimLabel.setColour(juce::Label::textColourId,
                              Theme::Colors::Surface().withAlpha(0.98f));
    outputTrimValueLabel.setText(dbText(PluginParameters::outputTrimDefault,
                                        PluginParameters::outputTrimStep),
                                 juce::dontSendNotification);
    outputTrimValueLabel.setBorderSize({});
    outputTrimValueLabel.setJustificationType(juce::Justification::centredRight);
    outputTrimValueLabel.setMinimumHorizontalScale(1.0f);

    configureLegend(bypassLabel, "BYPASS");
    bypassLabel.setColour(juce::Label::textColourId,
                          Theme::Colors::Surface().withAlpha(0.98f));

    bypassButton.setName("Bypass");
    bypassButton.setTitle("Bypass");
    bypassButton.setDescription(
        "Bypass NatAmbio processing using the plug-in bypass parameter.");
    configureLegend(naeFrontLabel, "FRONT", juce::Justification::centred);
    configureLegend(naeAmbienceLabel, "AMBIENCE", juce::Justification::centred);
    configureLegend(naeFrontBalanceLabel, "FRONT BALANCE");
    configureLegend(naeBalanceLabel, "AMB BALANCE");
    configureLegend(naeWindowLabel, "WINDOW BLOCKS");
    configureLegend(xtcIldLabel, "ILD GAIN");
    configureLegend(xtcAzimuthLabel, "AZIMUTH");
    configureLegend(xtcItdLabel, "ITD");
    configureLegend(xtcAlphaLabel, "ILD ALPHA");
    configureLegend(xtcBassRolloffLabel, "BASS ROLLOFF");
    configureLegend(xtcIldRightLabel, "ILD GAIN R");
    configureLegend(xtcItdRightLabel, "ITD R");
    configureLegend(xtcAsymLabel, "ASYM", juce::Justification::centredRight);
    configureLegend(xtcSymCompareLabel, "SYM", juce::Justification::centredRight);

    configureHorizontal(outputTrimSlider, PluginParameters::outputTrimMin,
                        PluginParameters::outputTrimMax, PluginParameters::outputTrimStep, 62);
    outputTrimSlider.setName("Output Trim");
    outputTrimSlider.getProperties().set("natambioDarkValue", true);
    outputTrimSlider.getProperties().set("natambioInlineValue", false);
    outputTrimSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    outputTrimSlider.setColour(juce::Slider::textBoxTextColourId,
                               Theme::Colors::Surface().withAlpha(0.98f));
    outputTrimSlider.setColour(juce::Slider::textBoxBackgroundColourId,
                               juce::Colours::transparentBlack);
    outputTrimSlider.setColour(juce::Slider::textBoxOutlineColourId,
                               juce::Colours::transparentBlack);
    outputTrimSlider.textFromValueFunction = [] (double value) {
        return dbText(value, PluginParameters::outputTrimStep);
    };
    outputTrimSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseNumber(text, PluginParameters::outputTrimStep);
    };
    outputTrimSlider.setDoubleClickReturnValue(true, PluginParameters::outputTrimDefault);

    configureVertical(naeFrontSlider, PluginParameters::naeFrontGainMin,
                      PluginParameters::naeFrontGainMax, PluginParameters::naeFrontGainStep, 66);
    naeFrontSlider.setName("NAE Front Gain");
    naeFrontSlider.textFromValueFunction = [] (double value) {
        return dbText(value, PluginParameters::naeFrontGainStep);
    };
    naeFrontSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseNumber(text, PluginParameters::naeFrontGainStep);
    };
    naeFrontSlider.setDoubleClickReturnValue(true, PluginParameters::naeFrontGainDefault);

    configureVertical(naeAmbienceSlider, PluginParameters::naeAmbienceGainMin,
                      PluginParameters::naeAmbienceGainMax, PluginParameters::naeAmbienceGainStep, 66);
    naeAmbienceSlider.setName("NAE Ambience Gain");
    naeAmbienceSlider.textFromValueFunction = [] (double value) {
        return dbText(value, PluginParameters::naeAmbienceGainStep);
    };
    naeAmbienceSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseNumber(text, PluginParameters::naeAmbienceGainStep);
    };
    naeAmbienceSlider.setDoubleClickReturnValue(true, PluginParameters::naeAmbienceGainDefault);

    configureHorizontal(naeFrontBalanceSlider, PluginParameters::naeFrontBalanceMin,
                        PluginParameters::naeFrontBalanceMax,
                        PluginParameters::naeFrontBalanceStep, 60);
    naeFrontBalanceSlider.setName("NAE Front Balance");
    naeFrontBalanceSlider.setTitle("Front Balance");
    naeFrontBalanceSlider.setDescription(
        "Tilts only the extracted front (principal) component left or right, before XTC. "
        "R attenuates the left front, L the right. Centres the image without touching ambience.");
    naeFrontBalanceSlider.textFromValueFunction = [] (double value) {
        return balanceText(value, PluginParameters::naeFrontBalanceStep);
    };
    naeFrontBalanceSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseBalance(text, PluginParameters::naeFrontBalanceStep);
    };
    naeFrontBalanceSlider.setDoubleClickReturnValue(true, PluginParameters::naeFrontBalanceDefault);

    configureHorizontal(naeBalanceSlider, PluginParameters::naeAmbienceBalanceMin,
                        PluginParameters::naeAmbienceBalanceMax,
                        PluginParameters::naeAmbienceBalanceStep, 60);
    naeBalanceSlider.setName("NAE Ambience Balance");
    naeBalanceSlider.setTitle("Ambience Balance");
    naeBalanceSlider.setDescription(
        "Tilts only the extracted ambience left or right, before XTC. "
        "R attenuates the left ambience, L the right.");
    naeBalanceSlider.textFromValueFunction = [] (double value) {
        return balanceText(value, PluginParameters::naeAmbienceBalanceStep);
    };
    naeBalanceSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseBalance(text, PluginParameters::naeAmbienceBalanceStep);
    };
    naeBalanceSlider.setDoubleClickReturnValue(true, PluginParameters::naeAmbienceBalanceDefault);

    configureHorizontal(naeWindowSlider, PluginParameters::naeWindowLengthMin,
                        PluginParameters::naeWindowLengthMax, PluginParameters::naeWindowLengthStep, 34);
    naeWindowSlider.setName("NAE Window Blocks");
    naeWindowSlider.getProperties().set("natambioDetents", true);
    naeWindowSlider.getProperties().set("natambioDetentCount", 20);
    naeWindowSlider.textFromValueFunction = [] (double value) {
        return juce::String(juce::roundToInt(value));
    };
    naeWindowSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseNumber(text, PluginParameters::naeWindowLengthStep);
    };
    naeWindowSlider.setDoubleClickReturnValue(true, PluginParameters::naeWindowLengthDefault);

    configureHorizontal(xtcIldSlider, -PluginParameters::xtcIldMax,
                        -PluginParameters::xtcIldMin, PluginParameters::xtcIldStep, 68);
    xtcIldSlider.setName("XTC ILD Gain");
    xtcIldSlider.getProperties().set("natambioPrimary", true);
    xtcIldSlider.textFromValueFunction = [] (double value) {
        return dbText(value, PluginParameters::xtcIldStep);
    };
    xtcIldSlider.valueFromTextFunction = [] (const juce::String& text) {
        auto value = parseNumber(text, PluginParameters::xtcIldStep);
        if (value > 0.0)
            value = -value;
        return juce::jlimit(static_cast<double>(-PluginParameters::xtcIldMax),
                            static_cast<double>(-PluginParameters::xtcIldMin), value);
    };
    xtcIldSlider.setDoubleClickReturnValue(true, -PluginParameters::xtcIldDefault);

    configureHorizontal(xtcIldRightSlider, -PluginParameters::xtcIldMax,
                        -PluginParameters::xtcIldMin, PluginParameters::xtcIldStep, 68);
    xtcIldRightSlider.setName("XTC ILD Right");
    xtcIldRightSlider.textFromValueFunction = [] (double value) {
        return dbText(value, PluginParameters::xtcIldStep);
    };
    xtcIldRightSlider.valueFromTextFunction = [] (const juce::String& text) {
        auto value = parseNumber(text, PluginParameters::xtcIldStep);
        if (value > 0.0)
            value = -value;
        return juce::jlimit(static_cast<double>(-PluginParameters::xtcIldMax),
                            static_cast<double>(-PluginParameters::xtcIldMin), value);
    };
    xtcIldRightSlider.setDoubleClickReturnValue(true, -PluginParameters::xtcIldRightDefault);

    configureHorizontal(xtcAzimuthSlider, PluginParameters::xtcAzimuthMin,
                        PluginParameters::xtcAzimuthMax, PluginParameters::xtcAzimuthStep, 48);
    xtcAzimuthSlider.setName("XTC Azimuth");
    xtcAzimuthSlider.textFromValueFunction = [] (double value) {
        return juce::String(juce::roundToInt(value)) + juce::String::charToString(0x00b0);
    };
    xtcAzimuthSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseNumber(text, PluginParameters::xtcAzimuthStep);
    };
    xtcAzimuthSlider.setDoubleClickReturnValue(true, PluginParameters::xtcAzimuthDefault);

    configureHorizontal(xtcItdSlider, PluginParameters::xtcItdMin,
                        PluginParameters::xtcItdMax, PluginParameters::xtcItdStep, 58);
    xtcItdSlider.setName("XTC ITD");
    xtcItdSlider.textFromValueFunction = [] (double value) { return microsecondsText(value); };
    xtcItdSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseMicroseconds(text);
    };
    xtcItdSlider.setDoubleClickReturnValue(true, PluginParameters::xtcItdDefault);

    configureHorizontal(xtcItdRightSlider, PluginParameters::xtcItdMin,
                        PluginParameters::xtcItdMax, PluginParameters::xtcItdStep, 58);
    xtcItdRightSlider.setName("XTC ITD Right");
    xtcItdRightSlider.textFromValueFunction = [] (double value) { return microsecondsText(value); };
    xtcItdRightSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseMicroseconds(text);
    };
    xtcItdRightSlider.setDoubleClickReturnValue(true, PluginParameters::xtcItdRightDefault);

    configureHorizontal(xtcAlphaSlider, PluginParameters::xtcIldAlphaMin,
                        PluginParameters::xtcIldAlphaMax, PluginParameters::xtcIldAlphaStep, 48);
    xtcAlphaSlider.setName("XTC ILD Alpha");
    xtcAlphaSlider.textFromValueFunction = [] (double value) {
        return juce::String(roundToStep(value, PluginParameters::xtcIldAlphaStep), 2);
    };
    xtcAlphaSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseNumber(text, PluginParameters::xtcIldAlphaStep);
    };
    xtcAlphaSlider.setDoubleClickReturnValue(true, PluginParameters::xtcIldAlphaDefault);

    configureHorizontal(xtcBassRolloffSlider,
                        PluginParameters::xtcIldSlopeStartMin,
                        PluginParameters::xtcIldSlopeStartMax,
                        PluginParameters::xtcIldSlopeStartStep, 58);
    xtcBassRolloffSlider.setName("XTC Bass Rolloff");
    xtcBassRolloffSlider.setTitle("Bass Rolloff");
    xtcBassRolloffSlider.setDescription(
        "Below this frequency, the XTC cross-filter rolls off at 6 dB per octave.");
    xtcBassRolloffSlider.textFromValueFunction = [] (double value) {
        return juce::String(juce::roundToInt(value)) + " Hz";
    };
    xtcBassRolloffSlider.valueFromTextFunction = [] (const juce::String& text) {
        return parseNumber(text, PluginParameters::xtcIldSlopeStartStep);
    };
    xtcBassRolloffSlider.setDoubleClickReturnValue(
        true, PluginParameters::xtcIldSlopeStartDefault);

    xtcAsymButton.setName("XTC Asymmetric");
    xtcAsymButton.setTitle("Asymmetric XTC");
    xtcAsymButton.setDescription(
        "Asymmetric XTC (upstream xtc_asym): the right speaker gets its own ITD and "
        "ILD. Off, both speakers use ILD GAIN and ITD.");
    xtcAsymButton.onClick = [this] {
        updateAsymmetricState();
        updateSymmetricCompareState();
    };

    xtcSymCompareButton.setName("XTC Symmetric Compare");
    xtcSymCompareButton.setTitle("Symmetric compare");
    xtcSymCompareButton.setDescription(
        "Audition the plain symmetric setup: both speakers use the gentler "
        "side's ILD GAIN and ITD (the larger attenuation), and Front and "
        "Ambience Balance sit at centre. Your values are kept; switch off "
        "to return to them.");
    xtcSymCompareButton.onClick = [this] { updateSymmetricCompareState(); };

    // Radar 2 control grammar: XTC rows share one compact rail length. Output
    // Trim and Window Blocks intentionally remain full-width utility controls.
    for (auto* slider : { &xtcIldSlider, &xtcAzimuthSlider, &xtcItdSlider,
                          &xtcAlphaSlider, &xtcBassRolloffSlider,
                          &xtcIldRightSlider, &xtcItdRightSlider })
        slider->getProperties().set("natambioRailInset", 8);

    for (auto* component : std::array<juce::Component*, 39> {
            &brandLabel, &straplineLabel, &fieldToggleButton,
            &systemStats, &outputTrimLabel, &outputTrimValueLabel, &outputTrimSlider,
            &bypassLabel, &bypassButton,
            &naeFrontLabel, &naeFrontSlider, &naeAmbienceLabel, &naeAmbienceSlider,
            &naeFrontBalanceLabel, &naeFrontBalanceSlider,
            &naeBalanceLabel, &naeBalanceSlider,
            &naeWindowLabel, &naeWindowSlider,
            &xtcIldLabel, &xtcIldSlider, &xtcAzimuthLabel, &xtcAzimuthSlider,
            &xtcItdLabel, &xtcItdSlider, &xtcAlphaLabel, &xtcAlphaSlider,
            &xtcBassRolloffLabel, &xtcBassRolloffSlider,
            &xtcAsymLabel, &xtcAsymButton,
            &xtcSymCompareLabel, &xtcSymCompareButton,
            &xtcIldRightLabel, &xtcIldRightSlider, &xtcItdRightLabel, &xtcItdRightSlider,
            &xtcRadar, &classicRadar })
        addAndMakeVisible(*component);

    // Header utility text is painted directly to match the monitoring strip's
    // crisp text path. Keep these labels as layout/state holders only.
    brandLabel.setVisible(false);
    straplineLabel.setVisible(false);
    outputTrimLabel.setVisible(false);
    outputTrimValueLabel.setVisible(false);
    bypassLabel.setVisible(false);

    auto& state = processor.getAPVTS();
    outputTrimAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::outputTrimID, outputTrimSlider);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        state, PluginParameters::bypassID, bypassButton);
    naeFrontAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::naeFrontGainID, naeFrontSlider);
    naeAmbienceAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::naeAmbienceGainID, naeAmbienceSlider);
    naeFrontBalanceAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::naeFrontBalanceID, naeFrontBalanceSlider);
    naeBalanceAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::naeAmbienceBalanceID, naeBalanceSlider);
    naeWindowAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::naeWindowLengthID, naeWindowSlider);
    xtcAzimuthAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::xtcAzimuthID, xtcAzimuthSlider);
    xtcItdAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::xtcItdID, xtcItdSlider);
    xtcAlphaAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::xtcIldAlphaID, xtcAlphaSlider);
    xtcBassRolloffAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::xtcIldSlopeStartID, xtcBassRolloffSlider);
    xtcItdRightAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        state, PluginParameters::xtcItdRightID, xtcItdRightSlider);
    xtcAsymAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        state, PluginParameters::xtcAsymmetricID, xtcAsymButton);
    xtcSymCompareAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        state, PluginParameters::xtcSymmetricCompareID, xtcSymCompareButton);

    if (auto* parameter = state.getParameter(PluginParameters::xtcIldID))
    {
        xtcIldAttachment = std::make_unique<juce::ParameterAttachment>(
            *parameter,
            [this] (float attenuation) {
                updatingXtcIldFromParameter = true;
                xtcIldSlider.setValue(-std::abs(attenuation), juce::dontSendNotification);
                updatingXtcIldFromParameter = false;
                updateSymmetricCompareState();
            });
        xtcIldAttachment->sendInitialUpdate();
    }

    xtcIldSlider.onDragStart = [this] {
        if (xtcIldAttachment != nullptr)
        {
            xtcIldAttachment->beginGesture();
            xtcIldGestureActive = true;
        }
    };
    xtcIldSlider.onValueChange = [this] {
        if (updatingXtcIldFromParameter || xtcIldAttachment == nullptr)
            return;
        const float attenuation = static_cast<float>(std::abs(xtcIldSlider.getValue()));
        if (xtcIldGestureActive)
            xtcIldAttachment->setValueAsPartOfGesture(attenuation);
        else
            xtcIldAttachment->setValueAsCompleteGesture(attenuation);
    };
    xtcIldSlider.onDragEnd = [this] {
        if (xtcIldAttachment != nullptr && xtcIldGestureActive)
            xtcIldAttachment->endGesture();
        xtcIldGestureActive = false;
    };

    if (auto* parameter = state.getParameter(PluginParameters::xtcIldRightID))
    {
        xtcIldRightAttachment = std::make_unique<juce::ParameterAttachment>(
            *parameter,
            [this] (float attenuation) {
                updatingXtcIldRightFromParameter = true;
                xtcIldRightSlider.setValue(-std::abs(attenuation), juce::dontSendNotification);
                updatingXtcIldRightFromParameter = false;
                updateSymmetricCompareState();
            });
        xtcIldRightAttachment->sendInitialUpdate();
    }

    xtcIldRightSlider.onDragStart = [this] {
        if (xtcIldRightAttachment != nullptr)
        {
            xtcIldRightAttachment->beginGesture();
            xtcIldRightGestureActive = true;
        }
    };
    xtcIldRightSlider.onValueChange = [this] {
        if (updatingXtcIldRightFromParameter || xtcIldRightAttachment == nullptr)
            return;
        const float attenuation = static_cast<float>(std::abs(xtcIldRightSlider.getValue()));
        if (xtcIldRightGestureActive)
            xtcIldRightAttachment->setValueAsPartOfGesture(attenuation);
        else
            xtcIldRightAttachment->setValueAsCompleteGesture(attenuation);
    };
    xtcIldRightSlider.onDragEnd = [this] {
        if (xtcIldRightAttachment != nullptr && xtcIldRightGestureActive)
            xtcIldRightAttachment->endGesture();
        xtcIldRightGestureActive = false;
    };

    // Attachments replace custom formatting; restore Radar 2 units and precision.
    outputTrimSlider.textFromValueFunction = [] (double v) { return dbText(v, PluginParameters::outputTrimStep); };
    outputTrimSlider.valueFromTextFunction = [] (const juce::String& text) { return parseNumber(text, PluginParameters::outputTrimStep); };
    outputTrimSlider.onValueChange = [this] {
        outputTrimValueLabel.setText(
            dbText(outputTrimSlider.getValue(), PluginParameters::outputTrimStep),
            juce::dontSendNotification);
        repaint(outputTrimValueLabel.getBounds());
    };
    naeFrontSlider.textFromValueFunction = [] (double v) { return dbText(v, PluginParameters::naeFrontGainStep); };
    naeFrontSlider.valueFromTextFunction = [] (const juce::String& text) { return parseNumber(text, PluginParameters::naeFrontGainStep); };
    naeAmbienceSlider.textFromValueFunction = [] (double v) { return dbText(v, PluginParameters::naeAmbienceGainStep); };
    naeAmbienceSlider.valueFromTextFunction = [] (const juce::String& text) { return parseNumber(text, PluginParameters::naeAmbienceGainStep); };
    naeFrontBalanceSlider.textFromValueFunction = [] (double v) { return balanceText(v, PluginParameters::naeFrontBalanceStep); };
    naeFrontBalanceSlider.valueFromTextFunction = [] (const juce::String& text) { return parseBalance(text, PluginParameters::naeFrontBalanceStep); };
    naeBalanceSlider.textFromValueFunction = [] (double v) { return balanceText(v, PluginParameters::naeAmbienceBalanceStep); };
    naeBalanceSlider.valueFromTextFunction = [] (const juce::String& text) { return parseBalance(text, PluginParameters::naeAmbienceBalanceStep); };
    naeWindowSlider.textFromValueFunction = [] (double v) { return juce::String(juce::roundToInt(v)); };
    naeWindowSlider.valueFromTextFunction = [] (const juce::String& text) { return parseNumber(text, PluginParameters::naeWindowLengthStep); };
    xtcAzimuthSlider.textFromValueFunction = [] (double v) { return juce::String(juce::roundToInt(v)) + juce::String::charToString(0x00b0); };
    xtcAzimuthSlider.valueFromTextFunction = [] (const juce::String& text) { return parseNumber(text, PluginParameters::xtcAzimuthStep); };
    xtcItdSlider.textFromValueFunction = [] (double v) { return microsecondsText(v); };
    xtcItdSlider.valueFromTextFunction = [] (const juce::String& text) { return parseMicroseconds(text); };
    xtcAlphaSlider.textFromValueFunction = [] (double v) { return juce::String(roundToStep(v, PluginParameters::xtcIldAlphaStep), 2); };
    xtcAlphaSlider.valueFromTextFunction = [] (const juce::String& text) { return parseNumber(text, PluginParameters::xtcIldAlphaStep); };
    xtcBassRolloffSlider.textFromValueFunction = [] (double v) { return juce::String(juce::roundToInt(v)) + " Hz"; };
    xtcBassRolloffSlider.valueFromTextFunction = [] (const juce::String& text) { return parseNumber(text, PluginParameters::xtcIldSlopeStartStep); };
    xtcItdRightSlider.textFromValueFunction = [] (double v) { return microsecondsText(v); };
    xtcItdRightSlider.valueFromTextFunction = [] (const juce::String& text) { return parseMicroseconds(text); };

    for (auto* slider : { &outputTrimSlider, &naeFrontSlider, &naeAmbienceSlider,
                          &naeFrontBalanceSlider, &naeBalanceSlider, &naeWindowSlider,
                          &xtcIldSlider, &xtcAzimuthSlider,
                          &xtcItdSlider, &xtcAlphaSlider, &xtcBassRolloffSlider,
                          &xtcIldRightSlider, &xtcItdRightSlider })
        slider->updateText();

    outputTrimValueLabel.setText(
        dbText(outputTrimSlider.getValue(), PluginParameters::outputTrimStep),
        juce::dontSendNotification);

    updateAsymmetricState();
    updateSymmetricCompareState();
}

void Radar2ControlPanel::updateSymmetricCompareState()
{
    const bool comparing = xtcSymCompareButton.getToggleState();
    const bool asymmetric = xtcAsymButton.getToggleState();
    // The values stay editable; dimming only says "not in effect right now".
    // Both balances are always overridden. With ASYM on, the side with the
    // smaller attenuation is the one SYM drops (the sliders show attenuation
    // as a negative number, so the gentler side is the more negative one;
    // a tie keeps the left), and the ASYM switch itself is out of effect.
    const float dimmed = 0.4f;
    const float balanceAlpha = comparing ? dimmed : 1.0f;
    for (auto* component : std::array<juce::Component*, 4> {
            &naeFrontBalanceLabel, &naeFrontBalanceSlider,
            &naeBalanceLabel, &naeBalanceSlider })
        component->setAlpha(balanceAlpha);

    const bool overridesSides = comparing && asymmetric;
    const bool leftGentler = xtcIldSlider.getValue() <= xtcIldRightSlider.getValue();
    const float leftAlpha = (overridesSides && !leftGentler) ? dimmed : 1.0f;
    const float rightAlpha = (overridesSides && leftGentler) ? dimmed : 1.0f;
    for (auto* component : std::array<juce::Component*, 4> {
            &xtcIldLabel, &xtcIldSlider, &xtcItdLabel, &xtcItdSlider })
        component->setAlpha(leftAlpha);
    for (auto* component : std::array<juce::Component*, 4> {
            &xtcIldRightLabel, &xtcIldRightSlider, &xtcItdRightLabel, &xtcItdRightSlider })
        component->setAlpha(rightAlpha);
    xtcAsymLabel.setAlpha(overridesSides ? dimmed : 1.0f);
    xtcAsymButton.setAlpha(overridesSides ? dimmed : 1.0f);
    repaint();
}

void Radar2ControlPanel::updateAsymmetricState()
{
    const bool enabled = xtcAsymButton.getToggleState();
    // With ASYM on, the existing controls become the left speaker's values and
    // the right-speaker rows join the column.
    xtcIldLabel.setText(enabled ? "ILD GAIN L" : "ILD GAIN", juce::dontSendNotification);
    xtcItdLabel.setText(enabled ? "ITD L" : "ITD", juce::dontSendNotification);
    for (auto* component : std::array<juce::Component*, 4> {
            &xtcIldRightLabel, &xtcIldRightSlider, &xtcItdRightLabel, &xtcItdRightSlider })
        component->setVisible(enabled);
    resized();
    repaint();
}

void Radar2ControlPanel::setFieldVisible(bool shouldShow)
{
    fieldVisible = shouldShow;
    updateVisualizationMode();
    systemStats.setMetersVisible(fieldVisible);
    outputTrimSlider.setVisible(fieldVisible);
    bypassButton.setVisible(fieldVisible);
    fieldToggleButton.setButtonText(fieldVisible ? "<" : ">");
    resized();
    repaint();
}

void Radar2ControlPanel::updateVisualizationMode()
{
    xtcRadar.setVisible(fieldVisible && ! showingClassicRadar);
    classicRadar.setVisible(fieldVisible && showingClassicRadar);
}

void Radar2ControlPanel::paint(juce::Graphics& g)
{
    constexpr float faceplateCornerRadius = 8.0f;
    const auto layout = makeLayout(getLocalBounds(), fieldVisible);
    const auto all = getLocalBounds().toFloat();
    juce::ColourGradient chassis(Theme::Colors::Module(), all.getTopLeft(),
                                 Theme::Colors::Chassis2(), all.getBottomRight(), false);
    g.setGradientFill(chassis);
    g.fillAll();

    // Paint the control and visualisation modules as real, independent
    // faceplates. Cutting a seam through one large rounded rectangle leaves
    // pieces of its top/bottom outlines visible in the gutter and cannot
    // produce clean inner corners.
    const auto paintFaceplate = [&] (juce::Rectangle<float> panel) {
        g.setColour(juce::Colours::black.withAlpha(0.34f));
        g.fillRoundedRectangle(panel.translated(0.0f, 4.0f), faceplateCornerRadius);
        g.setColour(Theme::Colors::Surface());
        g.fillRoundedRectangle(panel, faceplateCornerRadius);
        g.setColour(juce::Colours::white.withAlpha(0.50f));
        g.drawRoundedRectangle(panel.reduced(1.0f), 7.0f, 1.0f);
        g.setColour(Theme::Colors::Outline().withAlpha(0.72f));
        g.drawRoundedRectangle(panel, faceplateCornerRadius, 1.0f);
    };

    if (fieldVisible)
    {
        auto controlsPanel = layout.faceplate;
        controlsPanel.setRight(layout.sidebar.getX());
        auto radarPanel = layout.faceplate;
        radarPanel.setLeft(layout.sidebar.getRight());
        paintFaceplate(controlsPanel.toFloat());
        paintFaceplate(radarPanel.toFloat());
    }
    else
        paintFaceplate(layout.faceplate.toFloat());

    g.setColour(Theme::Colors::Surface().withAlpha(0.28f));
    g.drawLine(static_cast<float>(layout.headerTop.getX() + 8),
               static_cast<float>(layout.headerTop.getBottom()),
               static_cast<float>(layout.headerTop.getRight() - 8),
               static_cast<float>(layout.headerTop.getBottom()), 0.8f);

    // Paint all header typography directly so none of it passes through
    // JUCE Label's fitted/scaled text path.
    g.setColour(Theme::Colors::Surface());
    g.setFont(Theme::Typography::makeFont(28.0f, juce::Font::bold));
    g.drawText("NatAmbio", brandLabel.getBounds(),
               juce::Justification::centredLeft, false);
    auto straplineFont = Theme::Typography::makeFont(8.5f);
    straplineFont.setExtraKerningFactor(0.24f);
    straplineFont.setHorizontalScale(1.05f);
    g.setFont(straplineFont);
    g.setColour(Theme::Colors::Surface().withAlpha(0.86f));
    g.drawText("NATURAL AMBIENCE", straplineLabel.getBounds(),
               juce::Justification::centredLeft, false);

    const float seamTop = static_cast<float>(layout.headerTop.getY())
        + static_cast<float>(layout.headerTop.getHeight()) * 0.24f;
    g.setColour(Theme::Colors::Surface().withAlpha(0.20f));
    if (fieldVisible)
    {
        const float seamBottom = static_cast<float>(layout.headerTop.getBottom())
            - static_cast<float>(layout.headerTop.getHeight()) * 0.24f;
        const float headerDivider = static_cast<float>(layout.headerDividerX);
        g.drawLine(headerDivider, seamTop, headerDivider, seamBottom, 0.8f);

        g.setColour(Theme::Colors::Surface().withAlpha(0.98f));
        g.setFont(Theme::Typography::makeFont(11.0f));
        g.drawText("BYPASS", bypassLabel.getBounds(),
                   juce::Justification::centred, false);
        g.drawText("OUTPUT TRIM", outputTrimLabel.getBounds(),
                   juce::Justification::centredLeft, false);

        g.setFont(Theme::Typography::getMonoFont(11.0f));
        g.drawText(outputTrimValueLabel.getText(), outputTrimValueLabel.getBounds(),
                   juce::Justification::centredRight, false);
    }

    g.setColour(Theme::Colors::Hairline());
    const std::array<float, 1> dividers {
        static_cast<float>((layout.nae.getRight() + layout.xtc.getX()) / 2) };
    for (const float divider : dividers)
    {
        if (divider < 0.0f) continue;
        g.drawLine(divider, static_cast<float>(layout.content.getY()), divider,
                   static_cast<float>(layout.content.getBottom()), 1.0f);
    }

    drawSectionHeader(g, layout.nae, "NAE");
    drawSectionHeader(g, layout.xtc, "XTC");
    if (fieldVisible)
        drawSectionHeader(g, layout.radar, "NAE PCA FIELD");

    // Sculpt the disclosure waist only at its centre. The left-hand carve is
    // identical in collapsed and expanded states; expansion merely reveals a
    // mirrored carve in the new radar faceplate. No path touches the panel
    // tops or bottoms, so their rounded corners and outlines remain pristine.
    const auto spine = layout.sidebar.toFloat();
    const float centreY = spine.getCentreY();
    const float shoulder = juce::jmin(30.0f, spine.getHeight() * 0.11f);
    const float bulge = juce::jmax(3.0f, spine.getWidth() * 0.68f);
    const auto smootherStep = [] (float t) {
        return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
    };
    juce::Path waist;
    waist.startNewSubPath(spine.getX(), centreY - shoulder);
    constexpr int curveSteps = 24;
    for (int step = 1; step <= curveSteps; ++step)
    {
        const float t = static_cast<float>(step) / curveSteps;
        waist.lineTo(spine.getX() - bulge * smootherStep(t),
                     centreY - shoulder + shoulder * t);
    }
    for (int step = 1; step <= curveSteps; ++step)
    {
        const float t = static_cast<float>(step) / curveSteps;
        waist.lineTo(spine.getX() - bulge * (1.0f - smootherStep(t)),
                     centreY + shoulder * t);
    }
    waist.lineTo(spine.getCentreX(), centreY + shoulder);

    if (fieldVisible)
    {
        waist.lineTo(spine.getRight(), centreY + shoulder);
        for (int step = 1; step <= curveSteps; ++step)
        {
            const float t = static_cast<float>(step) / curveSteps;
            waist.lineTo(spine.getRight() + bulge * smootherStep(t),
                         centreY + shoulder - shoulder * t);
        }
        for (int step = 1; step <= curveSteps; ++step)
        {
            const float t = static_cast<float>(step) / curveSteps;
            waist.lineTo(spine.getRight() + bulge * (1.0f - smootherStep(t)),
                         centreY - shoulder * t);
        }
        waist.lineTo(spine.getCentreX(), centreY - shoulder);
    }
    else
    {
        waist.lineTo(spine.getRight(), centreY + shoulder);
        waist.lineTo(spine.getRight(), centreY - shoulder);
        waist.lineTo(spine.getCentreX(), centreY - shoulder);
    }
    waist.closeSubPath();
    g.setColour(Theme::Colors::Background());
    g.fillPath(waist);
}

void Radar2ControlPanel::resized()
{
    const auto layout = makeLayout(getLocalBounds(), fieldVisible);
    const float scale = juce::jmax(0.5f, juce::jmin(
        static_cast<float>(getWidth()) / (fieldVisible ? referenceWidth : collapsedReferenceWidth),
        static_cast<float>(getHeight()) / referenceHeight));
    const auto px = [scale] (float value) {
        return juce::jmax(1, juce::roundToInt(value * scale));
    };

    brandLabel.setBounds(layout.headerTop.getX() + px(22.0f),
                         layout.headerTop.getY() + px(7.0f),
                         px(130.0f), px(32.0f));
    // Treat the descriptor as a subtitle of the wordmark rather than as an
    // independent item floating in the open header space.
    constexpr float straplineWidth = 150.0f;
    straplineLabel.setBounds(layout.headerTop.getX() + px(22.0f),
                             layout.headerTop.getY() + px(33.0f),
                             px(straplineWidth), px(22.0f));

    if (fieldVisible)
    {
        const int rowHeight = juce::jmin(18, layout.system.getHeight() / 2);
        const int rowGap = juce::jmax(
            2, juce::roundToInt(layout.system.getHeight() * 0.06f));
        const int groupHeight = rowHeight * 2 + rowGap;
        auto rows = layout.system.withHeight(
            juce::jmin(groupHeight, layout.system.getHeight()))
                                 .withCentre(layout.system.getCentre());
        auto topRow = rows.removeFromTop(rowHeight);
        rows.removeFromTop(rowGap);
        auto bottomRow = rows.removeFromTop(rowHeight);

        // Output Trim and Bypass are separate expanded-only instruments. The
        // trim captions align to the visible rail ends; Bypass sits close to
        // the telemetry divider without a redundant textual state readout.
        const int outputWidth = px(156.0f);
        auto outputBottom = juce::Rectangle<int>(0, bottomRow.getY(),
                                                  outputWidth, bottomRow.getHeight());
        outputTrimSlider.setBounds(outputBottom);
        // JUCE first indents the slider lane by its thumb radius; our painter
        // then adds another 8 px inside that lane. Use both so the captions
        // align to the rail that is actually visible, not the component edge.
        const int visibleRailInset = outputTrimSlider.getLookAndFeel()
            .getSliderThumbRadius(outputTrimSlider) + 8;
        const int outputRight = layout.headerDividerX - px(18.0f)
            + visibleRailInset;
        const int outputLeft = outputRight - outputWidth;
        auto outputTop = juce::Rectangle<int>(outputLeft, topRow.getY(),
                                               outputWidth, topRow.getHeight());
        outputBottom.setX(outputLeft);
        outputTrimSlider.setBounds(outputBottom);
        auto outputText = outputTop.reduced(visibleRailInset, 0);
        outputTrimValueLabel.setBounds(outputText.removeFromRight(
            juce::jmin(px(58.0f), outputText.getWidth())));
        outputTrimLabel.setBounds(outputText);

        const int toggleWidth = px(31.0f);
        const int bypassLabelWidth = px(54.0f);
        const int toggleLeft = layout.headerDividerX + px(18.0f);
        const int toggleRight = toggleLeft + toggleWidth;
        const int bypassLabelLeft = toggleLeft
            - (bypassLabelWidth - toggleWidth) / 2;
        bypassLabel.setBounds(bypassLabelLeft, topRow.getY(),
                              bypassLabelWidth, topRow.getHeight());
        const int toggleHeight = juce::jmin(px(14.0f), bottomRow.getHeight());
        bypassButton.setBounds(toggleLeft,
                               bottomRow.getCentreY() - toggleHeight / 2,
                               toggleWidth, toggleHeight);

        const int statsLeft = toggleRight + px(24.0f);
        const int statsRight = layout.headerTop.getRight() - px(24.0f);
        systemStats.setBounds(statsLeft,
                              layout.system.getY(),
                              juce::jmax(1, statsRight - statsLeft),
                              layout.system.getHeight());
    }
    else
    {
        systemStats.setBounds({});
        outputTrimLabel.setBounds({});
        outputTrimValueLabel.setBounds({});
        outputTrimSlider.setBounds({});
        bypassLabel.setBounds({});
        bypassButton.setBounds({});
    }

    const int sidebarHeight = px(36.0f);
    const int gripOverhang = px(3.0f);
    fieldToggleButton.setBounds(layout.sidebar.getX() - gripOverhang,
                                layout.sidebar.getCentreY() - sidebarHeight / 2,
                                layout.sidebar.getWidth() + gripOverhang * 2,
                                sidebarHeight);

    auto naeBody = layout.nae.withTrimmedTop(px(31.0f));
    auto windowArea = naeBody.removeFromBottom(px(42.0f));
    naeBody.removeFromBottom(px(12.0f));
    auto balanceArea = naeBody.removeFromBottom(px(42.0f));
    naeBody.removeFromBottom(px(12.0f));
    auto frontBalanceArea = naeBody.removeFromBottom(px(42.0f));
    naeBody.removeFromBottom(px(12.0f));
    const int faderGap = px(8.0f);
    auto frontArea = naeBody.removeFromLeft((naeBody.getWidth() - faderGap) / 2);
    naeBody.removeFromLeft(faderGap);
    auto ambienceArea = naeBody;

    naeFrontLabel.setBounds(frontArea.removeFromTop(px(17.0f)));
    naeFrontSlider.setBounds(frontArea.reduced(px(5.0f), 0));
    naeAmbienceLabel.setBounds(ambienceArea.removeFromTop(px(17.0f)));
    naeAmbienceSlider.setBounds(ambienceArea.reduced(px(5.0f), 0));
    naeFrontBalanceLabel.setBounds(frontBalanceArea.withHeight(px(18.0f)).withTrimmedRight(px(60.0f)));
    naeFrontBalanceSlider.setBounds(frontBalanceArea);
    naeBalanceLabel.setBounds(balanceArea.withHeight(px(18.0f)).withTrimmedRight(px(60.0f)));
    naeBalanceSlider.setBounds(balanceArea);
    naeWindowLabel.setBounds(windowArea.withHeight(px(18.0f)).withTrimmedRight(px(34.0f)));
    naeWindowSlider.setBounds(windowArea);

    // XTC title strip: the algorithm selector and the ASYM switch share the
    // 20 px title line with the painted section header, right-aligned.
    {
        auto xtcTitle = layout.xtc.withHeight(px(20.0f));
        const int toggleHeight = juce::jmin(px(14.0f), xtcTitle.getHeight());
        const auto toggleArea = xtcTitle.removeFromRight(px(31.0f));
        xtcAsymButton.setBounds(toggleArea.getX(),
                                xtcTitle.getCentreY() - toggleHeight / 2,
                                toggleArea.getWidth(), toggleHeight);
        xtcTitle.removeFromRight(px(6.0f));
        xtcAsymLabel.setBounds(xtcTitle.removeFromRight(px(34.0f)));
        // SYM audition switch, same grammar, to the left of ASYM.
        xtcTitle.removeFromRight(px(14.0f));
        const auto compareArea = xtcTitle.removeFromRight(px(31.0f));
        xtcSymCompareButton.setBounds(compareArea.getX(),
                                      xtcTitle.getCentreY() - toggleHeight / 2,
                                      compareArea.getWidth(), toggleHeight);
        xtcTitle.removeFromRight(px(6.0f));
        xtcSymCompareLabel.setBounds(xtcTitle.removeFromRight(px(28.0f)));
    }

    auto xtcBody = layout.xtc.withTrimmedTop(px(31.0f));

    auto placeHorizontal = [&] (juce::Rectangle<int> row,
                                juce::Label& label, juce::Slider& slider) {
        auto labelArea = row.withHeight(juce::jmin(px(18.0f), row.getHeight()));
        labelArea.setWidth(juce::jmax(1, labelArea.getWidth() - slider.getTextBoxWidth() - px(5.0f)));
        label.setBounds(labelArea);
        slider.setBounds(row);
    };

    // Keep every XTC control as compact as the bottom utility controls:
    // 18 px metadata, 2 px pause, then the rail.  The remaining height belongs
    // in four equal intervals between the five controls.  Bass Rolloff is not
    // a layout exception; treating it as a separate bottom block creates an
    // immediately visible rhythm error.
    // The original five rows in the symmetric layout; the two right-speaker
    // rows join only while ASYM is on, so the rhythm is computed from the rows
    // actually shown.
    const bool asymmetricRows = xtcAsymButton.getToggleState();
    const int rowCount = asymmetricRows ? 7 : 5;
    const int controlHeight = juce::jmax(
        1, juce::jmin(px(42.0f), xtcBody.getHeight() / rowCount));
    const int distributedSpace = juce::jmax(
        0, xtcBody.getHeight() - controlHeight * rowCount);
    const int controlGap = distributedSpace / (rowCount - 1);
    const int extraGapPixels = distributedSpace % (rowCount - 1);
    int controlIndex = 0;
    auto takeRow = [&] (juce::Label& label, juce::Slider& slider) {
        auto row = xtcBody.removeFromTop(
            juce::jmin(controlHeight, xtcBody.getHeight()));
        placeHorizontal(row, label, slider);
        if (controlIndex < rowCount - 1)
        {
            const int gap = controlGap + (controlIndex < extraGapPixels ? 1 : 0);
            xtcBody.removeFromTop(juce::jmin(gap, xtcBody.getHeight()));
        }
        ++controlIndex;
    };
    takeRow(xtcIldLabel, xtcIldSlider);
    if (asymmetricRows)
        takeRow(xtcIldRightLabel, xtcIldRightSlider);
    else
    {
        xtcIldRightLabel.setBounds({});
        xtcIldRightSlider.setBounds({});
    }
    takeRow(xtcAzimuthLabel, xtcAzimuthSlider);
    takeRow(xtcItdLabel, xtcItdSlider);
    if (asymmetricRows)
        takeRow(xtcItdRightLabel, xtcItdRightSlider);
    else
    {
        xtcItdRightLabel.setBounds({});
        xtcItdRightSlider.setBounds({});
    }
    takeRow(xtcAlphaLabel, xtcAlphaSlider);
    takeRow(xtcBassRolloffLabel, xtcBassRolloffSlider);

    if (fieldVisible)
        // The radar owns its lower instrument area.  The former bottom trim
        // removed useful height twice: it narrowed the field (height is
        // its limiting dimension) and stranded the two readouts above the
        // visual cadence established by the adjacent modules.
    {
        const auto radarBounds = layout.radar.withTrimmedTop(px(31.0f));
        xtcRadar.setBounds(radarBounds);
        classicRadar.setBounds(radarBounds);
    }
}
