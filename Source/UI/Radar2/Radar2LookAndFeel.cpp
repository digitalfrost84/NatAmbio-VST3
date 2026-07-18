#include "Radar2LookAndFeel.h"

#include "../Theme.h"

#include <algorithm>

void Radar2LookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                              const juce::Colour& colour,
                                              bool highlighted, bool down)
{
    if (!static_cast<bool>(button.getProperties().getWithDefault("natambioSidebar", false)))
    {
        RadarLookAndFeel::drawButtonBackground(g, button, colour, highlighted, down);
        return;
    }
    // The control panel paints the continuous curved spine. Keeping the
    // button transparent avoids reintroducing a rectangular button body.
    juce::ignoreUnused(g, highlighted, down);
}

void Radar2LookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                        bool, bool)
{
    if (!static_cast<bool>(button.getProperties().getWithDefault("natambioSidebar", false)))
    {
        RadarLookAndFeel::drawButtonText(g, button, false, false);
        return;
    }
    g.setColour(Theme::Colors::Surface().withAlpha(0.88f));
    const auto centre = button.getLocalBounds().toFloat().getCentre();
    const float direction = button.getButtonText() == "<" ? -1.0f : 1.0f;
    juce::Path chevron;
    chevron.startNewSubPath(centre.x - direction * 1.7f, centre.y - 3.0f);
    chevron.lineTo(centre.x + direction * 1.4f, centre.y);
    chevron.lineTo(centre.x - direction * 1.7f, centre.y + 3.0f);
    g.strokePath(chevron, juce::PathStrokeType(
        1.05f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Slider::SliderLayout Radar2LookAndFeel::getSliderLayout(juce::Slider& slider)
{
    if (slider.getSliderStyle() != juce::Slider::LinearVertical)
    {
        const bool compactUtility = static_cast<bool>(
            slider.getProperties().getWithDefault("natambioCompactUtility", false));
        if (compactUtility)
        {
            juce::Slider::SliderLayout layout;
            auto area = slider.getLocalBounds();
            auto textRow = area.removeFromTop(14);
            const int textWidth = juce::jmin(slider.getTextBoxWidth(), textRow.getWidth());
            layout.textBoxBounds = textRow.removeFromRight(textWidth);
            area.removeFromTop(1);
            layout.sliderBounds = area.removeFromTop(18);
            return layout;
        }

        auto layout = RadarLookAndFeel::getSliderLayout(slider);
        if (static_cast<bool>(slider.getProperties().getWithDefault(
                "natambioDarkValue", false)))
            layout.textBoxBounds.translate(-8, 0);
        const int railInset = static_cast<int>(
            slider.getProperties().getWithDefault("natambioRailInset", 0));
        if (railInset > 0)
            layout.sliderBounds.reduce(railInset, 0);
        return layout;
    }

    juce::Slider::SliderLayout layout;
    auto area = slider.getLocalBounds();
    const int textHeight = juce::jmin(18, area.getHeight());
    auto textStrip = area.removeFromBottom(textHeight);
    const int textWidth = juce::jmin(slider.getTextBoxWidth(), textStrip.getWidth());
    layout.textBoxBounds = textStrip.withSizeKeepingCentre(textWidth, textHeight);
    area.removeFromBottom(2);
    layout.sliderBounds = area;
    return layout;
}

void Radar2LookAndFeel::drawLinearSlider(juce::Graphics& g,
                                         int x, int y, int width, int height,
                                         float sliderPos,
                                         float minSliderPos,
                                         float maxSliderPos,
                                         juce::Slider::SliderStyle style,
                                         juce::Slider& slider)
{
    juce::ignoreUnused(minSliderPos, maxSliderPos);

    if (style != juce::Slider::LinearVertical)
    {
        RadarLookAndFeel::drawLinearSlider(g, x, y, width, height, sliderPos,
                                            minSliderPos, maxSliderPos, style, slider);

        if (style == juce::Slider::LinearHorizontal
            && static_cast<bool>(slider.getProperties().getWithDefault(
                "natambioDetents", false)))
        {
            const auto bounds = juce::Rectangle<float>(static_cast<float>(x),
                                                        static_cast<float>(y),
                                                        static_cast<float>(width),
                                                        static_cast<float>(height))
                                    .reduced(8.0f, 1.0f);
            const int detents = juce::jmax(2, static_cast<int>(
                slider.getProperties().getWithDefault("natambioDetentCount", 20)));
            const float tickY = bounds.getCentreY() + 7.0f;
            g.setColour(Theme::Colors::Outline().withAlpha(0.78f));
            for (int i = 0; i < detents; ++i)
            {
                const float norm = static_cast<float>(i) / static_cast<float>(detents - 1);
                const float tickX = bounds.getX() + norm * bounds.getWidth();
                g.fillEllipse(tickX - 0.7f, tickY - 0.7f, 1.4f, 1.4f);
            }
        }
        return;
    }

    auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                          static_cast<float>(width), static_cast<float>(height))
                      .reduced(4.0f, 2.0f);
    if (bounds.getWidth() < 12.0f || bounds.getHeight() < 24.0f)
        return;

    const float centreX = bounds.getCentreX();
    const float railTop = bounds.getY() + 5.0f;
    const float railBottom = bounds.getBottom() - 5.0f;
    const float position = juce::jlimit(railTop, railBottom, sliderPos);

    g.setColour(Theme::Colors::Outline().withAlpha(0.72f));
    constexpr int tickCount = 9;
    for (int i = 0; i < tickCount; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(tickCount - 1);
        const float tickY = railTop + norm * (railBottom - railTop);
        const float tickLength = (i % 2 == 0) ? 5.0f : 3.0f;
        g.drawLine(centreX - 17.0f, tickY, centreX - 17.0f + tickLength, tickY, 0.8f);
        g.drawLine(centreX + 17.0f - tickLength, tickY, centreX + 17.0f, tickY, 0.8f);
    }

    g.setColour(juce::Colours::black.withAlpha(0.14f));
    g.fillRoundedRectangle(centreX - 2.0f, railTop, 4.0f, railBottom - railTop, 1.5f);
    g.setColour(Theme::Colors::Rail().withAlpha(0.78f));
    g.fillRect(centreX - 0.6f, railTop, 1.2f, railBottom - railTop);
    g.setColour(slider.isEnabled() ? Theme::Colors::Primary()
                                   : Theme::Colors::ControlDisabled());
    g.fillRect(centreX - 1.0f, position, 2.0f, railBottom - position);

    // NAE mix faders are larger than XTC tabs, but remain subordinate to the
    // section itself. This 22 px cap is the Radar 2 primary-fader standard.
    const float capWidth = juce::jmin(22.0f, bounds.getWidth() - 4.0f);
    constexpr float capHeight = 14.0f;
    auto cap = juce::Rectangle<float>(centreX - capWidth * 0.5f,
                                      position - capHeight * 0.5f,
                                      capWidth, capHeight);
    cap.setY(juce::jlimit(bounds.getY(), bounds.getBottom() - capHeight, cap.getY()));

    g.setColour(juce::Colours::black.withAlpha(0.20f));
    g.fillRoundedRectangle(cap.translated(0.0f, 2.0f), 2.3f);
    juce::ColourGradient face(Theme::Colors::ValueSurface(), cap.getTopLeft(),
                              Theme::Colors::CreamShadow(), cap.getBottomRight(), false);
    g.setGradientFill(face);
    g.fillRoundedRectangle(cap, 2.3f);
    g.setColour(Theme::Colors::Outline());
    g.drawRoundedRectangle(cap, 2.3f, 0.9f);
    g.setColour(Theme::Colors::Primary());
    g.drawLine(cap.getX() + 5.0f, cap.getCentreY(), cap.getRight() - 5.0f,
               cap.getCentreY(), 1.4f);
}
