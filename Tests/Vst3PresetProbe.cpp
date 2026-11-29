#include <juce_audio_utils/juce_audio_utils.h>
#include "Vst3HostTestUtils.h"

#include <iostream>

#ifndef NATAMBIO_EXPECTED_VERSION
 #define NATAMBIO_EXPECTED_VERSION "2026.11.29"
#endif

#ifndef NATAMBIO_EXPECTED_NAME
 #define NATAMBIO_EXPECTED_NAME "NatAmbio"
#endif

namespace {

int fail(const juce::String& message)
{
    std::cerr << message << "\n";
    return 1;
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc < 2)
        return fail("usage: Vst3PresetProbe <path-to-vst3>");

    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    juce::File pluginFile(juce::String::fromUTF8(argv[1]));
    if (!pluginFile.existsAsFile() && !pluginFile.isDirectory())
        return fail("plugin path does not exist: " + pluginFile.getFullPathName());

    juce::AudioPluginFormatManager formatManager;
    formatManager.addFormat(std::make_unique<juce::VST3PluginFormat>());

    juce::OwnedArray<juce::PluginDescription> descriptions;
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* format = formatManager.getFormat(i);
        if (format == nullptr || !format->getName().containsIgnoreCase("VST3"))
            continue;

        format->findAllTypesForFile(descriptions, pluginFile.getFullPathName());
    }

    if (descriptions.isEmpty()) {
        natambio::test::printVst3DiscoveryDiagnostics(pluginFile, formatManager);
        return fail("no VST3 plugin descriptions found for: " + pluginFile.getFullPathName());
    }

    const auto& description = *descriptions.getFirst();
    if (description.name != NATAMBIO_EXPECTED_NAME
        || description.manufacturerName != "digitalfrost"
        || description.version != NATAMBIO_EXPECTED_VERSION)
        return fail("unexpected public VST3 identity: name=" + description.name
                    + ", vendor=" + description.manufacturerName
                    + ", version=" + description.version);

    const auto bundle = natambio::test::findVst3Bundle(pluginFile);
    const auto moduleInfoFile = bundle.getChildFile("Contents")
                                      .getChildFile("Resources")
                                      .getChildFile("moduleinfo.json");
    if (!moduleInfoFile.existsAsFile())
        return fail("VST3 moduleinfo.json is missing");

    const auto moduleInfo = moduleInfoFile.loadFileAsString();
    if (!moduleInfo.contains("\"Name\": \"" NATAMBIO_EXPECTED_NAME "\"")
        || moduleInfo.contains("\"Name\": \"NatAmbio VST3\"")
        || !moduleInfo.contains("\"Vendor\": \"digitalfrost\"")
        || !moduleInfo.contains("\"Version\": \"" NATAMBIO_EXPECTED_VERSION "\"")
        || !moduleInfo.contains("ABCDEF019182FAEB4E616D624E615833")
        || !moduleInfo.contains("ABCDEF011234ABCD4E616D624E615833")
        || moduleInfo.containsIgnoreCase("Radar 2")
        || moduleInfo.containsIgnoreCase("NatAmbioRadar2"))
        return fail("moduleinfo.json does not describe the stable NatAmbio public identity");

    juce::String error;
    auto instance = formatManager.createPluginInstance(description, 48000.0, 512, error);
    if (instance == nullptr)
        return fail("failed to create plugin instance: " + error);
    if (instance->getName() != NATAMBIO_EXPECTED_NAME)
        return fail("instantiated VST3 name is not " NATAMBIO_EXPECTED_NAME);

    std::cout << "name=" << instance->getName() << "\n";
    instance->prepareToPlay(48000.0, 512);
    std::cout << "latencyBeforeMessagePump=" << instance->getLatencySamples() << "\n";

    // The default five-block NAE history plus the deterministic adapter block
    // must be advertised to a general-purpose VST3 host for PDC.
    // Five NAE window blocks plus the 64-sample (1.33 ms at 48 kHz) model
    // delay of the default fractional-ITD XTC design.
    constexpr int expectedLatencySamples = 5 * 512 + 64;
    if (!natambio::test::pumpMessageLoopUntil(
            [&instance] { return instance->getLatencySamples() == expectedLatencySamples; },
            natambio::test::messagePumpTimeout,
            "contract-probe VST3 latency",
            error)) {
        return fail(error + "; observed latency="
                    + juce::String(instance->getLatencySamples()));
    }
    std::cout << "latencySamples=" << instance->getLatencySamples() << "\n";
    std::cout << "numPrograms=" << instance->getNumPrograms() << "\n";
    std::cout << "currentProgram=" << instance->getCurrentProgram() << "\n";
    std::cout << "programName0=" << instance->getProgramName(0) << "\n";

    if (instance->getLatencySamples() != expectedLatencySamples)
        return fail("expected host-reported latency of "
                    + juce::String(expectedLatencySamples) + " samples");

    // JUCE's VST3 hosting adapter may expose a single plugin program as zero
    // host programs because there is no program-change parameter. Both forms
    // represent the same single state-managed default.
    if (instance->getNumPrograms() > 1 || instance->getCurrentProgram() != 0)
        return fail("unexpected VST3 program topology");
    if (instance->getNumPrograms() == 1 && instance->getProgramName(0) != "Default")
        return fail("expected the single program to be named Default");

    int bypassParameters = 0;
    for (auto* parameter : instance->getParameters()) {
        if (parameter != nullptr && parameter->getName(128).equalsIgnoreCase("Bypass"))
            ++bypassParameters;
    }
    std::cout << "bypassParameters=" << bypassParameters << "\n";
    if (bypassParameters != 1)
        return fail("expected exactly one host-visible bypass parameter");
    if (instance->getBypassParameter() == nullptr)
        return fail("expected the VST3 bypass parameter to be designated");

    if (instance->getTailLengthSeconds() <= 0.0)
        return fail("expected a finite non-zero DSP tail");

    juce::MemoryBlock state;
    instance->getStateInformation(state);
    std::cout << "stateBytes=" << static_cast<unsigned long long>(state.getSize()) << "\n";
    if (state.isEmpty())
        return fail("expected non-empty APVTS state chunk");

    instance->setStateInformation(nullptr, 0);

    juce::MemoryBlock defaultedState;
    instance->getStateInformation(defaultedState);
    std::cout << "defaultedStateBytes=" << static_cast<unsigned long long>(defaultedState.getSize()) << "\n";
    if (defaultedState.isEmpty())
        return fail("expected non-empty APVTS state chunk after empty-state default reset");

    std::cout << "PASS: VST3 preset/program probe\n";
    instance->releaseResources();
    return 0;
}
