#include "PluginProcessor.h"
#include "Telemetry/PcaPresentationTiming.h"

#include <cmath>
#include <iostream>

namespace {

int fail(const char* message)
{
    std::cerr << message << "\n";
    return 1;
}

class NonParameterStateListener final : public juce::AudioProcessorListener
{
public:
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}

    void audioProcessorChanged(
        juce::AudioProcessor*, const ChangeDetails& details) override
    {
        stateWasMarkedDirty |= details.nonParameterStateChanged;
        latencyWasChanged |= details.latencyChanged;
    }

    bool stateWasMarkedDirty = false;
    bool latencyWasChanged = false;
};

} // namespace

int main()
{
    PluginProcessor processor;
    processor.setRateAndBufferSizeDetails(48000.0, 512);
    processor.prepareToPlay(48000.0, 512);

    if (processor.getNumPrograms() != 1 || processor.getProgramName(0) != "Default")
        return fail("processor must expose one stable Default program");
    if (processor.getBypassParameter() != processor.getAPVTS().getParameter(PluginParameters::bypassID))
        return fail("APVTS bypass must be the designated host bypass");
    if (processor.getTailLengthSeconds() <= 0.0)
        return fail("processor must report a finite non-zero tail");
    if (processor.getRadarResponseMs() != PluginState::radarResponseDefaultMs)
        return fail("Radar response must start at its documented default");

    NonParameterStateListener stateListener;
    processor.addListener(&stateListener);
    processor.setRadarResponseMs(120.0f);
    processor.removeListener(&stateListener);
    if (processor.getRadarResponseMs() != 120.0f || !stateListener.stateWasMarkedDirty)
        return fail("Radar response changes must update UI state and mark it dirty");

    juce::MemoryBlock state;
    processor.getStateInformation(state);

    // A VST3 host may restore component state before setupProcessing(). JUCE
    // still exposes its placeholder block size at that point, so latency must
    // wait until the host supplies the real processing setup.
    PluginProcessor inactiveStateLoadedProcessor;
    NonParameterStateListener inactiveStateListener;
    inactiveStateLoadedProcessor.addListener(&inactiveStateListener);
    inactiveStateLoadedProcessor.setStateInformation(state.getData(),
                                                      static_cast<int>(state.getSize()));
    inactiveStateLoadedProcessor.removeListener(&inactiveStateListener);
    if (inactiveStateLoadedProcessor.getLatencySamples() != 0
        || inactiveStateListener.latencyWasChanged)
        return fail("state restore before processing setup must not publish guessed latency");
    inactiveStateLoadedProcessor.setRateAndBufferSizeDetails(48000.0, 512);
    inactiveStateLoadedProcessor.prepareToPlay(48000.0, 512);
    // NAE window plus the 64-sample model delay of the default XTC design.
    if (inactiveStateLoadedProcessor.getLatencySamples() != 5 * 512 + 64)
        return fail("state-loaded processor must publish exact latency during activation");
    inactiveStateLoadedProcessor.releaseResources();

    auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    if (xml == nullptr || xml->getIntAttribute(PluginState::schemaVersionProperty, 0) != PluginState::schemaVersion)
        return fail("saved state must carry the current schema version");
    if (xml->getDoubleAttribute(PluginState::radarResponseMsProperty, -1.0) != 120.0)
        return fail("saved state must carry the Radar response time");

    xml->removeAttribute(PluginState::schemaVersionProperty);
    juce::MemoryBlock unstampedState;
    juce::AudioProcessor::copyXmlToBinary(*xml, unstampedState);
    processor.setRadarResponseMs(PluginState::radarResponseDefaultMs);
    processor.setStateInformation(unstampedState.getData(), static_cast<int>(unstampedState.getSize()));
    if (processor.getRadarResponseMs() != 120.0f)
        return fail("Radar response must survive a state round trip");

    juce::MemoryBlock migratedState;
    processor.getStateInformation(migratedState);
    auto migratedXml = juce::AudioProcessor::getXmlFromBinary(
        migratedState.getData(), static_cast<int>(migratedState.getSize()));
    if (migratedXml == nullptr
        || migratedXml->getIntAttribute(PluginState::schemaVersionProperty, 0) != PluginState::schemaVersion)
        return fail("an unstamped state must migrate to the current schema");
    if (migratedXml->getDoubleAttribute(PluginState::radarResponseMsProperty, -1.0) != 120.0)
        return fail("state migration must preserve the Radar response time");

    // An incomplete state must not inherit unrelated active values for
    // parameters that are absent from its APVTS child list.
    migratedXml->removeAttribute(PluginState::radarResponseMsProperty);
    if (auto* child = migratedXml->getChildByAttribute("id", PluginParameters::xtcIldSlopeStartID))
        migratedXml->removeChildElement(child, true);
    if (auto* child = migratedXml->getChildByAttribute("id", PluginParameters::xtcAlgorithmID))
        migratedXml->removeChildElement(child, true);
    juce::MemoryBlock incompleteState;
    juce::AudioProcessor::copyXmlToBinary(*migratedXml, incompleteState);

    auto* slopeStart = processor.getAPVTS().getParameter(
        PluginParameters::xtcIldSlopeStartID);
    auto* algorithm = processor.getAPVTS().getParameter(
        PluginParameters::xtcAlgorithmID);
    if (slopeStart == nullptr || algorithm == nullptr)
        return fail("appended XTC parameters must exist");
    slopeStart->setValueNotifyingHost(slopeStart->convertTo0to1(500.0f));
    algorithm->setValueNotifyingHost(0.0f);

    processor.setStateInformation(incompleteState.getData(),
                                  static_cast<int>(incompleteState.getSize()));
    if (processor.getRadarResponseMs() != PluginState::radarResponseDefaultMs)
        return fail("states without Radar response metadata must use the default");
    if (std::abs(slopeStart->convertFrom0to1(slopeStart->getValue())
                 - PluginParameters::xtcIldSlopeStartDefault) > 0.01f
        || std::lround(algorithm->convertFrom0to1(algorithm->getValue()))
               != PluginParameters::xtcAlgorithmDefault)
        return fail("missing XTC parameters must initialise to their defaults");

    auto* bypass = processor.getBypassParameter();
    bypass->setValueNotifyingHost(1.0f);

    juce::AudioBuffer<float> oversized(2, 2048);
    for (int sample = 0; sample < oversized.getNumSamples(); ++sample) {
        const float value = 0.1f * std::sin(static_cast<float>(sample) * 0.013f);
        oversized.setSample(0, sample, value);
        oversized.setSample(1, sample, value);
    }
    juce::MidiBuffer midi;
    processor.processBlock(oversized, midi);
    for (int channel = 0; channel < oversized.getNumChannels(); ++channel) {
        const auto* data = oversized.getReadPointer(channel);
        for (int sample = 0; sample < oversized.getNumSamples(); ++sample) {
            if (!std::isfinite(data[sample]))
                return fail("oversized callback produced non-finite output");
        }
    }

    const auto live = processor.getRealtimeVisualization();
    const auto boundedAmplitude = [] (float value) {
        return std::isfinite(value) && value >= 0.0f
            && value <= RealtimePeakLatch::maximumMeterPeak();
    };
    if (!live.valid || live.renderedSampleCount < 2048
        || !boundedAmplitude(live.rmsLeft) || !boundedAmplitude(live.rmsRight)
        || !boundedAmplitude(live.peakLeft) || !boundedAmplitude(live.peakRight)
        || !std::isfinite(live.correlation)
        || live.correlation < -1.0f || live.correlation > 1.0f)
        return fail("live stereo telemetry was not finite and bounded");

    const auto pca = processor.getRealtimePcaVisualization();
    const float principalNorm = std::hypot(pca.principalMid, pca.principalSide);
    if (!pca.valid || !pca.active || pca.generation == 0 || pca.windowSamples <= 1
        || pca.analysisSampleCount == 0
        || pca.presentationSampleCount
            != natambio::telemetry::pcaPresentationSample(
                pca.analysisSampleCount, processor.getLatencySamples(), pca.windowSamples)
        || !std::isfinite(pca.covMidMid) || pca.covMidMid < 0.0f
        || !std::isfinite(pca.covMidSide)
        || !std::isfinite(pca.covSideSide) || pca.covSideSide < 0.0f
        || !std::isfinite(pca.eigenvaluePrimary)
        || !std::isfinite(pca.eigenvalueSecondary)
        || pca.eigenvaluePrimary < pca.eigenvalueSecondary
        || pca.eigenvalueSecondary < 0.0f
        || !std::isfinite(principalNorm) || principalNorm < 0.99f || principalNorm > 1.01f)
        return fail("NAE/PCA telemetry was not finite and self-consistent");

    processor.releaseResources();
    std::cout << "PASS: processor contracts, live/PCA telemetry, state migration, and oversized callback\n";
    return 0;
}
