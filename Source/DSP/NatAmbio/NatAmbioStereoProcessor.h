/*
 * NatAmbio Stereo Processor
 *
 * Thin JUCE adapter around the shared JUCE-free NatAmbioCoreProcessor.
 */

#ifndef NATAMBIO_STEREO_PROCESSOR_H
#define NATAMBIO_STEREO_PROCESSOR_H

#include "NatAmbioCoreProcessor.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <memory>

class NatAmbioStereoProcessor {
public:
    NatAmbioStereoProcessor(int sampleRate, int blockSize);

    void prepare(int sampleRate, int blockSize);
    void configureXtc(const XtcStereoConfig& config);
    void setXtcProcessor(std::unique_ptr<XtcProcessor> processor);
    void reclaimRetiredXtcOwner() noexcept { core.reclaimRetiredXtcOwner(); }

    void processWithNaeTap(juce::AudioBuffer<float>& buffer,
                           juce::AudioBuffer<float>& naeTap,
                           const NatAmbioStereoConfig& config);

    void reset();

    int getLatencySamples(const NatAmbioStereoConfig& config) const;
    NaeProcessor::PcaAnalysis getNaePcaAnalysis() const noexcept;

#if NATAMBIO_VERIFICATION_BUILD
    void setCapture(StageCapture* target) noexcept { core.setCapture(target); }
#endif

private:
    NatAmbioCoreProcessor core;
};

#endif
