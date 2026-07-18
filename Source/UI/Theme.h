#pragma once

#include <juce_graphics/juce_graphics.h>

/**
 * @brief Design system tokens for consistent UI theming.
 * 
 * Defines:
 * - Colors (primary, neutrals, system)
 * - Typography (sizes, weights)
 * - Spacing (base unit = 4px)
 * - Corner radius
 * - Shadows
 * - Component sizes
 * 
 * All UI components should reference these constants.
 */
namespace Theme
{
    // ===========================================================================
    // Colors
    // ===========================================================================

    // Brand colors
    namespace Colors
    {
        inline auto Primary() { return juce::Colour(0xFFC0472B); }       // Muted orange-red accent (sampled)
        inline auto PrimaryDark() { return juce::Colour(0xFF9C3721); }
        inline auto PrimaryLight() { return juce::Colour(0xFFEBD3C6); }

        // Neutrals (values sampled directly from the visual ground-truth reference)
        inline auto Background() { return juce::Colour(0xFF141312); }   // near-black chassis
        inline auto Chassis2() { return juce::Colour(0xFF0E0D0C); }     // top bar / darkest frame
        inline auto Surface() { return juce::Colour(0xFFF3F0E7); }      // cream faceplate
        inline auto Surface2() { return juce::Colour(0xFFE3DED2); }     // meter track / recessed cream
        inline auto Outline() { return juce::Colour(0xFFB7AF9F); }      // value-box / control hairline
        inline auto Hairline() { return juce::Colour(0xFFCFC9BB); }     // section dividers
        inline auto Ink() { return juce::Colour(0xFF2B2B2B); }          // high-contrast charcoal text
        inline auto Rail() { return juce::Colour(0xFF9A968E); }         // inactive slider rail
        inline auto Module() { return juce::Colour(0xFF252522); }
        inline auto CreamShadow() { return juce::Colour(0xFFDDD6C8); }

        // High-contrast charcoal used for all readouts / meter fills (#2B2B2B).
        inline auto Charcoal() { return juce::Colour(0xFF2B2B2B); }

        // Slider value boxes: maximum legibility on the cream faceplate.
        inline auto ValueInk() { return juce::Colour(0xFF0A0A0A); }      // near-black numerics
        inline auto ValueSurface() { return juce::Colour(0xFFFFFFFF); }  // white recessed field

        // Text colors
        inline auto TextPrimary() { return Ink(); }
        inline auto TextSecondary() { return juce::Colour(0xFF2F2D28); }
        inline auto TextTertiary() { return juce::Colour(0xFF4F4A40); }

        // System colors
        inline auto Success() { return juce::Colour(0xFF10B981); }    // Green
        inline auto Warning() { return juce::Colour(0xFFF59E0B); }    // Amber
        inline auto Error() { return juce::Colour(0xFFEF4444); }    // Red
        inline auto Info() { return juce::Colour(0xFF3B82F6); }    // Blue

        // Control states
        inline auto ControlOn() { return Primary(); }
        inline auto ControlOff() { return Surface(); }
        inline auto ControlHover() { return PrimaryDark(); }
        inline auto ControlDisabled() { return juce::Colour(0xFFB8B1A4); }
    }

    // ===========================================================================
    // Typography
    // ===========================================================================

    namespace Typography
    {
        constexpr int HeadingSize   = 21;
        constexpr int BodySize      = 12;
        constexpr int CaptionSize   = 10;
        constexpr int ValueSize     = 11;
        constexpr int SmallSize     = 9;

        inline juce::String getUiFontName()
        {
            return "Inter";
        }

        inline juce::String getMonoFontName()
        {
            return "Recursive Mono";
        }

        inline juce::Typeface::Ptr& getUiTypefaceStorage()
        {
            static juce::Typeface::Ptr uiTypeface;
            return uiTypeface;
        }

        inline void setUiTypeface(juce::Typeface::Ptr typeface)
        {
            getUiTypefaceStorage() = std::move(typeface);
        }

        inline juce::Typeface::Ptr& getMonoTypefaceStorage()
        {
            static juce::Typeface::Ptr monoTypeface;
            return monoTypeface;
        }

        inline void setMonoTypeface(juce::Typeface::Ptr typeface)
        {
            getMonoTypefaceStorage() = std::move(typeface);
        }

        inline auto makeFont(float height, int style = juce::Font::plain)
        {
            if (auto typeface = getUiTypefaceStorage())
            {
                auto font = juce::Font(juce::FontOptions(typeface).withHeight(height));
                font.setBold((style & juce::Font::bold) != 0);
                font.setItalic((style & juce::Font::italic) != 0);
                font.setUnderline((style & juce::Font::underlined) != 0);
                return font;
            }
            return juce::Font(juce::FontOptions(getUiFontName(), height, style));
        }

        inline auto makeMonoFont(float height, int style = juce::Font::plain)
        {
            if (auto typeface = getMonoTypefaceStorage())
            {
                auto font = juce::Font(juce::FontOptions(typeface).withHeight(height));
                font.setBold((style & juce::Font::bold) != 0);
                font.setItalic((style & juce::Font::italic) != 0);
                font.setUnderline((style & juce::Font::underlined) != 0);
                return font;
            }

            return juce::Font(juce::FontOptions(getMonoFontName(), height, style));
        }

        inline auto getHeadingFont()
        {
            return makeFont(static_cast<float>(HeadingSize), juce::Font::bold);
        }

        inline auto getBodyFont()
        {
            return makeFont(static_cast<float>(BodySize), juce::Font::bold);
        }

        inline auto getCaptionFont()
        {
            return makeFont(static_cast<float>(CaptionSize));
        }

        inline auto getValueFont()
        {
            return makeMonoFont(static_cast<float>(ValueSize));
        }

        inline auto getMonoFont(float height)
        {
            return makeMonoFont(height);
        }

        inline auto getSmallFont()
        {
            return makeFont(static_cast<float>(SmallSize));
        }
    }

    // ===========================================================================
    // Spacing (base unit = 4px)
    // ===========================================================================

    namespace Spacing
    {
        constexpr int baseUnit   = 4;
        constexpr int xs         = baseUnit * 1;   // 4px
        constexpr int sm         = baseUnit * 2;   // 8px
        constexpr int md         = baseUnit * 4;   // 16px
        constexpr int lg         = baseUnit * 6;   // 24px
        constexpr int xl         = baseUnit * 8;   // 32px
        constexpr int xxl        = baseUnit * 12;  // 48px
    }

    // ===========================================================================
    // Corner Radius
    // ===========================================================================

    namespace CornerRadius
    {
        constexpr float xs   = 2.0f;
        constexpr float sm   = 4.0f;
        constexpr float md   = 4.0f;
        constexpr float lg   = 6.0f;
        constexpr float full = 50.0f;
    }

    // ===========================================================================
    // Component Sizes
    // ===========================================================================

    namespace ComponentSize
    {
        // Button sizes
        constexpr int buttonSmall      = 24;
        constexpr int buttonMedium     = 32;
        constexpr int buttonLarge      = 48;

        // Slider sizes
        constexpr int sliderThumbRadius    = 5;
        constexpr int sliderTrackHeight    = 2;
        constexpr int sliderWidth          = 120;
        constexpr int sliderHeight         = 120;

        // Control sizes
        constexpr int minControlWidth      = 60;
        constexpr int minControlHeight     = 28;

        // Editor window
        constexpr int editorMinWidth       = 860;
        constexpr int editorMinHeight      = 370;
        constexpr int editorDefaultWidth   = 980;
        constexpr int editorDefaultHeight  = 410;
        constexpr int editorMaxWidth       = 1120;
        constexpr int editorMaxHeight      = 470;
        constexpr float editorAspectRatio  = 2.3902439f;  // 980:410
    }

    // ===========================================================================
    // Shadows & Depth
    // ===========================================================================

    namespace Shadows
    {
        inline auto createDropShadow()
        {
            return juce::DropShadow(juce::Colours::black.withAlpha(0.4f), 8, { 0, 2 });
        }

        inline auto createElevatedShadow()
        {
            return juce::DropShadow(juce::Colours::black.withAlpha(0.2f), 4, { 0, 1 });
        }
    }

    // ===========================================================================
    // Animation / Timing
    // ===========================================================================

    namespace Animation
    {
        constexpr int animationDurationMs = 150;
    }
}
