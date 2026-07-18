#include "LookAndFeel.h"
#include "BinaryData.h"

#include <cmath>

//==============================================================================
//  Local helpers
//==============================================================================
namespace
{
    float componentScale(const juce::Component& c)
    {
        return juce::jmax(1.0f, juce::Component::getApproximateScaleFactorForComponent(&c));
    }

    float snap(float value, float scale)
    {
        return std::round(value * scale) / scale;
    }

    juce::Rectangle<float> snapRect(juce::Rectangle<float> r, float scale)
    {
        const auto x = snap(r.getX(), scale);
        const auto y = snap(r.getY(), scale);
        const auto right = snap(r.getRight(), scale);
        const auto bottom = snap(r.getBottom(), scale);
        return { x, y, right - x, bottom - y };
    }

    const juce::Colour kValueBoxText { 0xff2b2b2b };
    constexpr int kValueBoxFontStyle = juce::Font::plain;
    const juce::Colour kValueBoxFill { 0xffffffff };

    bool isSliderValueBoxLabel(const juce::Label& label)
    {
        return dynamic_cast<const juce::Slider*>(label.getParentComponent()) != nullptr;
    }

    void applyValueBoxEditorColours(juce::TextEditor& editor)
    {
        editor.setColour(juce::TextEditor::textColourId, kValueBoxText);
        editor.setColour(juce::TextEditor::backgroundColourId, kValueBoxFill);
        editor.setColour(juce::TextEditor::highlightColourId, Theme::Colors::PrimaryLight());
        editor.setColour(juce::TextEditor::highlightedTextColourId, kValueBoxText);
        editor.setColour(juce::TextEditor::outlineColourId, Theme::Colors::Outline());
        editor.setColour(juce::TextEditor::focusedOutlineColourId, Theme::Colors::Primary());
        editor.applyColourToAllText(kValueBoxText, false);
    }

    void applyValueBoxLabelColours(juce::Label& label)
    {
        label.setColour(juce::Label::textColourId, kValueBoxText);
        label.setColour(juce::Label::backgroundColourId, kValueBoxFill);
        label.setColour(juce::Label::outlineColourId, Theme::Colors::Outline());
        label.setColour(juce::Label::textWhenEditingColourId, kValueBoxText);
        label.setColour(juce::Label::backgroundWhenEditingColourId, kValueBoxFill);
        label.setColour(juce::Label::outlineWhenEditingColourId, Theme::Colors::Primary());
        label.setColour(juce::TextEditor::textColourId, kValueBoxText);
        label.setColour(juce::TextEditor::backgroundColourId, kValueBoxFill);
        label.setColour(juce::TextEditor::highlightColourId, Theme::Colors::PrimaryLight());
        label.setColour(juce::TextEditor::highlightedTextColourId, kValueBoxText);
        label.setColour(juce::TextEditor::outlineColourId, Theme::Colors::Outline());
        label.setColour(juce::TextEditor::focusedOutlineColourId, Theme::Colors::Primary());
    }

    void drawValueBoxLabel(juce::Graphics& g, juce::Label& label, const NatAmbioLookAndFeel& lnf);

    //--------------------------------------------------------------------------
    //  Value box label: editable numeric field owned by each slider.
    //--------------------------------------------------------------------------
    class ValueBoxLabel : public juce::Label
    {
    public:
        explicit ValueBoxLabel(const NatAmbioLookAndFeel& lnf) : owner(lnf)
        {
            setComponentID("natambio-value-box");
            setEditable(false, true, false);
            setJustificationType(juce::Justification::centred);
            setBorderSize(juce::BorderSize<int>(0));
            setMinimumHorizontalScale(1.0f);
            applyValueBoxLabelColours(*this);
        }

        void paint(juce::Graphics& g) override
        {
            applyValueBoxLabelColours(*this);
            drawValueBoxLabel(g, *this, owner);
        }

    protected:
        juce::TextEditor* createEditorComponent() override
        {
            auto* boxEditor = juce::Label::createEditorComponent();
            boxEditor->setFont(owner.monoFont(NatAmbioLookAndFeel::kValueFontPt,
                                              kValueBoxFontStyle));
            boxEditor->setJustification(juce::Justification::centred);
            boxEditor->setIndents(2, 0);
            boxEditor->setBorder(juce::BorderSize<int>(0));
            boxEditor->setScrollbarsShown(false);
            applyValueBoxEditorColours(*boxEditor);
            return boxEditor;
        }

        void editorShown(juce::TextEditor* textEditor) override
        {
            juce::Label::editorShown(textEditor);
            if (textEditor != nullptr)
                applyValueBoxEditorColours(*textEditor);
        }

    private:
        const NatAmbioLookAndFeel& owner;
    };

    void drawValueBoxLabel(juce::Graphics& g, juce::Label& label, const NatAmbioLookAndFeel& lnf)
    {
        const auto scale = componentScale(label);
        const auto bounds = snapRect(label.getLocalBounds().toFloat(), scale);

        g.setColour(kValueBoxFill);
        g.fillRect(bounds);
        g.setColour(Theme::Colors::Outline());
        g.drawRect(bounds, 1.0f);

        if (! label.isBeingEdited())
        {
            const auto textArea = label.getLocalBounds().toFloat().reduced(4.0f, 2.0f);
            const auto text = label.getText();

            auto valueFont = lnf.monoFont(NatAmbioLookAndFeel::kValueFontPt,
                                          kValueBoxFontStyle);
            while (valueFont.getHeight() > 6.0f
                   && juce::GlyphArrangement::getStringWidth(valueFont, text) > textArea.getWidth())
                valueFont = valueFont.withHeight(valueFont.getHeight() - 0.25f);

            g.setFont(valueFont);
            g.setColour(kValueBoxText);
            g.drawText(text, textArea, juce::Justification::centred, false);
        }
    }
}

//==============================================================================
//  Construction: load and cache the two bundled typefaces.
//==============================================================================
NatAmbioLookAndFeel::NatAmbioLookAndFeel()
{
    setColourScheme(getLightColourScheme());

    interTypeface = juce::Typeface::createSystemTypefaceFor(
        BinaryData::InterMedium_ttf, static_cast<size_t>(BinaryData::InterMedium_ttfSize));
    monoTypeface = juce::Typeface::createSystemTypefaceFor(
        BinaryData::RecursiveMonoSansRegular_ttf,
        static_cast<size_t>(BinaryData::RecursiveMonoSansRegular_ttfSize));

    if (interTypeface != nullptr)
    {
        setDefaultSansSerifTypeface(interTypeface);
        Theme::Typography::setUiTypeface(interTypeface);
    }
    else
        setDefaultSansSerifTypefaceName(Theme::Typography::getUiFontName());

    // Register the mono typeface used by numeric readouts and slider values.
    if (monoTypeface != nullptr)
        Theme::Typography::setMonoTypeface(monoTypeface);

    // Palette (sampled from the visual reference) --------------------------
    setColour(juce::ResizableWindow::backgroundColourId, Theme::Colors::Background());
    setColour(juce::DocumentWindow::backgroundColourId,  Theme::Colors::Background());

    setColour(juce::Label::textColourId, Theme::Colors::Ink());

    setColour(juce::Slider::backgroundColourId, Theme::Colors::Surface());
    setColour(juce::Slider::thumbColourId,      Theme::Colors::Charcoal());
    setColour(juce::Slider::trackColourId,      Theme::Colors::Rail());
    setColour(juce::Slider::textBoxTextColourId,       Theme::Colors::ValueInk());
    setColour(juce::Slider::textBoxBackgroundColourId, Theme::Colors::ValueSurface());
    setColour(juce::Slider::textBoxOutlineColourId,    Theme::Colors::Outline());

    setColour(juce::TextEditor::textColourId,            Theme::Colors::ValueInk());
    setColour(juce::TextEditor::backgroundColourId,    Theme::Colors::ValueSurface());
    setColour(juce::TextEditor::highlightColourId,       Theme::Colors::PrimaryLight());
    setColour(juce::TextEditor::highlightedTextColourId, Theme::Colors::ValueInk());
    setColour(juce::TextEditor::outlineColourId,         Theme::Colors::Outline());
    setColour(juce::TextEditor::focusedOutlineColourId,  Theme::Colors::Primary());
    setColour(juce::CaretComponent::caretColourId,       Theme::Colors::Primary());

    setColour(juce::ComboBox::backgroundColourId, Theme::Colors::Surface());
    setColour(juce::ComboBox::textColourId,       Theme::Colors::Ink());
    setColour(juce::ComboBox::outlineColourId,    Theme::Colors::Outline());

    setColour(juce::TextButton::buttonColourId,  Theme::Colors::Surface());
    setColour(juce::TextButton::textColourOffId, Theme::Colors::Ink());
    setColour(juce::TextButton::textColourOnId,  Theme::Colors::Primary());
}

//==============================================================================
//  Typeface accessors
//==============================================================================
juce::Font NatAmbioLookAndFeel::sansFont(float height, int style) const
{
    if (interTypeface != nullptr)
    {
        auto f = juce::Font(juce::FontOptions(interTypeface).withHeight(height));
        f.setBold((style & juce::Font::bold) != 0);
        f.setItalic((style & juce::Font::italic) != 0);
        return f;
    }
    return juce::Font(juce::FontOptions(Theme::Typography::getUiFontName(), height, style));
}

juce::Font NatAmbioLookAndFeel::monoFont(float height, int style) const
{
    if (monoTypeface != nullptr)
    {
        auto f = juce::Font(juce::FontOptions(monoTypeface).withHeight(height));
        f.setBold((style & juce::Font::bold) != 0);
        f.setItalic((style & juce::Font::italic) != 0);
        return f;
    }
    return sansFont(height, style);
}

//==============================================================================
//  Label drawing: route slider value boxes through the high-contrast path.
//==============================================================================
void NatAmbioLookAndFeel::drawLabel(juce::Graphics& g, juce::Label& label)
{
    if (label.getComponentID() == "natambio-value-box" || isSliderValueBoxLabel(label))
    {
        applyValueBoxLabelColours(label);
        drawValueBoxLabel(g, label, *this);
        return;
    }

    juce::LookAndFeel_V2::drawLabel(g, label);
}

//==============================================================================
//  Font routing: intercept slider value boxes -> bundled mono at fixed size.
//==============================================================================
juce::Font NatAmbioLookAndFeel::getLabelFont(juce::Label& label)
{
    if (label.getComponentID() == "natambio-value-box" || isSliderValueBoxLabel(label))
        return monoFont(kValueFontPt, kValueBoxFontStyle);

    return sansFont(static_cast<float>(Theme::Typography::BodySize), juce::Font::bold);
}

//==============================================================================
//  Text editor styling (slider value entry).
//==============================================================================
void NatAmbioLookAndFeel::fillTextEditorBackground(juce::Graphics& g, int width, int height,
                                                   juce::TextEditor& editor)
{
    g.setColour(editor.findColour(juce::TextEditor::backgroundColourId));
    g.fillRect(0, 0, width, height);
}

void NatAmbioLookAndFeel::drawTextEditorOutline(juce::Graphics& g, int width, int height,
                                                juce::TextEditor& editor)
{
    if (! editor.isEnabled())
        return;

    const bool focused = editor.hasKeyboardFocus(true) && ! editor.isReadOnly();
    g.setColour(editor.findColour(focused ? juce::TextEditor::focusedOutlineColourId
                                          : juce::TextEditor::outlineColourId));
    g.drawRect(0, 0, width, height, focused ? 2 : 1);
}

//==============================================================================
//  Value box factory + capped layout.
//==============================================================================
juce::Label* NatAmbioLookAndFeel::createSliderTextBox(juce::Slider& slider)
{
    slider.setColour(juce::Slider::textBoxTextColourId, kValueBoxText);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, kValueBoxFill);
    slider.setColour(juce::Slider::textBoxOutlineColourId, Theme::Colors::Outline());
    slider.setColour(juce::Slider::textBoxHighlightColourId, Theme::Colors::PrimaryLight());

    auto* label = new ValueBoxLabel(*this);
    applyValueBoxLabelColours(*label);
    return label;
}

juce::Slider::SliderLayout NatAmbioLookAndFeel::getSliderLayout(juce::Slider& slider)
{
    auto layout = juce::LookAndFeel_V4::getSliderLayout(slider);

    // Hard-cap the value box to the shared contract dimensions and keep it
    // centred within whatever text-box strip JUCE reserved.
    layout.textBoxBounds = layout.textBoxBounds.withSizeKeepingCentre(
        juce::jmin(layout.textBoxBounds.getWidth(),  kValueBoxWidth),
        juce::jmin(layout.textBoxBounds.getHeight(), kValueBoxHeight));

    return layout;
}

juce::Font NatAmbioLookAndFeel::getSliderPopupFont(juce::Slider& slider)
{
    juce::ignoreUnused(slider);
    return monoFont(kValueFontPt, kValueBoxFontStyle);
}

//==============================================================================
//  Horizontal fader (matches reference: orange active rail -> square charcoal
//  thumb -> grey inactive rail).
//==============================================================================
void NatAmbioLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPos, float minSliderPos, float maxSliderPos,
                                           const juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        juce::LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos,
                                               minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const auto scale  = componentScale(slider);
    const auto bounds = juce::Rectangle<float>((float) x, (float) y, (float) width, (float) height);

    const float thumbW   = 11.0f;
    const float railY     = snap(bounds.getCentreY(), scale);
    const float railStart = snap(bounds.getX() + thumbW * 0.5f, scale);
    const float railEnd   = snap(bounds.getRight() - thumbW * 0.5f, scale);
    const float pos       = juce::jlimit(railStart, railEnd, sliderPos);

    // Inactive (grey) rail across the full track.
    g.setColour(Theme::Colors::Rail());
    g.fillRect(juce::Rectangle<float>(railStart, railY - 1.0f, railEnd - railStart, 2.0f));

    // Active (orange-red) rail from the start up to the thumb.
    g.setColour(slider.isEnabled() ? Theme::Colors::Primary()
                                   : Theme::Colors::ControlDisabled());
    g.fillRect(juce::Rectangle<float>(railStart, railY - 1.0f, pos - railStart, 2.0f));

    // Square charcoal thumb.
    auto thumb = snapRect(juce::Rectangle<float>(pos - thumbW * 0.5f,
                                                 railY - thumbW * 0.5f,
                                                 thumbW, thumbW), scale);
    g.setColour(slider.isEnabled() ? Theme::Colors::Charcoal()
                                   : Theme::Colors::ControlDisabled());
    g.fillRect(thumb);

    if (slider.isMouseOverOrDragging())
    {
        g.setColour(Theme::Colors::Primary().withAlpha(0.85f));
        g.drawRect(thumb.expanded(1.5f), 1.0f);
    }
}

//==============================================================================
//  Rotary (kept minimal; the reference UI uses only horizontal faders).
//==============================================================================
void NatAmbioLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPosProportional, float rotaryStartAngle,
                                           float rotaryEndAngle, juce::Slider& slider)
{
    juce::ignoreUnused(slider);
    auto bounds  = juce::Rectangle<float>((float) x, (float) y, (float) width, (float) height).reduced(6.0f);
    auto radius  = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    auto centreX = bounds.getCentreX();
    auto centreY = bounds.getCentreY();
    auto angle   = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    g.setColour(Theme::Colors::Surface2());
    g.fillEllipse(centreX - radius, centreY - radius, radius * 2.0f, radius * 2.0f);

    juce::Path arc;
    arc.addCentredArc(centreX, centreY, radius, radius, 0.0f, rotaryStartAngle, angle, true);
    g.setColour(Theme::Colors::Primary());
    g.strokePath(arc, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float thumbR = radius * 0.28f;
    const float tx = centreX + radius * std::cos(angle - juce::MathConstants<float>::halfPi);
    const float ty = centreY + radius * std::sin(angle - juce::MathConstants<float>::halfPi);
    g.setColour(Theme::Colors::Charcoal());
    g.fillEllipse(tx - thumbR, ty - thumbR, thumbR * 2.0f, thumbR * 2.0f);
}

//==============================================================================
//  Toggle switch (pill with orange knob, matches reference).
//==============================================================================
void NatAmbioLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                           bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    juce::ignoreUnused(shouldDrawButtonAsDown);

    const auto scale = componentScale(button);
    auto bounds = snapRect(button.getLocalBounds().toFloat().reduced(1.0f), scale);
    const bool on = button.getToggleState();

    const float radius = bounds.getHeight() * 0.5f;

    // Pill track.
    g.setColour(Theme::Colors::Surface2());
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(shouldDrawButtonAsHighlighted ? Theme::Colors::Primary()
                                              : Theme::Colors::Outline());
    g.drawRoundedRectangle(bounds, radius, 1.0f);

    // Knob.
    const float knobD = bounds.getHeight() - 4.0f;
    const float knobX = on ? bounds.getRight() - knobD - 2.0f
                           : bounds.getX() + 2.0f;
    auto knob = snapRect(juce::Rectangle<float>(knobX, bounds.getY() + 2.0f, knobD, knobD), scale);

    g.setColour(on ? Theme::Colors::Primary() : Theme::Colors::Rail());
    g.fillEllipse(knob);
}

//==============================================================================
//  Buttons / combobox
//==============================================================================
void NatAmbioLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                               const juce::Colour& backgroundColour,
                                               bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    juce::ignoreUnused(backgroundColour, shouldDrawButtonAsDown);
    const auto scale = componentScale(button);
    auto bounds = snapRect(button.getLocalBounds().toFloat(), scale);

    g.setColour(shouldDrawButtonAsHighlighted ? Theme::Colors::PrimaryDark()
                                              : Theme::Colors::Surface());
    g.fillRect(bounds);
    g.setColour(Theme::Colors::Outline());
    g.drawRect(bounds, 1.0f);
}

void NatAmbioLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                         bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    juce::ignoreUnused(shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
    g.setColour(Theme::Colors::Ink());
    g.setFont(sansFont(static_cast<float>(Theme::Typography::BodySize)));
    g.drawText(button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, true);
}

void NatAmbioLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                                       int buttonX, int buttonY, int buttonW, int buttonH,
                                       juce::ComboBox& box)
{
    juce::ignoreUnused(buttonX, buttonY, buttonW, buttonH, box);
    auto bounds = juce::Rectangle<int>(0, 0, width, height);
    g.setColour(Theme::Colors::Surface());
    g.fillRect(bounds);
    g.setColour(isButtonDown ? Theme::Colors::Primary() : Theme::Colors::Outline());
    g.drawRect(bounds, 1);
}

void NatAmbioLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(Theme::Spacing::sm, Theme::Spacing::xs,
                    box.getWidth() - Theme::ComponentSize::buttonMedium, box.getHeight());
    label.setColour(juce::Label::textColourId, Theme::Colors::Ink());
}
