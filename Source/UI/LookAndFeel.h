#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

/**
 * @brief Custom LookAndFeel for the NatAmbio UI (JUCE 8).
 *
 * Ground-up rewrite. Responsibilities:
 *  - Strict typeface routing: bundled Inter (sans) for headers/labels and
 *    bundled Recursive Mono Sans for every numeric readout / slider value box.
 *    System font fallbacks are never used once the bundled assets load.
 *  - Slider value text boxes with mathematically capped dimensions and text
 *    that is always centred and guaranteed never to overflow the box border
 *    (worst-case token "-18.0 dB").
 *  - Horizontal fader / toggle rendering that matches the pixel reference:
 *    orange-red active rail, grey inactive rail, square charcoal thumb.
 *
 * All geometry is derived relationally from the component bounds; there are no
 * magic absolute offsets baked into any paint routine.
 */
class NatAmbioLookAndFeel : public juce::LookAndFeel_V4
{
public:
    NatAmbioLookAndFeel();

    // ---- Value-box geometry contract ----------------------------------------
    static constexpr int  kValueBoxWidth  = 54;   // capped width  (px, logical)
    static constexpr int  kValueBoxHeight = 26;   // capped height (px, logical)
    static constexpr float kValueFontPt   = 11.0f; // target readout point size

    // Sliders --------------------------------------------------------------
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          const juce::Slider::SliderStyle style, juce::Slider& slider) override;

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override;

    juce::Label* createSliderTextBox(juce::Slider& slider) override;
    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override;
    juce::Font getSliderPopupFont(juce::Slider& slider) override;

    // Toggle / buttons -----------------------------------------------------
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    void drawButtonText(juce::Graphics& g, juce::TextButton& button,
                        bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    // Combobox -------------------------------------------------------------
    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override;

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override;

    // Text editors ---------------------------------------------------------
    void fillTextEditorBackground(juce::Graphics& g, int width, int height,
                                  juce::TextEditor& editor) override;
    void drawTextEditorOutline(juce::Graphics& g, int width, int height,
                               juce::TextEditor& editor) override;

    // Labels / value boxes -------------------------------------------------
    void drawLabel(juce::Graphics& g, juce::Label& label) override;

    // Font routing ---------------------------------------------------------
    juce::Font getLabelFont(juce::Label& label) override;

    // Accessors for shared bundled typefaces.
    juce::Font sansFont(float height, int style = juce::Font::plain) const;
    juce::Font monoFont(float height, int style = juce::Font::plain) const;

private:
    juce::Typeface::Ptr interTypeface;      // Sans-serif: headers + labels
    juce::Typeface::Ptr monoTypeface;       // Monospaced: all numeric readouts

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NatAmbioLookAndFeel)
};
