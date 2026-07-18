#include "RadarLookAndFeel.h"

#include "../Theme.h"

#include <cmath>

namespace
{
juce::Point<float> pointOnCircle(juce::Point<float> centre,
                                 float radius,
                                 float angle) noexcept
{
    return centre + juce::Point<float>(std::sin(angle) * radius,
                                       -std::cos(angle) * radius);
}
} // namespace

void RadarLookAndFeel::drawRotarySlider(juce::Graphics& g,
                                        int x, int y, int width, int height,
                                        float sliderPosProportional,
                                        float rotaryStartAngle,
                                        float rotaryEndAngle,
                                        juce::Slider& slider)
{
    const auto rawBounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(width), static_cast<float>(height));
    const auto centre = rawBounds.getCentre();
    const float radius = juce::jmax(10.0f, juce::jmin(rawBounds.getWidth(), rawBounds.getHeight()) * 0.36f);
    const float angle = rotaryStartAngle
                      + juce::jlimit(0.0f, 1.0f, sliderPosProportional)
                          * (rotaryEndAngle - rotaryStartAngle);
    const bool enabled = slider.isEnabled();

    constexpr int tickCount = 33;
    for (int i = 0; i < tickCount; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(tickCount - 1);
        const float tickAngle = rotaryStartAngle + norm * (rotaryEndAngle - rotaryStartAngle);
        const bool active = norm <= sliderPosProportional;
        const float tickLength = (i % 4 == 0) ? 7.0f : 4.2f;
        const auto p0 = pointOnCircle(centre, radius + 8.0f, tickAngle);
        const auto p1 = pointOnCircle(centre, radius + 8.0f + tickLength, tickAngle);
        g.setColour(active && enabled
                        ? Theme::Colors::Primary().withAlpha(0.88f)
                        : Theme::Colors::Outline().withAlpha(0.72f));
        g.drawLine({ p0, p1 }, i % 4 == 0 ? 1.35f : 1.0f);
    }

    auto knob = juce::Rectangle<float>(centre.x - radius, centre.y - radius,
                                       radius * 2.0f, radius * 2.0f);
    g.setColour(juce::Colours::black.withAlpha(0.20f));
    g.fillEllipse(knob.translated(0.0f, 5.0f).expanded(2.0f));
    g.setColour(Theme::Colors::CreamShadow());
    g.fillEllipse(knob.expanded(2.0f));
    g.setColour(Theme::Colors::Outline());
    g.drawEllipse(knob.expanded(2.0f), 1.0f);

    juce::ColourGradient face(Theme::Colors::ValueSurface(), knob.getTopLeft(),
                              Theme::Colors::CreamShadow(), knob.getBottomRight(), false);
    face.addColour(0.46, Theme::Colors::Surface());
    g.setGradientFill(face);
    g.fillEllipse(knob);
    g.setColour(juce::Colours::white.withAlpha(0.78f));
    g.drawEllipse(knob.reduced(2.0f), 1.25f);
    g.setColour(Theme::Colors::Outline().withAlpha(0.60f));
    g.drawEllipse(knob.reduced(4.0f), 0.8f);

    const auto pointer = pointOnCircle(centre, radius * 0.67f, angle);
    const float dotRadius = juce::jlimit(2.2f, 4.0f, radius * 0.055f);
    g.setColour(juce::Colours::black.withAlpha(0.18f));
    g.fillEllipse(pointer.x - dotRadius, pointer.y - dotRadius + 1.3f,
                  dotRadius * 2.0f, dotRadius * 2.0f);
    g.setColour(enabled ? Theme::Colors::Charcoal() : Theme::Colors::ControlDisabled());
    g.fillEllipse(pointer.x - dotRadius, pointer.y - dotRadius,
                  dotRadius * 2.0f, dotRadius * 2.0f);
    g.setColour(juce::Colours::white.withAlpha(0.58f));
    g.fillEllipse(pointer.x - dotRadius * 0.38f, pointer.y - dotRadius * 0.48f,
                  dotRadius * 0.56f, dotRadius * 0.56f);

    if (slider.isMouseOverOrDragging())
    {
        g.setColour(Theme::Colors::Primary().withAlpha(0.62f));
        g.drawEllipse(knob.expanded(3.0f), 1.4f);
    }
}

void RadarLookAndFeel::drawLinearSlider(juce::Graphics& g,
                                        int x, int y, int width, int height,
                                        float sliderPos,
                                        float minSliderPos,
                                        float maxSliderPos,
                                        juce::Slider::SliderStyle style,
                                        juce::Slider& slider)
{
    juce::ignoreUnused(minSliderPos, maxSliderPos);
    if (style != juce::Slider::LinearHorizontal)
    {
        NatAmbioLookAndFeel::drawLinearSlider(g, x, y, width, height,
                                               sliderPos, minSliderPos, maxSliderPos,
                                               style, slider);
        return;
    }

    auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                          static_cast<float>(width), static_cast<float>(height))
                      .reduced(5.0f, 1.0f);
    if (bounds.getWidth() <= 8.0f || bounds.getHeight() <= 8.0f)
        return;

    const float railStart = bounds.getX() + 3.0f;
    const float railEnd = bounds.getRight() - 3.0f;
    // Keep the rail centred in the actual slider lane. The previous +3 px
    // optical offset pushed the thumb beyond compact NAE row bounds even
    // though the same painter happened to fit the taller XTC rows.
    const float railY = bounds.getCentreY();
    const float position = juce::jlimit(railStart, railEnd, sliderPos);
    g.setColour(juce::Colours::black.withAlpha(0.13f));
    g.fillRoundedRectangle(railStart, railY - 1.0f, railEnd - railStart, 4.0f, 1.5f);
    g.setColour(Theme::Colors::Rail().withAlpha(0.74f));
    g.fillRect(railStart, railY, railEnd - railStart, 1.2f);
    g.setColour(slider.isEnabled() ? Theme::Colors::Primary()
                                   : Theme::Colors::ControlDisabled());
    g.fillRect(railStart, railY - 0.4f,
               juce::jmax(0.0f, position - railStart), 1.8f);

    // Three quiet registration marks replace the dense ruler. They retain
    // range orientation without competing with the value or moving thumb.
    g.setColour(Theme::Colors::Outline().withAlpha(0.55f));
    g.drawLine(railStart, railY - 3.0f, railStart, railY + 3.0f, 0.8f);
    g.fillEllipse((railStart + railEnd) * 0.5f - 0.75f, railY - 0.75f, 1.5f, 1.5f);
    g.drawLine(railEnd, railY - 3.0f, railEnd, railY + 3.0f, 0.8f);

    const bool compactUtility = static_cast<bool>(
        slider.getProperties().getWithDefault("natambioCompactUtility", false));
    const float tabWidth = compactUtility ? 7.0f : 9.0f;
    const float tabHeight = compactUtility
        ? juce::jmax(6.0f, juce::jmin(9.0f, bounds.getHeight() - 2.0f))
        : juce::jmax(8.0f, juce::jmin(18.0f, bounds.getHeight() - 2.0f));
    auto tab = juce::Rectangle<float>(position - tabWidth * 0.5f,
                                      railY - tabHeight * 0.52f,
                                      tabWidth, tabHeight);
    tab.setY(juce::jlimit(bounds.getY(), bounds.getBottom() - tab.getHeight() - 1.0f,
                         tab.getY()));
    g.setColour(juce::Colours::black.withAlpha(0.22f));
    g.fillRoundedRectangle(tab.translated(0.0f, 2.0f), 1.8f);
    juce::ColourGradient face(Theme::Colors::ValueSurface(), tab.getTopLeft(),
                              Theme::Colors::CreamShadow(), tab.getBottomRight(), false);
    g.setGradientFill(face);
    g.fillRoundedRectangle(tab, 1.8f);
    g.setColour(Theme::Colors::Outline());
    g.drawRoundedRectangle(tab, 1.8f, 0.9f);
    g.setColour(Theme::Colors::Primary().withAlpha(0.82f));
    g.drawLine(position, tab.getY() + 2.0f, position, tab.getBottom() - 2.0f, 1.0f);
}

juce::Slider::SliderLayout RadarLookAndFeel::getSliderLayout(juce::Slider& slider)
{
    if (static_cast<bool>(slider.getProperties().getWithDefault("natambioInlineValue", false)))
    {
        juce::Slider::SliderLayout layout;
        auto area = slider.getLocalBounds();
        auto valueRow = area.removeFromTop(18);
        const int valueWidth = juce::jmin(slider.getTextBoxWidth(), valueRow.getWidth());
        layout.textBoxBounds = valueRow.removeFromRight(valueWidth);
        area.removeFromTop(2);
        layout.sliderBounds = area;
        return layout;
    }

    return NatAmbioLookAndFeel::getSliderLayout(slider);
}

juce::Label* RadarLookAndFeel::createSliderTextBox(juce::Slider& slider)
{
    const bool darkValue = static_cast<bool>(
        slider.getProperties().getWithDefault("natambioDarkValue", false));
    const auto valueColour = darkValue
        ? Theme::Colors::Surface().withAlpha(0.92f) : Theme::Colors::ValueInk();
    slider.setColour(juce::Slider::textBoxTextColourId, valueColour);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);

    auto* label = new juce::Label();
    label->setComponentID("natambio-radar-value");
    label->setEditable(false, true, false);
    label->setJustificationType(
        slider.getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag
            ? juce::Justification::centred
            : juce::Justification::centredRight);
    label->setBorderSize({});
    label->setMinimumHorizontalScale(1.0f);
    label->setColour(juce::Label::textColourId, valueColour);
    label->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    return label;
}

void RadarLookAndFeel::drawLabel(juce::Graphics& g, juce::Label& label)
{
    if (label.getComponentID() == "natambio-radar-value"
        || dynamic_cast<juce::Slider*>(label.getParentComponent()) != nullptr)
    {
        if (!label.isBeingEdited())
        {
            const auto* slider = dynamic_cast<juce::Slider*>(label.getParentComponent());
            const bool darkValue = slider != nullptr && static_cast<bool>(
                slider->getProperties().getWithDefault("natambioDarkValue", false));
            g.setColour(darkValue ? Theme::Colors::Surface().withAlpha(0.92f)
                                  : Theme::Colors::ValueInk());
            g.setFont(getLabelFont(label));
            g.drawText(label.getText(), label.getLocalBounds(),
                       label.getJustificationType(), false);
        }
        return;
    }

    if (label.isBeingEdited())
        return;

    g.setColour(label.findColour(juce::Label::textColourId));
    g.setFont(label.getFont());
    g.drawText(label.getText(),
               label.getBorderSize().subtractedFrom(label.getLocalBounds()),
               label.getJustificationType(), false);
}

juce::Font RadarLookAndFeel::getLabelFont(juce::Label& label)
{
    if (const auto* slider = dynamic_cast<juce::Slider*>(label.getParentComponent());
        slider != nullptr && static_cast<bool>(
            slider->getProperties().getWithDefault("natambioCompactUtility", false)))
        return sansFont(11.0f, juce::Font::plain);

    if (label.getComponentID() == "natambio-value-box"
        || label.getComponentID() == "natambio-radar-value"
        || dynamic_cast<juce::Slider*>(label.getParentComponent()) != nullptr)
        return sansFont(10.0f, juce::Font::plain);

    return label.getFont();
}

void RadarLookAndFeel::drawToggleButton(juce::Graphics& g,
                                        juce::ToggleButton& button,
                                        bool shouldDrawButtonAsHighlighted,
                                        bool shouldDrawButtonAsDown)
{
    juce::ignoreUnused(shouldDrawButtonAsDown);
    auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
    const bool on = button.getToggleState();
    const float radius = bounds.getHeight() * 0.5f;

    g.setColour(juce::Colours::black.withAlpha(0.28f));
    g.fillRoundedRectangle(bounds.translated(0.0f, 2.0f), radius);
    juce::ColourGradient track(Theme::Colors::Chassis2(), bounds.getTopLeft(),
                               Theme::Colors::Module(), bounds.getBottomRight(), false);
    g.setGradientFill(track);
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(shouldDrawButtonAsHighlighted ? Theme::Colors::Primary()
                                              : Theme::Colors::Outline().withAlpha(0.82f));
    g.drawRoundedRectangle(bounds, radius, 1.0f);

    const float knobD = bounds.getHeight() - 5.0f;
    const float knobX = on ? bounds.getRight() - knobD - 2.5f : bounds.getX() + 2.5f;
    auto knob = juce::Rectangle<float>(knobX, bounds.getY() + 2.5f, knobD, knobD);
    g.setColour(juce::Colours::black.withAlpha(0.34f));
    g.fillEllipse(knob.translated(0.0f, 1.5f));
    juce::ColourGradient knobFace(on ? Theme::Colors::PrimaryLight()
                                     : Theme::Colors::ValueSurface(),
                                  knob.getTopLeft(),
                                  on ? Theme::Colors::Primary()
                                     : Theme::Colors::CreamShadow(),
                                  knob.getBottomRight(), false);
    g.setGradientFill(knobFace);
    g.fillEllipse(knob);
    g.setColour(juce::Colours::white.withAlpha(0.70f));
    g.drawEllipse(knob.reduced(1.0f), 1.0f);
}

void RadarLookAndFeel::drawComboBox(juce::Graphics& g,
                                    int width, int height,
                                    bool isButtonDown,
                                    int buttonX, int buttonY,
                                    int buttonW, int buttonH,
                                    juce::ComboBox& box)
{
    juce::ignoreUnused(buttonX, buttonY, buttonW, buttonH, box);
    auto bounds = juce::Rectangle<float>(0.5f, 0.5f,
                                         static_cast<float>(width) - 1.0f,
                                         static_cast<float>(height) - 1.0f);
    g.setColour(juce::Colours::black.withAlpha(0.12f));
    g.fillRoundedRectangle(bounds.translated(0.0f, 2.0f), 4.0f);
    juce::ColourGradient fill(Theme::Colors::ValueSurface(), bounds.getTopLeft(),
                              Theme::Colors::CreamShadow(), bounds.getBottomRight(), false);
    g.setGradientFill(fill);
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(isButtonDown ? Theme::Colors::Primary() : Theme::Colors::Outline());
    g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

    const float cx = bounds.getRight() - 15.0f;
    const float cy = bounds.getCentreY();
    juce::Path chevron;
    chevron.startNewSubPath(cx - 4.0f, cy - 2.0f);
    chevron.lineTo(cx, cy + 2.0f);
    chevron.lineTo(cx + 4.0f, cy - 2.0f);
    g.setColour(Theme::Colors::Ink());
    g.strokePath(chevron, juce::PathStrokeType(1.4f,
                                               juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
}

void RadarLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(10, 0, juce::jmax(1, box.getWidth() - 38), box.getHeight());
    label.setJustificationType(juce::Justification::centredLeft);
    label.setColour(juce::Label::textColourId, Theme::Colors::Ink());
}

void RadarLookAndFeel::drawButtonBackground(juce::Graphics& g,
                                            juce::Button& button,
                                            const juce::Colour& backgroundColour,
                                            bool shouldDrawButtonAsHighlighted,
                                            bool shouldDrawButtonAsDown)
{
    juce::ignoreUnused(backgroundColour);
    auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    const bool selected = button.getToggleState();
    const auto top = selected ? Theme::Colors::Primary()
                              : Theme::Colors::ValueSurface();
    const auto bottom = selected ? Theme::Colors::PrimaryDark()
                                 : Theme::Colors::CreamShadow();

    if (shouldDrawButtonAsDown)
        bounds = bounds.reduced(0.8f);

    juce::ColourGradient fill(top, bounds.getTopLeft(), bottom, bounds.getBottomRight(), false);
    g.setGradientFill(fill);
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(shouldDrawButtonAsHighlighted ? Theme::Colors::PrimaryDark()
                                              : Theme::Colors::Outline());
    g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
}

void RadarLookAndFeel::drawButtonText(juce::Graphics& g,
                                      juce::TextButton& button,
                                      bool shouldDrawButtonAsHighlighted,
                                      bool shouldDrawButtonAsDown)
{
    juce::ignoreUnused(shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
    g.setColour(button.getToggleState() ? Theme::Colors::Surface()
                                        : Theme::Colors::Ink());
    const float textSize = button.getWidth() < 58 ? 8.5f : 10.5f;
    g.setFont(sansFont(textSize, juce::Font::plain));
    g.drawText(button.getButtonText(), button.getLocalBounds().reduced(1, 0),
               juce::Justification::centred, true);
}
