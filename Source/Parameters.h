#ifndef PARAMETERS_H
#define PARAMETERS_H

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

/**
 * @brief NatAmbio plugin parameters (upstream-aligned).
 * 
 * NatAmbio is treated as ONE stereo spatial effect:
 *   Input → NAE (extraction) → XTC (binaural) → Output Trim → Output
 * 
 * Parameters expose:
 * - NAE: Front Gain, Ambience Gain, Window Blocks
 * - XTC: Azimuth, ITD, ILD, ILD Alpha, Bass Rolloff, compatibility algorithm
 * - Global: Bypass, Output Trim
 */
struct PluginParameters
{
    // ============ Parameter IDs ============
    // Global
    static constexpr auto outputTrimID  = "output_trim";
    static constexpr auto bypassID      = "bypass";

    // NAE (Ambient Extraction)
    static constexpr auto naeFrontGainID     = "nae_front_gain";
    static constexpr auto naeAmbienceGainID  = "nae_ambience_gain";
    static constexpr auto naeWindowLengthID  = "nae_window_length";

    // XTC (Binaural Rendering)
    static constexpr auto xtcAzimuthID   = "xtc_azimuth";
    static constexpr auto xtcItdID       = "xtc_itd";
    static constexpr auto xtcIldID       = "xtc_ild";
    static constexpr auto xtcAlgorithmID = "xtc_algorithm";
    static constexpr auto xtcIldAlphaID  = "xtc_ild_alpha";
    static constexpr auto xtcIldSlopeStartID = "xtc_ild_slope_start";

    // ============ Default Values ============
    // Global
    static constexpr float outputTrimDefault = -3.0f; // dB, processed path only
    static constexpr float bypassDefault     = 0.0f;   // 0 = off (processing on)

    // NAE Gains (dB, referenced to upstream behavior)
    static constexpr float naeFrontGainDefault    = 0.0f;  // dB
    static constexpr float naeAmbienceGainDefault = 0.0f;  // dB
    static constexpr float naeWindowLengthDefault = 5.0f; // blocks

    // Conservative conventional-stereo starting point. Azimuth is the
    // half-angle of a standard 60-degree speaker triangle; ITD and ILD are
    // population-informed values derived from upstream NatAmbio guidance.
    static constexpr float xtcAzimuthDefault  = 30.0f;  // degrees
    static constexpr float xtcItdDefault      = 260.0f; // microseconds
    static constexpr float xtcIldDefault      = 14.0f;  // dB attenuation
    static constexpr float xtcIldAlphaDefault = 1.8f;   // (unitless)
    static constexpr float xtcIldSlopeStartDefault = 200.0f; // Hz, upstream FLIM
    static constexpr int xtcAlgorithmDefault = 1; // corrected upstream 6723da8

    // ============ Parameter Ranges ============
    // Global
    static constexpr float outputTrimMin  = -12.0f;
    static constexpr float outputTrimMax  = 6.0f;
    static constexpr float outputTrimStep = 0.5f;

    static constexpr float bypassMin  = 0.0f;
    static constexpr float bypassMax  = 1.0f;
    static constexpr float bypassStep = 1.0f;

    // NAE Gains
    static constexpr float naeFrontGainMin  = -6.0f;
    static constexpr float naeFrontGainMax  = 6.0f;
    static constexpr float naeFrontGainStep = 0.5f;

    static constexpr float naeAmbienceGainMin  = -6.0f;
    static constexpr float naeAmbienceGainMax  = 6.0f;
    static constexpr float naeAmbienceGainStep = 0.5f;

    static constexpr float naeWindowLengthMin  = 1.0f;
    static constexpr float naeWindowLengthMax  = 20.0f;
    static constexpr float naeWindowLengthStep = 1.0f;

    // XTC Parameters
    static constexpr float xtcAzimuthMin  = 10.0f;
    static constexpr float xtcAzimuthMax  = 30.0f;
    static constexpr float xtcAzimuthStep = 1.0f;

    static constexpr float xtcItdMin  = 80.0f;
    static constexpr float xtcItdMax  = 300.0f;
    static constexpr float xtcItdStep = 5.0f;

    static constexpr float xtcIldMin  = 3.0f;
    static constexpr float xtcIldMax  = 20.0f;
    static constexpr float xtcIldStep = 0.5f;

    static constexpr float xtcIldAlphaMin  = 1.0f;
    static constexpr float xtcIldAlphaMax  = 2.5f;
    static constexpr float xtcIldAlphaStep = 0.1f;
    static constexpr float xtcIldSlopeStartMin = 60.0f;
    static constexpr float xtcIldSlopeStartMax = 500.0f;
    static constexpr float xtcIldSlopeStartStep = 10.0f;


    /**
     * @brief Create JUCE APVTS parameter layout.
     */
    static juce::AudioProcessorValueTreeState::ParameterLayout getParamLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout params;

        // Global parameters
        params.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ outputTrimID, 1 },
            "Output Trim",
            juce::NormalisableRange<float>(outputTrimMin, outputTrimMax, outputTrimStep),
            outputTrimDefault));

        params.add(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{ bypassID, 1 },
            "Bypass",
            bypassDefault > 0.5f));

        // NAE parameters
        params.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ naeFrontGainID, 1 },
            "NAE Front Gain",
            juce::NormalisableRange<float>(naeFrontGainMin, naeFrontGainMax, naeFrontGainStep),
            naeFrontGainDefault));

        params.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ naeAmbienceGainID, 1 },
            "NAE Ambience Gain",
            juce::NormalisableRange<float>(naeAmbienceGainMin, naeAmbienceGainMax, naeAmbienceGainStep),
            naeAmbienceGainDefault));

        params.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ naeWindowLengthID, 1 },
            "NAE Window Blocks",
            juce::NormalisableRange<float>(naeWindowLengthMin, naeWindowLengthMax, naeWindowLengthStep),
            naeWindowLengthDefault));

        // XTC parameters
        params.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ xtcAzimuthID, 1 },
            "XTC Azimuth (deg)",
            juce::NormalisableRange<float>(xtcAzimuthMin, xtcAzimuthMax, xtcAzimuthStep),
            xtcAzimuthDefault));

        params.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ xtcItdID, 1 },
            "XTC ITD (µs)",
            juce::NormalisableRange<float>(xtcItdMin, xtcItdMax, xtcItdStep),
            xtcItdDefault));

        params.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ xtcIldID, 1 },
            "XTC ILD (dB)",
            juce::NormalisableRange<float>(xtcIldMin, xtcIldMax, xtcIldStep),
            xtcIldDefault));

        params.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ xtcIldAlphaID, 1 },
            "XTC ILD Alpha",
            juce::NormalisableRange<float>(xtcIldAlphaMin, xtcIldAlphaMax, xtcIldAlphaStep),
            xtcIldAlphaDefault));

        params.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ xtcIldSlopeStartID, 1 },
            "XTC Bass Rolloff (Hz)",
            juce::NormalisableRange<float>(xtcIldSlopeStartMin,
                                            xtcIldSlopeStartMax,
                                            xtcIldSlopeStartStep),
            xtcIldSlopeStartDefault));

        params.add(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ xtcAlgorithmID, 1 },
            "XTC Algorithm",
            juce::StringArray{ "Legacy (33b1c86)", "Corrected (6723da8)" },
            xtcAlgorithmDefault));

        return params;
    }
};

#endif // PARAMETERS_H
