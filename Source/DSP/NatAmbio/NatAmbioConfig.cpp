/*
 * NatAmbio Configuration Implementation (Upstream-Aligned)
 * 
 * Maps JUCE APVTS parameters to NatAmbio DSP configuration.
 */

#include "NatAmbioConfig.h"
#include "../../Parameters.h"
#include <algorithm>
#include <cmath>

NatAmbioConfig NatAmbioConfig::fromAPVTS(
    const juce::AudioProcessorValueTreeState& apvts,
    double sampleRate,
    int blockSize)
{
    NatAmbioConfig cfg;
    cfg.updateFromAPVTS(apvts, sampleRate, blockSize);
    return cfg;
}

void NatAmbioConfig::updateFromAPVTS(
    const juce::AudioProcessorValueTreeState& apvts,
    double sampleRate,
    int blockSize)
{
    // Read NAE parameters
    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::naeFrontGainID)) {
        // NaeProcessor converts dB to linear at the audio algorithm boundary.
        config.nae.gain_main = parameter->load();
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::naeAmbienceGainID)) {
        config.nae.gain_amb = parameter->load();
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::naeWindowLengthID)) {
        const auto boundedBlocks = std::clamp(parameter->load(),
                                              PluginParameters::naeWindowLengthMin,
                                              PluginParameters::naeWindowLengthMax);
        const int blocks = static_cast<int>(std::lround(boundedBlocks));
        config.nae.steps_length = blocks * std::max(1, blockSize);
    }

    // Read XTC parameters
    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcAzimuthID)) {
        config.xtc.azimuth_deg = static_cast<int>(parameter->load());
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcItdID)) {
        config.xtc.itd_us = static_cast<int>(parameter->load());
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcIldID)) {
        config.xtc.ild_db = parameter->load();
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcIldAlphaID)) {
        config.xtc.ild_alpha = parameter->load();
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcIldSlopeStartID)) {
        config.xtc.ild_slope_start_hz = std::clamp(
            parameter->load(),
            PluginParameters::xtcIldSlopeStartMin,
            PluginParameters::xtcIldSlopeStartMax);
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcAlgorithmID)) {
        const int algorithm = std::clamp(
            static_cast<int>(std::lround(parameter->load())), 0, 1);
        config.xtc.algorithm = static_cast<XtcAlgorithm>(algorithm);
    }
    
    // NAE is always active (no separate enable flag)
    config.nae_enabled = true;
    
    // XTC is always active (no separate enable flag)
    config.xtc_enabled = true;
    // Choose filter length based on sample rate to keep roughly constant time
    // duration. This respects the reference NAE/XTC behavior while providing
    // better consistency (and quality) at 88.2/96 kHz etc. than a fixed sample count.
    config.xtc.filter_len = NatAmbioConstants::recommendedXtcFilterLen(static_cast<int>(sampleRate));
    config.xtc.amount = 1.0f;  // Full blend (not exposed as separate parameter)
}
