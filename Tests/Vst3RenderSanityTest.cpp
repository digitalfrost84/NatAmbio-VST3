#include "DSP/NatAmbio/NatAmbioCoreProcessor.h"
#include "Vst3HostTestUtils.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

namespace {

constexpr int kSampleRate = 48000;
constexpr int kBlockSize = 512;
constexpr int kSeconds = 3;
constexpr int kFrames = kSampleRate * kSeconds;
// Five NAE window blocks plus the model delay of the default fractional-ITD
// XTC design (64 samples at 48 kHz).
constexpr int kExpectedLatency = 5 * kBlockSize + 64;
constexpr double kRenderPeakLimit = 1.5;
constexpr double kBypassStressPeakLimit = 4.0;
constexpr double kPi = 3.14159265358979323846;

struct RenderedAudio {
    std::vector<float> left;
    std::vector<float> right;
};

int fail(const juce::String& message)
{
    std::cerr << message << "\n";
    return 1;
}

void makeMusicLikeInput(std::vector<float>& left, std::vector<float>& right)
{
    left.assign(kFrames, 0.0f);
    right.assign(kFrames, 0.0f);

    for (int i = 0; i < kFrames; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(kSampleRate);
        const double envelope = 0.45 + 0.55 * std::sin(2.0 * kPi * 0.73 * t) * std::sin(2.0 * kPi * 0.73 * t);
        const double center = envelope * (0.10 * std::sin(2.0 * kPi * 147.0 * t)
            + 0.06 * std::sin(2.0 * kPi * 523.0 * t + 0.11)
            + 0.035 * std::sin(2.0 * kPi * 1601.0 * t + 0.31));
        const double side = envelope * (0.08 * std::sin(2.0 * kPi * 211.0 * t + 0.41)
            + 0.045 * std::sin(2.0 * kPi * 997.0 * t + 0.73)
            + 0.020 * std::sin(2.0 * kPi * 3011.0 * t + 1.37));

        left[static_cast<size_t>(i)] = static_cast<float>(center + side);
        right[static_cast<size_t>(i)] = static_cast<float>(center - 0.82 * side);
    }
}

NatAmbioStereoConfig defaultConfig()
{
    NatAmbioStereoConfig config;
    config.nae_enabled = true;
    config.xtc_enabled = true;
    config.nae.gain_main = 0.0;
    config.nae.gain_amb = 0.0;
    config.nae.steps_length = 5 * kBlockSize;
    config.xtc.azimuth_deg = 30;
    config.xtc.itd_us = 260;
    config.xtc.ild_db = 14.0;
    config.xtc.ild_alpha = 1.8;
    config.xtc.ild_slope_start_hz = 200.0;
    config.xtc.algorithm = XtcAlgorithm::Fractional;
    config.xtc.filter_len = NatAmbioConstants::recommendedXtcFilterLen(kSampleRate);
    config.xtc.amount = 1.0f;
    return config;
}

double rms(const RenderedAudio& audio)
{
    double sum = 0.0;
    for (size_t i = 0; i < audio.left.size(); ++i)
        sum += static_cast<double>(audio.left[i]) * audio.left[i]
            + static_cast<double>(audio.right[i]) * audio.right[i];
    return std::sqrt(sum / static_cast<double>(2 * audio.left.size()));
}

double peak(const RenderedAudio& audio)
{
    double out = 0.0;
    for (size_t i = 0; i < audio.left.size(); ++i) {
        out = std::max(out, std::abs(static_cast<double>(audio.left[i])));
        out = std::max(out, std::abs(static_cast<double>(audio.right[i])));
    }
    return out;
}

template <typename SampleType>
bool blockIsFiniteAndBounded(const juce::AudioBuffer<SampleType>& buffer,
                             int numSamples,
                             double peakLimit,
                             double& peakOut)
{
    peakOut = 0.0;
    const int channels = std::min(2, buffer.getNumChannels());
    for (int channel = 0; channel < channels; ++channel) {
        const auto* samples = buffer.getReadPointer(channel);
        for (int sample = 0; sample < numSamples; ++sample) {
            const double value = static_cast<double>(samples[sample]);
            if (!std::isfinite(value))
                return false;

            const double absValue = std::abs(value);
            peakOut = std::max(peakOut, absValue);
            if (absValue > peakLimit)
                return false;
        }
    }

    return true;
}

juce::AudioProcessorParameter* findParameterByName(juce::AudioPluginInstance& instance,
                                                   const juce::String& name)
{
    for (auto* parameter : instance.getParameters()) {
        if (parameter == nullptr)
            continue;

        const auto parameterName = parameter->getName(128);
        if (parameterName.equalsIgnoreCase(name) || parameterName.containsIgnoreCase(name))
            return parameter;
    }

    return nullptr;
}

bool setParameterByName(juce::AudioPluginInstance& instance,
                        const juce::String& name,
                        float normalisedValue)
{
    auto* parameter = findParameterByName(instance, name);
    if (parameter == nullptr) {
        std::cerr << "missing VST3 parameter: " << name << "\n";
        return false;
    }

    parameter->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, normalisedValue));
    return true;
}

double normalizedErrorAfterLatency(const RenderedAudio& expected,
                                   const RenderedAudio& actual,
                                   int latency)
{
    double error = 0.0;
    double reference = 0.0;
    int count = 0;
    for (int i = latency; i < kFrames; ++i) {
        const auto index = static_cast<size_t>(i);
        const double dl = static_cast<double>(expected.left[index]) - actual.left[index];
        const double dr = static_cast<double>(expected.right[index]) - actual.right[index];
        error += dl * dl + dr * dr;
        reference += static_cast<double>(expected.left[index]) * expected.left[index]
            + static_cast<double>(expected.right[index]) * expected.right[index];
        ++count;
    }

    if (count == 0 || reference <= 0.0)
        return 1.0;

    return std::sqrt(error / reference);
}

RenderedAudio renderCoreReference(const std::vector<float>& inputLeft,
                                  const std::vector<float>& inputRight)
{
    RenderedAudio rendered;
    rendered.left.assign(kFrames, 0.0f);
    rendered.right.assign(kFrames, 0.0f);

    const auto config = defaultConfig();
    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    constexpr int kPattern[] = { 448, 192, 511, 96, 320, 256, 384 };
    int patternIndex = 0;
    for (int offset = 0; offset < kFrames;) {
        const int requested = kPattern[patternIndex++ % (sizeof(kPattern) / sizeof(kPattern[0]))];
        const int samplesThisBlock = std::min(requested, kFrames - offset);
        processor.process(inputLeft.data() + offset,
                          inputRight.data() + offset,
                          rendered.left.data() + offset,
                          rendered.right.data() + offset,
                          samplesThisBlock,
                          config);
        offset += samplesThisBlock;
    }

    const float trim = static_cast<float>(std::pow(10.0, -3.0 / 20.0));
    for (int i = 0; i < kFrames; ++i) {
        rendered.left[static_cast<size_t>(i)] *= trim;
        rendered.right[static_cast<size_t>(i)] *= trim;
    }

    return rendered;
}

RenderedAudio renderPlugin(juce::AudioPluginInstance& instance,
                           const std::vector<float>& inputLeft,
                           const std::vector<float>& inputRight)
{
    RenderedAudio rendered;
    rendered.left.assign(kFrames, 0.0f);
    rendered.right.assign(kFrames, 0.0f);

    constexpr int kPattern[] = { 448, 192, 511, 96, 320, 256, 384 };
    int patternIndex = 0;
    for (int offset = 0; offset < kFrames;) {
        const int requested = kPattern[patternIndex++ % (sizeof(kPattern) / sizeof(kPattern[0]))];
        const int samplesThisBlock = std::min(requested, kFrames - offset);

        juce::AudioBuffer<float> buffer(2, samplesThisBlock);
        buffer.copyFrom(0, 0, inputLeft.data() + offset, samplesThisBlock);
        buffer.copyFrom(1, 0, inputRight.data() + offset, samplesThisBlock);

        juce::MidiBuffer midi;
        instance.processBlock(buffer, midi);

        std::copy(buffer.getReadPointer(0),
                  buffer.getReadPointer(0) + samplesThisBlock,
                  rendered.left.data() + offset);
        std::copy(buffer.getReadPointer(1),
                  buffer.getReadPointer(1) + samplesThisBlock,
                  rendered.right.data() + offset);
        offset += samplesThisBlock;
    }

    return rendered;
}

bool runBypassStress(juce::AudioPluginInstance& instance,
                     const std::vector<float>& inputLeft,
                     const std::vector<float>& inputRight)
{
    if (!setParameterByName(instance, "Bypass", 0.0f))
        return false;

    constexpr int kPattern[] = { 395, 128, 511, 64, 395, 192, 256, 31, 512, 87 };
    int patternIndex = 0;
    int blockIndex = 0;
    double maxPeak = 0.0;

    for (int offset = 0; offset < kFrames;) {
        if (blockIndex % 5 == 0) {
            const bool bypassed = ((blockIndex / 5) % 2) != 0;
            if (!setParameterByName(instance, "Bypass", bypassed ? 1.0f : 0.0f))
                return false;
        }

        const int requested = kPattern[patternIndex++ % (sizeof(kPattern) / sizeof(kPattern[0]))];
        const int samplesThisBlock = std::min(requested, kFrames - offset);

        juce::AudioBuffer<float> buffer(2, samplesThisBlock);
        buffer.copyFrom(0, 0, inputLeft.data() + offset, samplesThisBlock);
        buffer.copyFrom(1, 0, inputRight.data() + offset, samplesThisBlock);

        juce::MidiBuffer midi;
        instance.processBlock(buffer, midi);

        double blockPeak = 0.0;
        if (!blockIsFiniteAndBounded(buffer, samplesThisBlock, kBypassStressPeakLimit, blockPeak)) {
            std::cerr << "bypass stress produced non-finite or excessive output"
                      << " at block=" << blockIndex
                      << " offset=" << offset
                      << " samples=" << samplesThisBlock
                      << " peak=" << blockPeak
                      << "\n";
            return false;
        }

        maxPeak = std::max(maxPeak, blockPeak);
        offset += samplesThisBlock;
        ++blockIndex;
    }

    if (!setParameterByName(instance, "Bypass", 0.0f))
        return false;

    std::cout << " bypass_stress_peak=" << maxPeak;
    return true;
}

bool runDoublePrecisionAdvertiseGuard(juce::AudioPluginInstance& instance)
{
    if (instance.supportsDoublePrecisionProcessing()) {
        std::cerr << "VST3 instance must not advertise double-precision processing; "
                  << "the DSP path is float and some hosts route unstably through 64-bit mode\n";
        return false;
    }

    std::cout << " double_precision_advertised=0";
    return true;
}

std::unique_ptr<juce::AudioPluginInstance> createStereoInstance(
    juce::AudioPluginFormatManager& formatManager,
    const juce::PluginDescription& description,
    bool prepare,
    juce::String& error)
{
    auto instance = formatManager.createPluginInstance(description,
                                                       static_cast<double>(kSampleRate),
                                                       kBlockSize,
                                                       error);
    if (instance == nullptr)
        return {};

    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    if (!instance->setBusesLayout(layout)) {
        error = "plugin rejected stereo bus layout";
        return {};
    }

    if (prepare) {
        instance->setRateAndBufferSizeDetails(static_cast<double>(kSampleRate), kBlockSize);
        instance->prepareToPlay(static_cast<double>(kSampleRate), kBlockSize);
        if (!natambio::test::pumpMessageLoopUntil(
                [&instance] { return instance->getLatencySamples() == kExpectedLatency; },
                natambio::test::messagePumpTimeout,
                "prepared VST3 latency",
                error)) {
            instance->releaseResources();
            return {};
        }
    }

    return instance;
}

bool runSeparateControlEditorStateRoundTrip(
    juce::AudioPluginFormatManager& formatManager,
    const juce::PluginDescription& description,
    const juce::MemoryBlock& processingState,
    const std::vector<float>& inputLeft,
    const std::vector<float>& inputRight,
    const RenderedAudio& expectedRender,
    int expectedLatency)
{
    juce::String error;
    auto controlInstance = createStereoInstance(formatManager, description, false, error);
    if (controlInstance == nullptr) {
        std::cerr << "failed to create separate control instance: " << error << "\n";
        return false;
    }

    // Split-instance hosts may use an unprepared VST3 instance for the panel.
    // They restore the processing state, open and close the editor, then save
    // that control instance's state for a newly-created processing instance.
    controlInstance->setStateInformation(processingState.getData(),
                                         static_cast<int>(processingState.getSize()));
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(
            controlInstance->createEditorAndMakeActive());
        if (editor == nullptr) {
            std::cerr << "separate control instance did not create an editor\n";
            return false;
        }
        editor->setVisible(true);
        if (!natambio::test::drainMessageQueue("separate control editor creation", error)) {
            std::cerr << error << "\n";
            return false;
        }
    }
    if (!natambio::test::drainMessageQueue("separate control editor destruction", error)) {
        std::cerr << error << "\n";
        return false;
    }

    juce::MemoryBlock stateAfterEditorClose;
    controlInstance->getStateInformation(stateAfterEditorClose);
    if (stateAfterEditorClose.getSize() == 0) {
        std::cerr << "separate control instance returned empty state after editor close\n";
        return false;
    }
    controlInstance.reset();

    auto processingInstance = createStereoInstance(formatManager, description, false, error);
    if (processingInstance == nullptr) {
        std::cerr << "failed to create processing instance after editor close: " << error << "\n";
        return false;
    }

    // Establish the processing setup while inactive. This is the closest
    // public JUCE-host equivalent of VST3 setupProcessing() before setState().
    processingInstance->setRateAndBufferSizeDetails(static_cast<double>(kSampleRate), kBlockSize);
    processingInstance->prepareToPlay(static_cast<double>(kSampleRate), kBlockSize);
    if (!natambio::test::pumpMessageLoopUntil(
            [&processingInstance, expectedLatency] {
                return processingInstance->getLatencySamples() == expectedLatency;
            },
            natambio::test::messagePumpTimeout,
            "pre-state processing latency",
            error)) {
        std::cerr << error << "\n";
        return false;
    }
    processingInstance->releaseResources();

    // This matches the host's important ordering: restore component state
    // before activation/processing begins.
    processingInstance->setStateInformation(stateAfterEditorClose.getData(),
                                            static_cast<int>(stateAfterEditorClose.getSize()));
    processingInstance->setRateAndBufferSizeDetails(static_cast<double>(kSampleRate), kBlockSize);
    processingInstance->prepareToPlay(static_cast<double>(kSampleRate), kBlockSize);
    if (!natambio::test::pumpMessageLoopUntil(
            [&processingInstance, expectedLatency] {
                return processingInstance->getLatencySamples() == expectedLatency;
            },
            natambio::test::messagePumpTimeout,
            "restored processing latency",
            error)) {
        std::cerr << error << "\n";
        return false;
    }

    const bool latencyMatches = processingInstance->getLatencySamples() == expectedLatency;
    if (!latencyMatches) {
        std::cerr << "editor state round trip disabled processing latency: expected "
                  << expectedLatency << " samples, got "
                  << processingInstance->getLatencySamples() << "\n";
    }

    const auto actualRender = renderPlugin(*processingInstance, inputLeft, inputRight);
    const double errorNorm = normalizedErrorAfterLatency(expectedRender,
                                                         actualRender,
                                                         expectedLatency);
    if (!std::isfinite(errorNorm) || errorNorm > 3.5e-4) {
        std::cerr << "editor state round trip changed or disabled DSP: normalized error="
                  << errorNorm << "\n";
        return false;
    }

    if (!latencyMatches)
        return false;

    std::cout << " editor_state_round_trip_error=" << errorNorm
              << " editor_state_round_trip_latency="
              << processingInstance->getLatencySamples();
    processingInstance->releaseResources();
    return true;
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc < 2)
        return fail("usage: Vst3RenderSanityTest <path-to-vst3>");

    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    juce::File pluginFile(juce::String::fromUTF8(argv[1]));
    if (!pluginFile.existsAsFile() && !pluginFile.isDirectory())
        return fail("plugin path does not exist: " + pluginFile.getFullPathName());

    juce::AudioPluginFormatManager formatManager;
    formatManager.addFormat(std::make_unique<juce::VST3PluginFormat>());

    juce::OwnedArray<juce::PluginDescription> descriptions;
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
        formatManager.getFormat(i)->findAllTypesForFile(descriptions, pluginFile.getFullPathName());

    if (descriptions.isEmpty()) {
        natambio::test::printVst3DiscoveryDiagnostics(pluginFile, formatManager);
        return fail("no VST3 plugin descriptions found for: " + pluginFile.getFullPathName());
    }

    juce::String error;
    auto instance = createStereoInstance(formatManager,
                                         *descriptions.getFirst(),
                                         true,
                                         error);
    if (instance == nullptr)
        return fail("failed to create plugin instance: " + error);

    if (instance->getLatencySamples() != kExpectedLatency)
        return fail("VST3 host latency mismatch: expected " + juce::String(kExpectedLatency)
                    + " samples, got " + juce::String(instance->getLatencySamples()));

    std::vector<float> inputLeft;
    std::vector<float> inputRight;
    makeMusicLikeInput(inputLeft, inputRight);

    const auto reference = renderCoreReference(inputLeft, inputRight);
    const auto plugin = renderPlugin(*instance, inputLeft, inputRight);
    const double errorNorm = normalizedErrorAfterLatency(reference, plugin, kExpectedLatency);
    const double pluginPeak = peak(plugin);

    std::cout << "reference_rms=" << rms(reference)
              << " plugin_rms=" << rms(plugin)
              << " plugin_peak=" << pluginPeak
              << " normalized_error=" << errorNorm
              << " latency_samples=" << instance->getLatencySamples();

    // The plugin and reference use the same sample-rate-derived XTC filter
    // policy and callback pattern. The strict bound allows only the small
    // difference introduced by the VST3 wrapper, state, and parameter adapters.
    if (!std::isfinite(errorNorm) || errorNorm > 3.5e-4)
        return fail("VST3 render sanity failed: plugin output diverged from core reference");

    if (!std::isfinite(pluginPeak) || pluginPeak > kRenderPeakLimit)
        return fail("VST3 render sanity failed: plugin peak exceeded guard limit");

    if (!runBypassStress(*instance, inputLeft, inputRight))
        return fail("VST3 render sanity failed: bypass stress exceeded output guard");

    if (!runDoublePrecisionAdvertiseGuard(*instance))
        return fail("VST3 render sanity failed: double precision advertise guard failed");

    juce::MemoryBlock processingState;
    instance->getStateInformation(processingState);
    if (!runSeparateControlEditorStateRoundTrip(formatManager,
                                                *descriptions.getFirst(),
                                                processingState,
                                                inputLeft,
                                                inputRight,
                                                plugin,
                                                kExpectedLatency))
        return fail("VST3 separate-control editor state round trip failed");

    std::cout << "\n";
    instance->releaseResources();

    return 0;
}
