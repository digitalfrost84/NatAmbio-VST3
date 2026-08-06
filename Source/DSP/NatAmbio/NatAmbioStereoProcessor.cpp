#include "NatAmbioStereoProcessor.h"

#include <utility>

NatAmbioStereoProcessor::NatAmbioStereoProcessor(int sampleRate, int blockSize)
    : core(sampleRate, blockSize)
{
}

void NatAmbioStereoProcessor::prepare(int sampleRate, int blockSize)
{
    core.prepare(sampleRate, blockSize);
}

void NatAmbioStereoProcessor::configureXtc(const XtcStereoConfig& config)
{
    core.configureXtc(config);
}

void NatAmbioStereoProcessor::setXtcProcessor(std::unique_ptr<XtcProcessor> processor)
{
    core.setXtcProcessor(std::move(processor));
}

void NatAmbioStereoProcessor::processWithNaeTap(
    juce::AudioBuffer<float>& buffer,
    juce::AudioBuffer<float>& naeTap,
    const NatAmbioStereoConfig& config)
{
    if (buffer.getNumChannels() < 2 || buffer.getNumSamples() == 0
        || naeTap.getNumChannels() < 2 || naeTap.getNumSamples() < buffer.getNumSamples())
        return;

    core.processWithNaeTap(buffer.getReadPointer(0),
                           buffer.getReadPointer(1),
                           buffer.getWritePointer(0),
                           buffer.getWritePointer(1),
                           naeTap.getWritePointer(0),
                           naeTap.getWritePointer(1),
                           buffer.getNumSamples(),
                           config);
}

void NatAmbioStereoProcessor::reset()
{
    core.reset();
}

int NatAmbioStereoProcessor::getLatencySamples(const NatAmbioStereoConfig& config) const
{
    return core.getLatencySamples(config);
}

NaeProcessor::PcaAnalysis NatAmbioStereoProcessor::getNaePcaAnalysis() const noexcept
{
    return core.getNaePcaAnalysis();
}
