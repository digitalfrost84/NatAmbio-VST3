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

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::naeAmbienceBalanceID)) {
        config.nae.amb_balance_db = std::clamp(parameter->load(),
                                               PluginParameters::naeAmbienceBalanceMin,
                                               PluginParameters::naeAmbienceBalanceMax);
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::naeFrontBalanceID)) {
        config.nae.main_balance_db = std::clamp(parameter->load(),
                                                PluginParameters::naeFrontBalanceMin,
                                                PluginParameters::naeFrontBalanceMax);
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

    // The plug-in always designs on the upstream 1.1.2 fractional-ITD path.
    // The XTC Algorithm parameter is kept so saved states still load, but it
    // no longer selects the design; the earlier designs remain reachable
    // only through XtcStereoConfig directly, for the parity tests.
    config.xtc.algorithm = XtcAlgorithm::Fractional;

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcAsymmetricID)) {
        config.xtc.asymmetric = parameter->load() > 0.5f;
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcIldRightID)) {
        config.xtc.ild_db_right = std::clamp(parameter->load(),
                                             PluginParameters::xtcIldMin,
                                             PluginParameters::xtcIldMax);
    }

    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcItdRightID)) {
        config.xtc.itd_us_right = static_cast<int>(std::lround(
            std::clamp(parameter->load(),
                       PluginParameters::xtcItdMin,
                       PluginParameters::xtcItdMax)));
    }
    
    // Symmetric compare: audition the plain symmetric setup. The stored
    // right-speaker and balance values stay untouched; only the design and
    // the per-block balances are overridden. The symmetric reference is the
    // gentler of the two sides (the larger ILD attenuation, with that side's
    // ITD): in a one-sided reflective room the reflective side runs the
    // weaker cancellation, and that is the value one would choose for a
    // symmetric setup there.
    if (const auto* parameter =
            apvts.getRawParameterValue(PluginParameters::xtcSymmetricCompareID)) {
        if (parameter->load() > 0.5f) {
            if (config.xtc.asymmetric && config.xtc.ild_db_right > config.xtc.ild_db) {
                config.xtc.ild_db = config.xtc.ild_db_right;
                config.xtc.itd_us = config.xtc.itd_us_right;
            }
            config.xtc.asymmetric = false;
            // The balances are centred by the core while these filters
            // play (see XtcStereoConfig::symmetric_compare), not here.
            config.xtc.symmetric_compare = true;
        }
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
