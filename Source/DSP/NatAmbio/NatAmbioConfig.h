/*
 * NatAmbio Configuration (Upstream-Aligned)
 *
 * Bridges upstream parameter model to JUCE APVTS.
 * 
 * NatAmbio is ONE stereo effect:
 *   Input → NAE (extraction) → XTC (binaural) → Output Trim → Output
 */

#ifndef NATAMBIO_CONFIG_H
#define NATAMBIO_CONFIG_H

#include "NatAmbioConstants.h"
#include <juce_audio_processors/juce_audio_processors.h>

/**
 * @brief Runtime NatAmbio configuration (upstream-aligned).
 * 
 * Bridges APVTS parameters to DSP processor configuration.
 * NAE and XTC are always active (no separate enable toggles).
 */
class NatAmbioConfig {
public:
    NatAmbioConfig() = default;
    
    /**
     * @brief Create configuration from APVTS parameters.
     * @param apvts The AudioProcessorValueTreeState to read parameters from
     * @param sampleRate The current sample rate (for XTC filter generation)
     * @param blockSize The current host block size for upstream-style NAE window blocks
     */
    static NatAmbioConfig fromAPVTS(
        const juce::AudioProcessorValueTreeState& apvts,
        double sampleRate,
        int blockSize = 256);
    
    /**
     * @brief Update configuration from current APVTS values.
     * @param apvts The AudioProcessorValueTreeState to read parameters from
     * @param sampleRate The current sample rate (for XTC filter generation)
     * @param blockSize The current host block size for upstream-style NAE window blocks
     */
    void updateFromAPVTS(
        const juce::AudioProcessorValueTreeState& apvts,
        double sampleRate,
        int blockSize = 256);
    
    /**
     * @brief Get the stereo configuration structure.
     * @return A const reference to the configuration
     */
    const NatAmbioStereoConfig& getConfig() const { return config; }
    
    /**
     * @brief Get mutable access to the configuration.
     * @return A reference to the configuration
     */
    NatAmbioStereoConfig& getMutableConfig() { return config; }
    
private:
    NatAmbioStereoConfig config;
};

#endif  // NATAMBIO_CONFIG_H
