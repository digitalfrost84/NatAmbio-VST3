#include "PluginProcessor.h"
#include "Telemetry/NatAmbioTelemetry.h"
#include "UI/Radar/XtcRadarComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

struct NatAmbioTelemetryTestAccess
{
    static void setPublisherCount(PluginProcessor& processor, unsigned int count)
    {
        processor.sharedRealtimePublishers.store(count, std::memory_order_release);
    }

    static bool editorRemapPending(const PluginProcessor& processor)
    {
        return processor.telemetryEditorRemapPending.load(std::memory_order_acquire);
    }

    static void allowAnonymousDiscovery(PluginProcessor& processor, bool allowed)
    {
        processor.telemetryAnonymousDiscoveryOverride.store(
            allowed, std::memory_order_release);
    }

    static bool anonymousDiscoveryAllowed(const PluginProcessor& processor)
    {
        return processor.canDiscoverAnonymousTelemetryWriter();
    }

};

namespace
{
template <typename ComponentType>
ComponentType* findFirstComponent(juce::Component& component)
{
    if (auto* match = dynamic_cast<ComponentType*>(&component))
        return match;

    for (int child = 0; child < component.getNumChildComponents(); ++child)
        if (auto* match = findFirstComponent<ComponentType>(
                *component.getChildComponent(child)))
            return match;

    return nullptr;
}

int fail(const juce::String& message)
{
    std::cerr << message << '\n';
    return 1;
}

bool validLiveValue(const PluginProcessor::RealtimeVisualization& value)
{
    const auto amplitudeValid = [] (float amplitude) {
        return std::isfinite(amplitude) && amplitude >= 0.0f
            && amplitude <= RealtimePeakLatch::maximumMeterPeak();
    };
    const auto spectrumValid = [] (const auto& bands) {
        return std::all_of(bands.begin(), bands.end(), [] (float band) {
            return std::isfinite(band) && band >= 0.0f && band <= 1.0f;
        });
    };
    return value.valid && value.writerSessionId != 0
        && value.renderedSampleCount > 0
        && amplitudeValid(value.rmsLeft) && amplitudeValid(value.rmsRight)
        && amplitudeValid(value.peakLeft) && amplitudeValid(value.peakRight)
        && std::isfinite(value.correlation)
        && value.correlation >= -1.0f && value.correlation <= 1.0f
        && spectrumValid(value.spectrumMid) && spectrumValid(value.spectrumSide);
}

bool validPcaValue(const PluginProcessor::RealtimePcaVisualization& value)
{
    const float norm = std::hypot(value.principalMid, value.principalSide);
    return value.valid && value.active && value.writerSessionId != 0
        && value.generation > 0 && value.windowSamples > 1
        && value.analysisSampleCount > 0
        && value.presentationSampleCount >= value.analysisSampleCount
        && std::isfinite(value.covMidMid) && value.covMidMid >= 0.0f
        && std::isfinite(value.covMidSide)
        && std::isfinite(value.covSideSide) && value.covSideSide >= 0.0f
        && std::isfinite(value.eigenvaluePrimary)
        && std::isfinite(value.eigenvalueSecondary)
        && value.eigenvaluePrimary >= value.eigenvalueSecondary
        && value.eigenvalueSecondary >= 0.0f
        && std::isfinite(norm) && norm > 0.99f && norm < 1.01f;
}

#if JUCE_WINDOWS
constexpr auto telemetryMappingPrefix = "NatAmbioVst3Telemetry_";

class ReadOnlyMapping final
{
public:
    ReadOnlyMapping(const juce::String& baseName, size_t mappingSize,
                    bool globalOnly = false)
    {
        const juce::String names[] = { "Global\\" + baseName, "Local\\" + baseName };
        const int nameCount = globalOnly ? 1 : 2;
        for (int index = 0; index < nameCount; ++index)
        {
            const auto& name = names[index];
            handle = OpenFileMappingW(FILE_MAP_READ, FALSE, name.toWideCharPointer());
            if (handle == nullptr)
                continue;
            view = MapViewOfFile(handle, FILE_MAP_READ, 0, 0, mappingSize);
            if (view != nullptr)
                break;
            CloseHandle(handle);
            handle = nullptr;
        }
    }

    ~ReadOnlyMapping()
    {
        if (view != nullptr)
            UnmapViewOfFile(view);
        if (handle != nullptr)
            CloseHandle(handle);
    }

    ReadOnlyMapping(const ReadOnlyMapping&) = delete;
    ReadOnlyMapping& operator=(const ReadOnlyMapping&) = delete;

    const void* get() const noexcept { return view; }

private:
    HANDLE handle = nullptr;
    void* view = nullptr;
};

struct WriterLeaseSnapshot final
{
    std::uint32_t ownerProcessId = 0;
    std::uint64_t ownerSessionId = 0;
    std::uint64_t heartbeatMs = 0;
    std::uint32_t ownerGeneration = 0;
    std::uint32_t ownerFlags = 0;

    bool active() const noexcept
    {
        return ownerProcessId != 0 && ownerSessionId != 0 && ownerGeneration != 0;
    }

    bool signalPresent() const noexcept
    {
        return (ownerFlags & natambio::telemetry::writerLeaseSignalPresent) != 0;
    }
};

struct DiagnosticsSnapshot final
{
    std::uint64_t processBlockCount = 0;
    std::int32_t lastBlockSize = 0;
    std::uint64_t writerSessionId = 0;
};

struct LiveSnapshot final
{
    std::uint64_t renderedSampleCount = 0;
    std::uint64_t writerSessionId = 0;
};

bool readWriterLease(const juce::String& instanceId, WriterLeaseSnapshot& result)
{
    const ReadOnlyMapping mapping(juce::String(telemetryMappingPrefix)
                                      + "WriterLeaseV2_" + instanceId,
                                  sizeof(natambio::telemetry::WriterLeaseState));
    const auto* state = static_cast<const natambio::telemetry::WriterLeaseState*>(mapping.get());
    if (state == nullptr)
        return false;

    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const LONG first = state->sequence;
        MemoryBarrier();
        if ((first & 1) != 0)
            continue;
        const auto magic = state->magic;
        const auto abiVersion = state->abiVersion;
        const auto structureSize = state->structureSize;
        WriterLeaseSnapshot copy;
        copy.ownerProcessId = state->ownerProcessId;
        copy.ownerSessionId = static_cast<std::uint64_t>(state->ownerSessionId);
        copy.heartbeatMs = static_cast<std::uint64_t>(state->heartbeatMs);
        copy.ownerGeneration = state->ownerGeneration;
        copy.ownerFlags = state->reserved[0];
        MemoryBarrier();
        const LONG last = state->sequence;
        if (first != last || (last & 1) != 0)
            continue;
        if (magic != natambio::telemetry::kWriterLeaseMagic
            || abiVersion != natambio::telemetry::kWriterLeaseAbiVersion
            || structureSize != sizeof(natambio::telemetry::WriterLeaseState)
            || (copy.ownerFlags & ~natambio::telemetry::kKnownWriterLeaseFlags) != 0)
            return false;
        result = copy;
        return true;
    }
    return false;
}

bool readDiagnostics(const juce::String& instanceId, DiagnosticsSnapshot& result)
{
    const ReadOnlyMapping mapping(juce::String(telemetryMappingPrefix)
                                      + "RealtimeV2_" + instanceId,
                                  sizeof(natambio::telemetry::SharedState));
    const auto* state = static_cast<const natambio::telemetry::SharedState*>(mapping.get());
    if (state == nullptr)
        return false;

    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const LONG first = state->sequence;
        MemoryBarrier();
        if ((first & 1) != 0)
            continue;
        const auto magic = state->magic;
        const auto abiVersion = state->abiVersion;
        const auto structureSize = state->structureSize;
        DiagnosticsSnapshot copy;
        copy.processBlockCount = state->processBlockCount;
        copy.lastBlockSize = state->lastBlockSize;
        copy.writerSessionId = state->writerSessionId;
        MemoryBarrier();
        const LONG last = state->sequence;
        if (first != last || (last & 1) != 0)
            continue;
        if (magic != natambio::telemetry::kMagic
            || abiVersion != natambio::telemetry::kAbiVersion
            || structureSize != sizeof(natambio::telemetry::SharedState))
            return false;
        result = copy;
        return true;
    }
    return false;
}

bool readLive(const juce::String& instanceId, LiveSnapshot& result)
{
    const ReadOnlyMapping mapping(juce::String(telemetryMappingPrefix)
                                      + "LiveStereoV5_" + instanceId,
                                  sizeof(natambio::telemetry::LiveStereoState));
    const auto* state = static_cast<const natambio::telemetry::LiveStereoState*>(mapping.get());
    if (state == nullptr)
        return false;

    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const LONG first = state->sequence;
        MemoryBarrier();
        if ((first & 1) != 0)
            continue;
        const auto magic = state->magic;
        const auto abiVersion = state->abiVersion;
        const auto structureSize = state->structureSize;
        LiveSnapshot copy;
        copy.renderedSampleCount = state->renderedSampleCount;
        copy.writerSessionId = state->writerSessionId;
        MemoryBarrier();
        const LONG last = state->sequence;
        if (first != last || (last & 1) != 0)
            continue;
        if (magic != natambio::telemetry::kLiveStereoMagic
            || abiVersion != natambio::telemetry::kLiveStereoAbiVersion
            || structureSize != sizeof(natambio::telemetry::LiveStereoState))
            return false;
        result = copy;
        return true;
    }
    return false;
}

bool sameWriter(const WriterLeaseSnapshot& left, const WriterLeaseSnapshot& right) noexcept
{
    return left.ownerProcessId == right.ownerProcessId
        && left.ownerSessionId == right.ownerSessionId
        && left.ownerGeneration == right.ownerGeneration;
}

enum class GlobalDirectoryStatus
{
    soleExpectedWriter,
    nonUniqueWithExpectedWriter,
    expectedWriterNotGlobal,
    malformedOrIncoherent
};

GlobalDirectoryStatus inspectGlobalDirectory(
    const juce::String& expectedInstanceId,
    juce::StringArray* activeIdsResult = nullptr,
    juce::StringArray* signalIdsResult = nullptr)
{
    const ReadOnlyMapping mapping(juce::String(telemetryMappingPrefix)
                                      + "WriterDirectoryV2",
                                  sizeof(natambio::telemetry::WriterDirectoryState), true);
    const auto* directory = static_cast<const natambio::telemetry::WriterDirectoryState*>(
        mapping.get());
    if (directory == nullptr)
        return GlobalDirectoryStatus::expectedWriterNotGlobal;

    if (directory->magic != natambio::telemetry::kWriterDirectoryMagic
        || directory->abiVersion != natambio::telemetry::kWriterDirectoryAbiVersion
        || directory->structureSize != sizeof(natambio::telemetry::WriterDirectoryState)
        || directory->slotCount != natambio::telemetry::kWriterDirectorySlots)
        return GlobalDirectoryStatus::malformedOrIncoherent;

    const auto now = static_cast<std::uint64_t>(GetTickCount64());
    juce::StringArray activeIds;
    juce::StringArray signalIds;
    for (int directoryAttempt = 0; directoryAttempt < 32; ++directoryAttempt)
    {
        const LONG firstRegistrySequence = directory->registrySequence;
        MemoryBarrier();
        if ((firstRegistrySequence & 1) != 0)
        {
            juce::Thread::yield();
            continue;
        }

        activeIds.clear();
        signalIds.clear();
        bool namespaceBusy = false;
        for (std::uint32_t index = 0; index < directory->slotCount; ++index)
        {
            const auto& slot = directory->slots[index];
            bool resolved = false;
            for (int attempt = 0; attempt < 3; ++attempt)
            {
                const LONG first = slot.sequence;
                MemoryBarrier();
                if ((first & 1) != 0)
                    continue;
                const LONG occupied = slot.occupied;
                const auto heartbeat = slot.heartbeatMs;
                const auto session = slot.writerSessionId;
                const auto flags = slot.flags;
                const auto processId = slot.ownerProcessId;
                const auto generation = slot.ownerGeneration;
                std::array<char, natambio::telemetry::kTelemetryInstanceIdBytes> id {};
                std::memcpy(id.data(), slot.instanceId, id.size());
                MemoryBarrier();
                const LONG last = slot.sequence;
                if (first != last || (last & 1) != 0)
                    continue;

                resolved = true;
                const bool fresh = heartbeat != 0 && heartbeat <= now
                    && now - heartbeat <= natambio::telemetry::kStaleAfterMs;
                if (occupied == 0 || session == 0 || processId == 0 || generation == 0
                    || !fresh
                    || (flags & ~natambio::telemetry::kKnownWriterDirectorySlotFlags) != 0
                    || (flags & natambio::telemetry::writerDirectorySlotActive) == 0)
                    break;

                size_t length = 0;
                while (length < id.size() && id[length] != '\0')
                    ++length;
                const auto candidate = juce::String::fromUTF8(
                    id.data(), static_cast<int>(length));
                if (candidate.isNotEmpty() && !activeIds.contains(candidate))
                    activeIds.add(candidate);
                if (candidate.isNotEmpty()
                    && (flags & natambio::telemetry::writerDirectorySlotSignalPresent) != 0
                    && !signalIds.contains(candidate))
                    signalIds.add(candidate);
                break;
            }
            if (!resolved)
                namespaceBusy = true;
        }

        MemoryBarrier();
        const LONG lastRegistrySequence = directory->registrySequence;
        if (!namespaceBusy && firstRegistrySequence == lastRegistrySequence
            && (lastRegistrySequence & 1) == 0)
        {
            if (activeIdsResult != nullptr)
                *activeIdsResult = activeIds;
            if (signalIdsResult != nullptr)
                *signalIdsResult = signalIds;
            if (!activeIds.contains(expectedInstanceId))
                return GlobalDirectoryStatus::expectedWriterNotGlobal;
            return activeIds.size() == 1
                ? GlobalDirectoryStatus::soleExpectedWriter
                : GlobalDirectoryStatus::nonUniqueWithExpectedWriter;
        }
        juce::Thread::yield();
    }
    return GlobalDirectoryStatus::malformedOrIncoherent;
}
#endif

struct ReaderTelemetrySnapshot final
{
    PluginProcessor::RealtimeVisualization live;
    PluginProcessor::RealtimePcaVisualization pca;
    PluginProcessor::RealtimeDiagnostics diagnostics;
    std::uint64_t displayedPcaGeneration = 0;
};

int strongestCombinedSpectrumBand(
    const PluginProcessor::RealtimeVisualization& visualization) noexcept
{
    int strongest = 0;
    float strongestValue = -1.0f;
    for (size_t index = 0; index < visualization.spectrumMid.size(); ++index)
    {
        const float value = std::max(visualization.spectrumMid[index],
                                     visualization.spectrumSide[index]);
        if (value > strongestValue)
        {
            strongestValue = value;
            strongest = static_cast<int>(index);
        }
    }
    return strongest;
}

bool spectrumSignatureChanged(const ReaderTelemetrySnapshot& before,
                              const ReaderTelemetrySnapshot& after) noexcept
{
    float largestDelta = 0.0f;
    for (size_t index = 0; index < before.live.spectrumMid.size(); ++index)
    {
        largestDelta = std::max(largestDelta,
            std::abs(after.live.spectrumMid[index] - before.live.spectrumMid[index]));
        largestDelta = std::max(largestDelta,
            std::abs(after.live.spectrumSide[index] - before.live.spectrumSide[index]));
    }
    return largestDelta > 0.08f
        && std::abs(strongestCombinedSpectrumBand(after.live)
                    - strongestCombinedSpectrumBand(before.live)) >= 2;
}

bool pcaSignatureChanged(const ReaderTelemetrySnapshot& before,
                         const ReaderTelemetrySnapshot& after) noexcept
{
    const float directionDot = std::abs(
        before.pca.principalMid * after.pca.principalMid
        + before.pca.principalSide * after.pca.principalSide);
    const float beforeRatio = before.pca.eigenvaluePrimary > 1.0e-20f
        ? std::sqrt(before.pca.eigenvalueSecondary / before.pca.eigenvaluePrimary)
        : 0.0f;
    const float afterRatio = after.pca.eigenvaluePrimary > 1.0e-20f
        ? std::sqrt(after.pca.eigenvalueSecondary / after.pca.eigenvaluePrimary)
        : 0.0f;
    return directionDot < 0.92f || std::abs(afterRatio - beforeRatio) > 0.08f;
}

int runReader(const juce::File& stateFile, const juce::String& discoveryMode)
{
    juce::MemoryBlock state;
    if (!stateFile.loadFileAsData(state) || state.isEmpty())
        return fail("reader could not load the shared processor state");

    juce::MemoryBlock readerState(state);
    const bool anonymousMultiWriter = discoveryMode == "--anonymous-multi";
    if (discoveryMode == "--anonymous" || anonymousMultiWriter)
    {
        std::cout << "NOTE: exercising anonymous WriterDirectoryV2 discovery in "
                  << (anonymousMultiWriter
                          ? "a four-writer Global namespace\n"
                          : "the single-writer Global namespace\n");
        // A host may construct a separate control instance without the opaque
        // per-instance property on its first editor open. Remove it only when
        // the test writer is the sole active Global publisher.
        auto anonymousXml = juce::AudioProcessor::getXmlFromBinary(
            state.getData(), static_cast<int>(state.getSize()));
        if (anonymousXml == nullptr)
            return fail("reader could not decode processor state");
        anonymousXml->removeAttribute("NatAmbioTelemetryInstance");
        juce::AudioProcessor::copyXmlToBinary(*anonymousXml, readerState);
    }
    else if (discoveryMode == "--exact-local")
    {
        std::cout << "NOTE: anonymous WriterDirectoryV2 discovery skipped because "
                     "the expected test writer was not a Global publisher; using "
                     "its exact saved ID with the Local mapping fallback\n";
    }
    else
    {
        std::cout << "NOTE: anonymous WriterDirectoryV2 discovery skipped because "
                     "the production Global namespace was non-unique; using the "
                     "exact saved test-writer ID\n";
    }

    PluginProcessor reader;
    if (discoveryMode == "--anonymous" || anonymousMultiWriter)
        NatAmbioTelemetryTestAccess::allowAnonymousDiscovery(reader, true);
    reader.setPlayConfigDetails(2, 2, 48000.0, 512);
    reader.setStateInformation(readerState.getData(), static_cast<int>(readerState.getSize()));
    reader.prepareToPlay(48000.0, 512);
    reader.setRadarResponseMs(0.0f);

    // A split-process host may prepare its independent GUI component before
    // creating the view. createEditor() must relinquish that temporary writer
    // slot and remap all telemetry sections read-only.
    std::unique_ptr<juce::AudioProcessorEditor> editor(reader.createEditor());
    if (editor == nullptr)
        return fail("reader could not create the read-only NatAmbio editor");
    auto* radar = findFirstComponent<XtcRadarComponent>(*editor);
    if (radar == nullptr)
        return fail("reader editor did not contain the PCA field component");
    radar->pollTelemetryForTesting();
    if (anonymousMultiWriter
        && (radar->isTransportFreshForTesting()
            || radar->getPresentedPcaGenerationForTesting() != 0))
        return fail("anonymous multi-writer reader did not begin offline");

    const auto pumpMessages = [] {
#if JUCE_WINDOWS
        MSG message {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
#endif
    };
    const auto captureTelemetry = [&] (ReaderTelemetrySnapshot& result) {
        radar->pollTelemetryForTesting();
        result.live = reader.getRealtimeVisualization();
        result.pca = reader.getRealtimePcaVisualization();
        result.diagnostics = reader.getRealtimeDiagnostics();
        result.displayedPcaGeneration = radar->getPresentedPcaGenerationForTesting();
        const float spectrumPeak = std::max(
            *std::max_element(result.live.spectrumMid.begin(), result.live.spectrumMid.end()),
            *std::max_element(result.live.spectrumSide.begin(), result.live.spectrumSide.end()));
        return validLiveValue(result.live) && validPcaValue(result.pca)
            && result.diagnostics.processBlockCount > 0
            && result.diagnostics.lastBlockSize == 512
            && std::isfinite(result.diagnostics.smoothedCpuPercent)
            && std::max(result.live.rmsLeft, result.live.rmsRight) > 0.001f
            && spectrumPeak > 0.01f
            && radar->isTransportFreshForTesting()
            && radar->getRadialExtentForTesting() > 0.02f
            && result.displayedPcaGeneration > 0;
    };
    const auto waitForTelemetry = [&] (int attempts, ReaderTelemetrySnapshot& result) {
        for (int attempt = 0; attempt < attempts; ++attempt)
        {
            if (captureTelemetry(result))
                return true;
            pumpMessages();
            juce::Thread::sleep(10);
        }
        return false;
    };
    const auto waitForAdvance = [&] (const ReaderTelemetrySnapshot& before,
                                     int attempts,
                                     bool requireSignalSignatureChange,
                                     ReaderTelemetrySnapshot& result) {
        for (int attempt = 0; attempt < attempts; ++attempt)
        {
            if (captureTelemetry(result)
                && result.live.writerSessionId == before.live.writerSessionId
                && result.pca.writerSessionId == before.pca.writerSessionId
                && result.live.renderedSampleCount > before.live.renderedSampleCount
                && result.pca.generation > before.pca.generation
                && result.pca.analysisSampleCount > before.pca.analysisSampleCount
                && result.diagnostics.processBlockCount
                       > before.diagnostics.processBlockCount
                && result.displayedPcaGeneration > before.displayedPcaGeneration
                && (!requireSignalSignatureChange
                    || (spectrumSignatureChanged(before, result)
                        && pcaSignatureChanged(before, result))))
                return true;
            pumpMessages();
            juce::Thread::sleep(10);
        }
        return false;
    };

    ReaderTelemetrySnapshot initial;
    if (!waitForTelemetry(300, initial))
        return fail("reader did not receive initial live stereo and PCA telemetry");

    ReaderTelemetrySnapshot advancedBeforeReopen;
    if (!waitForAdvance(initial, 400, anonymousMultiWriter, advancedBeforeReopen))
        return fail("reader telemetry did not advance or follow the changing programme");

    auto* trim = reader.getAPVTS().getParameter(PluginParameters::outputTrimID);
    if (trim == nullptr)
        return fail("reader could not automate output trim during reopen test");
    trim->setValueNotifyingHost(0.42f);
    editor.reset();
    editor.reset(reader.createEditor());
    if (editor == nullptr)
        return fail("reader could not reopen the Radar editor");
    radar = findFirstComponent<XtcRadarComponent>(*editor);
    if (radar == nullptr)
        return fail("reopened reader editor did not contain the PCA field component");

    ReaderTelemetrySnapshot advancedAfterReopen;
    if (waitForAdvance(advancedBeforeReopen, 400, anonymousMultiWriter,
                       advancedAfterReopen))
    {
        std::cout << "READER PASS AFTER REOPEN: session="
                  << advancedAfterReopen.live.writerSessionId
                  << " samples=" << advancedAfterReopen.live.renderedSampleCount
                  << " pca=" << advancedAfterReopen.pca.generation
                  << " displayedPca=" << advancedAfterReopen.displayedPcaGeneration
                  << " blocks=" << advancedAfterReopen.diagnostics.processBlockCount << '\n';
        return 0;
    }

    return fail("reader telemetry stuck after parameter change and first editor reopen");
}
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc == 4 && juce::String(argv[1]) == "--reader")
        return runReader(juce::File(argv[2]), juce::String(argv[3]));

    // Equalizer APO can suspend an analysis callback while it waits for
    // createEditor() to return. A publisher already counted as in-flight must
    // therefore never make panel construction wait for the callback.
    {
        PluginProcessor editorCreationProbe;
        NatAmbioTelemetryTestAccess::setPublisherCount(editorCreationProbe, 1);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        std::unique_ptr<juce::AudioProcessorEditor> probeEditor(
            editorCreationProbe.createEditor());
        const auto elapsedMs = juce::Time::getMillisecondCounterHiRes() - start;
        if (probeEditor == nullptr || elapsedMs > 500.0
            || !NatAmbioTelemetryTestAccess::editorRemapPending(editorCreationProbe))
            return fail("createEditor blocked on a host-suspended telemetry publisher");

        NatAmbioTelemetryTestAccess::setPublisherCount(editorCreationProbe, 0);
        for (int attempt = 0;
             attempt < 50
                && NatAmbioTelemetryTestAccess::editorRemapPending(editorCreationProbe);
             ++attempt)
        {
#if JUCE_WINDOWS
            MSG message {};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
#endif
            juce::Thread::sleep(10);
        }
        if (NatAmbioTelemetryTestAccess::editorRemapPending(editorCreationProbe))
            return fail("deferred editor telemetry remap did not complete");
    }

    auto writer = std::make_unique<PluginProcessor>();
    writer->setPlayConfigDetails(2, 2, 48000.0, 512);
    writer->prepareToPlay(48000.0, 512);

    juce::MemoryBlock state;
    writer->getStateInformation(state);
    const auto stateXml = juce::AudioProcessor::getXmlFromBinary(
        state.getData(), static_cast<int>(state.getSize()));
    if (stateXml == nullptr)
        return fail("writer could not decode its saved processor state");
    const auto telemetryInstanceId = stateXml->getStringAttribute("NatAmbioTelemetryInstance");
    if (telemetryInstanceId.isEmpty())
        return fail("writer state did not contain a telemetry instance ID");

    const auto stateFile = juce::File::createTempFile(".natambio-live-state");
    if (!stateFile.replaceWithData(state.getData(), state.getSize()))
        return fail("writer could not create the reader state file");

    juce::StringArray arguments;
    arguments.add(juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                      .getFullPathName());
    arguments.add("--reader");
    arguments.add(stateFile.getFullPathName());

    juce::AudioBuffer<float> audio(2, 512);
    juce::MidiBuffer midi;
    double phase = 0.0;
    int signalPattern = -1;
    const auto processAudioBlock = [&] (PluginProcessor& processor,
                                        juce::AudioBuffer<float>& block) {
        const double frequency = signalPattern == 1 ? 2400.0 : 330.0;
        for (int sample = 0; sample < block.getNumSamples(); ++sample)
        {
            const float wave = std::sin(static_cast<float>(phase));
            const float left = signalPattern >= 0 ? 0.24f * wave
                                                   : 0.28f * wave;
            const float right = signalPattern == 0 ? 0.24f * wave
                              : signalPattern == 1 ? -0.24f * wave
                                                   : 0.14f * std::sin(
                                                         static_cast<float>(phase + 0.42));
            block.setSample(0, sample, left);
            block.setSample(1, sample, right);
            phase += 2.0 * juce::MathConstants<double>::pi * frequency / 48000.0;
        }
        processor.processBlock(block, midi);
    };
    const auto processSilentBlock = [&] (PluginProcessor& processor,
                                         juce::AudioBuffer<float>& block) {
        block.clear();
        processor.processBlock(block, midi);
    };

    // An ordinary host with no restored instance ID must not roam to another
    // active plug-in. Restoring the exact ID later must connect immediately,
    // even if the test-only anonymous override is subsequently enabled.
    {
        auto anonymousXml = juce::AudioProcessor::getXmlFromBinary(
            state.getData(), static_cast<int>(state.getSize()));
        if (anonymousXml == nullptr)
            return fail("ordinary-reader isolation could not decode writer state");
        anonymousXml->removeAttribute("NatAmbioTelemetryInstance");
        juce::MemoryBlock anonymousState;
        juce::AudioProcessor::copyXmlToBinary(*anonymousXml, anonymousState);

        PluginProcessor ordinaryReader;
        ordinaryReader.setStateInformation(
            anonymousState.getData(), static_cast<int>(anonymousState.getSize()));
        ordinaryReader.setPlayConfigDetails(2, 2, 48000.0, 512);
        ordinaryReader.prepareToPlay(48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ordinaryEditor(
            ordinaryReader.createEditor());
        if (ordinaryEditor == nullptr
            || NatAmbioTelemetryTestAccess::anonymousDiscoveryAllowed(ordinaryReader))
            return fail("ordinary reader incorrectly allowed anonymous telemetry discovery");

        const auto isolationDeadline = juce::Time::getMillisecondCounterHiRes() + 800.0;
        do
        {
            processAudioBlock(*writer, audio);
#if JUCE_WINDOWS
            MSG message {};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
#endif
            juce::Thread::sleep(5);
        } while (juce::Time::getMillisecondCounterHiRes() < isolationDeadline);

        if (ordinaryReader.getRealtimeVisualization().valid
            || ordinaryReader.getRealtimePcaVisualization().valid
            || ordinaryReader.getRealtimeDiagnostics().processBlockCount != 0)
            return fail("ordinary reader adopted another instance's telemetry");

        ordinaryReader.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        NatAmbioTelemetryTestAccess::allowAnonymousDiscovery(ordinaryReader, true);
        if (NatAmbioTelemetryTestAccess::anonymousDiscoveryAllowed(ordinaryReader))
            return fail("restored exact telemetry ID still allowed anonymous discovery");

        bool exactReaderConnected = false;
        for (int attempt = 0; attempt < 100; ++attempt)
        {
            processAudioBlock(*writer, audio);
            const auto live = ordinaryReader.getRealtimeVisualization();
            const auto pca = ordinaryReader.getRealtimePcaVisualization();
            if (live.valid && pca.valid
                && live.writerSessionId == pca.writerSessionId)
            {
                exactReaderConnected = true;
                break;
            }
            juce::Thread::sleep(5);
        }
        if (!exactReaderConnected)
            return fail("ordinary reader did not connect after exact telemetry ID restore");
    }

    // Keep the writer alive beyond the rendezvous stale threshold before the
    // anonymous editor starts. prepareToPlay() rotates the writer session, so
    // the directory heartbeat must remain owned by that new session. A slot
    // registered with the previous session becomes stale here and cannot be
    // discovered, which reproduces the intermittent first-open failure.
    const auto preRollStart = juce::Time::getMillisecondCounterHiRes();
    while (juce::Time::getMillisecondCounterHiRes() - preRollStart
           <= static_cast<double>(natambio::telemetry::kStaleAfterMs + 250u))
    {
        processAudioBlock(*writer, audio);
        juce::Thread::sleep(1);
    }

    const auto globalDirectoryStatus = inspectGlobalDirectory(telemetryInstanceId);
    if (globalDirectoryStatus == GlobalDirectoryStatus::malformedOrIncoherent)
    {
        stateFile.deleteFile();
        return fail("Global WriterDirectoryV2 was malformed or could not be read coherently");
    }
    if (globalDirectoryStatus == GlobalDirectoryStatus::soleExpectedWriter)
        arguments.add("--anonymous");
    else if (globalDirectoryStatus == GlobalDirectoryStatus::expectedWriterNotGlobal)
        arguments.add("--exact-local");
    else
        arguments.add("--exact-nonunique");

    juce::ChildProcess child;
    if (!child.start(arguments))
    {
        stateFile.deleteFile();
        return fail("could not start the cross-process telemetry reader");
    }

    for (int block = 0; block < 2400; ++block)
    {
        processAudioBlock(*writer, audio);
        juce::Thread::sleep(1);
        if (!child.isRunning())
            break;
    }

    const bool finished = child.waitForProcessToFinish(5000);
    const auto childOutput = child.readAllProcessOutput();
    const auto exitCode = child.getExitCode();
    stateFile.deleteFile();

    if (!finished || exitCode != 0)
        return fail("cross-process reader failed (exit " + juce::String(exitCode)
                    + "): " + childOutput);

    std::cout << childOutput;
    std::cout << "PASS: read-only cross-process Radar telemetry\n";

#if JUCE_WINDOWS
    // Equalizer APO can expose four stereo channel-pair processors while its
    // separate control instance has no opaque telemetry ID on the first open.
    // Exactly one pair carries the selected programme. Anonymous discovery must
    // choose that signal-bearing writer, and the already-open Radar must keep
    // advancing rather than requiring a second panel creation.
    std::array<std::unique_ptr<PluginProcessor>, 3> silentWriters;
    juce::StringArray topologyIds;
    topologyIds.add(telemetryInstanceId);
    juce::AudioBuffer<float> silentTopologyAudio(2, 512);
    for (auto& silentWriter : silentWriters)
    {
        silentWriter = std::make_unique<PluginProcessor>();
        silentWriter->setPlayConfigDetails(2, 2, 48000.0, 512);
        silentWriter->prepareToPlay(48000.0, 512);
        juce::MemoryBlock silentState;
        silentWriter->getStateInformation(silentState);
        auto silentXml = juce::AudioProcessor::getXmlFromBinary(
            silentState.getData(), static_cast<int>(silentState.getSize()));
        if (silentXml == nullptr)
            return fail("four-writer topology could not decode a silent writer state");
        const auto silentId = silentXml->getStringAttribute("NatAmbioTelemetryInstance");
        if (silentId.isEmpty() || topologyIds.contains(silentId))
            return fail("four-writer topology did not create distinct telemetry IDs");
        topologyIds.add(silentId);
        for (int block = 0; block < 8; ++block)
            processSilentBlock(*silentWriter, silentTopologyAudio);
    }

    signalPattern = 0;
    for (int warmup = 0; warmup < 32; ++warmup)
    {
        processAudioBlock(*writer, audio);
        for (auto& silentWriter : silentWriters)
            processSilentBlock(*silentWriter, silentTopologyAudio);
    }

    juce::StringArray activeTopologyIds;
    juce::StringArray signalTopologyIds;
    const auto topologyStatus = inspectGlobalDirectory(
        telemetryInstanceId, &activeTopologyIds, &signalTopologyIds);
    bool topologyPublished = topologyStatus != GlobalDirectoryStatus::malformedOrIncoherent;
    for (const auto& id : topologyIds)
        topologyPublished = topologyPublished && activeTopologyIds.contains(id);
    const bool cleanSignalTopology = topologyPublished
        && signalTopologyIds.size() == 1
        && signalTopologyIds[0] == telemetryInstanceId;

    if (cleanSignalTopology)
    {
        const auto topologyStateFile = juce::File::createTempFile(
            ".natambio-four-writer-state");
        if (!topologyStateFile.replaceWithData(state.getData(), state.getSize()))
            return fail("could not create the four-writer reader state file");

        juce::StringArray topologyArguments;
        topologyArguments.add(
            juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                .getFullPathName());
        topologyArguments.add("--reader");
        topologyArguments.add(topologyStateFile.getFullPathName());
        topologyArguments.add("--anonymous-multi");

        juce::ChildProcess multiWriterReader;
        if (!multiWriterReader.start(topologyArguments))
        {
            topologyStateFile.deleteFile();
            return fail("could not start the anonymous four-writer reader");
        }

        for (int block = 0; block < 5200; ++block)
        {
            signalPattern = (block / 180) & 1;
            processAudioBlock(*writer, audio);
            for (auto& silentWriter : silentWriters)
                processSilentBlock(*silentWriter, silentTopologyAudio);
            juce::Thread::sleep(1);
            if (!multiWriterReader.isRunning())
                break;
        }
        signalPattern = -1;

        const bool multiFinished = multiWriterReader.waitForProcessToFinish(5000);
        const auto multiOutput = multiWriterReader.readAllProcessOutput();
        const auto multiExitCode = multiWriterReader.getExitCode();
        topologyStateFile.deleteFile();
        if (!multiFinished || multiExitCode != 0)
            return fail("anonymous four-writer reader failed (exit "
                        + juce::String(multiExitCode) + "): " + multiOutput);
        std::cout << multiOutput;
        std::cout << "PASS: anonymous first-open control selected the sole "
                     "signal-bearing writer and kept PCA/spectrum advancing\n";
    }
    else
    {
        // A user's already-running NatAmbio instance can share the production
        // Global namespace with this executable. Do not make local development
        // flaky; clean CI has no external publishers and exercises this branch.
        std::cout << "NOTE: skipped isolated four-writer anonymous discovery because "
                     "the Global namespace contained external signal publishers\n";
        signalPattern = -1;
    }
    for (auto& silentWriter : silentWriters)
        silentWriter.reset();

    WriterLeaseSnapshot writerALease;
    DiagnosticsSnapshot writerADiagnostics;
    LiveSnapshot writerALive;
    if (!readWriterLease(telemetryInstanceId, writerALease) || !writerALease.active()
        || !writerALease.signalPresent()
        || !readDiagnostics(telemetryInstanceId, writerADiagnostics)
        || !readLive(telemetryInstanceId, writerALive)
        || writerALease.ownerProcessId != static_cast<std::uint32_t>(GetCurrentProcessId())
        || GetTickCount64() < writerALease.heartbeatMs
        || GetTickCount64() - writerALease.heartbeatMs
               >= natambio::telemetry::kWriterLeaseStaleAfterMs
        || writerADiagnostics.writerSessionId != writerALease.ownerSessionId
        || writerADiagnostics.lastBlockSize != 512
        || writerALive.writerSessionId != writerALease.ownerSessionId)
        return fail("writer A did not own a coherent V2 telemetry snapshot");

    constexpr double foobarSampleRate = 44100.0;
    constexpr int foobarMaximumBlockSize = 278;
    auto writerB = std::make_unique<PluginProcessor>();
    writerB->setPlayConfigDetails(2, 2, foobarSampleRate, foobarMaximumBlockSize);
    writerB->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    writerB->prepareToPlay(foobarSampleRate, foobarMaximumBlockSize);

    WriterLeaseSnapshot leaseAfterBPrepare;
    if (!readWriterLease(telemetryInstanceId, leaseAfterBPrepare)
        || !sameWriter(leaseAfterBPrepare, writerALease))
        return fail("writer B stole the V2 lease before its first process callback");

    juce::AudioBuffer<float> audioB(2, foobarMaximumBlockSize);
    processSilentBlock(*writerB, audioB);

    WriterLeaseSnapshot leaseAfterSilentB;
    if (!readWriterLease(telemetryInstanceId, leaseAfterSilentB)
        || !sameWriter(leaseAfterSilentB, writerALease)
        || !leaseAfterSilentB.signalPresent())
        return fail("newer silent writer B displaced signal-bearing writer A");

    WriterLeaseSnapshot quietWriterALease;
    for (int block = 0; block < 512; ++block)
    {
        processSilentBlock(*writer, audio);
        if (readWriterLease(telemetryInstanceId, quietWriterALease)
            && sameWriter(quietWriterALease, writerALease)
            && !quietWriterALease.signalPresent())
            break;
    }
    if (!sameWriter(quietWriterALease, writerALease)
        || quietWriterALease.signalPresent())
        return fail("writer A signal-presence lease hint did not decay on bounded silence");

    processSilentBlock(*writerB, audioB);
    WriterLeaseSnapshot silentWriterBLease;
    DiagnosticsSnapshot silentWriterBDiagnostics;
    if (!readWriterLease(telemetryInstanceId, silentWriterBLease)
        || !silentWriterBLease.active() || silentWriterBLease.signalPresent()
        || silentWriterBLease.ownerProcessId != writerALease.ownerProcessId
        || static_cast<std::int32_t>(silentWriterBLease.ownerGeneration
                                     - writerALease.ownerGeneration) <= 0
        || !readDiagnostics(telemetryInstanceId, silentWriterBDiagnostics)
        || silentWriterBDiagnostics.writerSessionId
               != silentWriterBLease.ownerSessionId
        || silentWriterBDiagnostics.lastBlockSize != foobarMaximumBlockSize)
        return fail("newer silent writer B did not take the inactive V2 lease");

    WriterLeaseSnapshot reclaimedWriterALease;
    for (int block = 0; block < 64; ++block)
    {
        processAudioBlock(*writer, audio);
        if (readWriterLease(telemetryInstanceId, reclaimedWriterALease)
            && sameWriter(reclaimedWriterALease, writerALease)
            && reclaimedWriterALease.signalPresent())
            break;
    }
    if (!readWriterLease(telemetryInstanceId, reclaimedWriterALease)
        || !sameWriter(reclaimedWriterALease, writerALease)
        || !reclaimedWriterALease.signalPresent())
        return fail("older signal-bearing writer A did not preempt silent writer B");

    WriterLeaseSnapshot writerBLease;
    for (int block = 0; block < 128; ++block)
    {
        processAudioBlock(*writerB, audioB);
        if (readWriterLease(telemetryInstanceId, writerBLease)
            && sameWriter(writerBLease, silentWriterBLease)
            && writerBLease.signalPresent())
            break;
    }
    DiagnosticsSnapshot writerBDiagnostics;
    if (!readWriterLease(telemetryInstanceId, writerBLease) || !writerBLease.active()
        || !writerBLease.signalPresent()
        || sameWriter(writerBLease, writerALease)
        || writerBLease.ownerProcessId != writerALease.ownerProcessId
        || static_cast<std::int32_t>(writerBLease.ownerGeneration
                                     - writerALease.ownerGeneration) <= 0
        || !readDiagnostics(telemetryInstanceId, writerBDiagnostics)
        || writerBDiagnostics.writerSessionId != writerBLease.ownerSessionId
        || writerBDiagnostics.lastBlockSize != foobarMaximumBlockSize
        || writerBDiagnostics.processBlockCount <= 2)
        return fail("newer signal-bearing writer B did not retake the V2 lease");

    LiveSnapshot writerBLive;
    for (int block = 0; block < 8; ++block)
    {
        if (readLive(telemetryInstanceId, writerBLive)
            && writerBLive.writerSessionId == writerBLease.ownerSessionId
            && writerBLive.renderedSampleCount > 0)
            break;
        processAudioBlock(*writerB, audioB);
    }
    if (writerBLive.writerSessionId != writerBLease.ownerSessionId
        || writerBLive.renderedSampleCount == 0)
        return fail("writer B did not publish a live snapshot under its V2 lease");

    if (!readDiagnostics(telemetryInstanceId, writerBDiagnostics)
        || writerBDiagnostics.writerSessionId != writerBLease.ownerSessionId
        || writerBDiagnostics.lastBlockSize != foobarMaximumBlockSize)
        return fail("writer B diagnostics became incoherent while warming live telemetry");
    const auto bCountBeforeOldWriter = writerBDiagnostics.processBlockCount;
    for (int block = 0; block < 4; ++block)
        processAudioBlock(*writer, audio);

    // Once another session owns the live writer lease, it is authoritative for
    // both readers. Intermittent callbacks on a companion/control processor
    // must not split the Radar across two sessions.
    const auto writerASelectedLive = writer->getRealtimeVisualization();
    const auto writerASelectedPca = writer->getRealtimePcaVisualization();
    if (!writerASelectedLive.valid || !writerASelectedPca.valid
        || writerASelectedLive.writerSessionId != writerBLease.ownerSessionId
        || writerASelectedPca.writerSessionId != writerBLease.ownerSessionId)
        return fail("active shared writer did not remain authoritative");

    WriterLeaseSnapshot leaseAfterOldWriter;
    DiagnosticsSnapshot diagnosticsAfterOldWriter;
    if (!readWriterLease(telemetryInstanceId, leaseAfterOldWriter)
        || !sameWriter(leaseAfterOldWriter, writerBLease)
        || !readDiagnostics(telemetryInstanceId, diagnosticsAfterOldWriter)
        || diagnosticsAfterOldWriter.writerSessionId != writerBLease.ownerSessionId
        || diagnosticsAfterOldWriter.lastBlockSize != foobarMaximumBlockSize
        || diagnosticsAfterOldWriter.processBlockCount != bCountBeforeOldWriter)
        return fail("older writer A overwrote writer B's same-process V2 telemetry");

    writer.reset();
    WriterLeaseSnapshot leaseAfterADestruction;
    DiagnosticsSnapshot diagnosticsAfterADestruction;
    if (!readWriterLease(telemetryInstanceId, leaseAfterADestruction)
        || !sameWriter(leaseAfterADestruction, writerBLease)
        || !readDiagnostics(telemetryInstanceId, diagnosticsAfterADestruction)
        || diagnosticsAfterADestruction.writerSessionId != writerBLease.ownerSessionId)
        return fail("destroying older writer A cleared writer B's V2 ownership");

    processAudioBlock(*writerB, audioB);
    DiagnosticsSnapshot writerBAfterADestruction;
    if (!readDiagnostics(telemetryInstanceId, writerBAfterADestruction)
        || writerBAfterADestruction.writerSessionId != writerBLease.ownerSessionId
        || writerBAfterADestruction.lastBlockSize != foobarMaximumBlockSize
        || writerBAfterADestruction.processBlockCount <= bCountBeforeOldWriter)
        return fail("writer B stopped publishing after writer A was destroyed");

    auto control = std::make_unique<PluginProcessor>();
    control->setPlayConfigDetails(2, 2, foobarSampleRate, foobarMaximumBlockSize);
    control->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    control->prepareToPlay(foobarSampleRate, foobarMaximumBlockSize);

    WriterLeaseSnapshot leaseAfterControlPrepare;
    if (!readWriterLease(telemetryInstanceId, leaseAfterControlPrepare)
        || !sameWriter(leaseAfterControlPrepare, writerBLease))
        return fail("prepared control instance stole writer B's V2 lease without processing");

    std::unique_ptr<juce::AudioProcessorEditor> controlEditor(control->createEditor());
    WriterLeaseSnapshot leaseAfterControlEditor;
    if (controlEditor == nullptr
        || !readWriterLease(telemetryInstanceId, leaseAfterControlEditor)
        || !sameWriter(leaseAfterControlEditor, writerBLease))
        return fail("creating the control editor cleared or stole writer B's V2 lease");

    juce::AudioBuffer<float> controlAudio(2, foobarMaximumBlockSize);
    const auto diagnosticsBeforeControlBlocks = writerBAfterADestruction;
    for (int block = 0; block < 16; ++block)
    {
        controlAudio.setSize(2, (block & 1) == 0 ? 278 : 277,
                             false, false, false);
        processAudioBlock(*control, controlAudio);
    }

    const auto controlBurstLive = control->getRealtimeVisualization();
    const auto controlBurstPca = control->getRealtimePcaVisualization();
    if (!controlBurstLive.valid || !controlBurstPca.valid
        || controlBurstLive.writerSessionId != writerBLease.ownerSessionId
        || controlBurstPca.writerSessionId != writerBLease.ownerSessionId)
        return fail("intermittent control callbacks displaced the active audio writer");

    WriterLeaseSnapshot leaseAfterControlBlocks;
    DiagnosticsSnapshot diagnosticsAfterControlBlocks;
    if (!readWriterLease(telemetryInstanceId, leaseAfterControlBlocks)
        || !sameWriter(leaseAfterControlBlocks, writerBLease)
        || !readDiagnostics(telemetryInstanceId, diagnosticsAfterControlBlocks)
        || diagnosticsAfterControlBlocks.writerSessionId != writerBLease.ownerSessionId
        || diagnosticsAfterControlBlocks.lastBlockSize != foobarMaximumBlockSize
        || diagnosticsAfterControlBlocks.processBlockCount
               != diagnosticsBeforeControlBlocks.processBlockCount)
        return fail("editor/control dummy callbacks overwrote the active audio writer");

    // foobar at 44.1 kHz alternates 277/278-sample callbacks and can wake the
    // control processor again between real audio callbacks. Exercise that
    // cadence directly: live and PCA must stay on one advancing writer session
    // without relying on a fixed block size or a wall-clock stale timeout.
    const auto writerLiveBeforeRecovery = writerB->getRealtimeVisualization();
    const auto writerPcaBeforeRecovery = writerB->getRealtimePcaVisualization();
    auto lastSelectedLive = writerLiveBeforeRecovery;
    auto lastSelectedPca = writerPcaBeforeRecovery;
    for (int step = 0; step < 40; ++step)
    {
        const int varyingBlockSize = (step & 1) == 0 ? 278 : 277;
        audioB.setSize(2, varyingBlockSize, false, false, false);
        processAudioBlock(*writerB, audioB);
        if ((step % 5) == 0)
        {
            controlAudio.setSize(2, varyingBlockSize, false, false, false);
            processAudioBlock(*control, controlAudio);
        }

        const auto selectedLive = control->getRealtimeVisualization();
        const auto selectedPca = control->getRealtimePcaVisualization();
        if (!selectedLive.valid || !selectedPca.valid
            || selectedLive.writerSessionId != writerBLease.ownerSessionId
            || selectedPca.writerSessionId != writerBLease.ownerSessionId)
            return fail("variable foobar callback cadence changed Radar writer session");
        if (selectedLive.renderedSampleCount < lastSelectedLive.renderedSampleCount
            || selectedPca.generation < lastSelectedPca.generation
            || (selectedPca.generation > lastSelectedPca.generation
                && (selectedPca.analysisSampleCount <= lastSelectedPca.analysisSampleCount
                    || selectedPca.presentationSampleCount
                        <= lastSelectedPca.presentationSampleCount)))
            return fail("variable foobar callbacks broke monotonic PCA presentation time");
        lastSelectedLive = selectedLive;
        lastSelectedPca = selectedPca;
    }
    const auto recoveredControlLive = control->getRealtimeVisualization();
    const auto recoveredControlPca = control->getRealtimePcaVisualization();
    if (!recoveredControlLive.valid || !recoveredControlPca.valid
        || recoveredControlLive.writerSessionId != writerBLease.ownerSessionId
        || recoveredControlPca.writerSessionId != writerBLease.ownerSessionId
        || recoveredControlLive.writerSessionId != recoveredControlPca.writerSessionId
        || recoveredControlLive.renderedSampleCount
               <= writerLiveBeforeRecovery.renderedSampleCount
        || recoveredControlPca.generation <= writerPcaBeforeRecovery.generation)
        return fail("variable foobar callbacks did not advance shared live/PCA telemetry");

    writerB->releaseResources();
    WriterLeaseSnapshot leaseAfterBRelease;
    if (!readWriterLease(telemetryInstanceId, leaseAfterBRelease)
        || leaseAfterBRelease.active())
        return fail("writer B did not release its V2 lease in releaseResources");

    const auto releasedAt = juce::Time::getMillisecondCounterHiRes();
    while (juce::Time::getMillisecondCounterHiRes() - releasedAt < 600.0)
    {
        MSG message {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        juce::Thread::sleep(5);
    }
    WriterLeaseSnapshot leaseAfterReleasedTimer;
    const bool releasedLeaseReadable
        = readWriterLease(telemetryInstanceId, leaseAfterReleasedTimer);
    if (releasedLeaseReadable && leaseAfterReleasedTimer.active())
    {
        std::cerr << "released lease owner pid=" << leaseAfterReleasedTimer.ownerProcessId
                  << " session=" << leaseAfterReleasedTimer.ownerSessionId
                  << " generation=" << leaseAfterReleasedTimer.ownerGeneration
                  << " flags=" << leaseAfterReleasedTimer.ownerFlags
                  << " expected released writer session=" << writerBLease.ownerSessionId
                  << " generation=" << writerBLease.ownerGeneration << '\n';
        return fail("released writer timer reopened or reacquired the V2 lease");
    }

    writerB.reset();
    WriterLeaseSnapshot leaseAfterBDestruction;
    const auto releasedBundleDeadline = juce::Time::getMillisecondCounterHiRes() + 600.0;
    do
    {
        const bool leaseReadable = readWriterLease(telemetryInstanceId, leaseAfterBDestruction);
        if (leaseReadable && leaseAfterBDestruction.active())
            return fail("destroyed writer B reacquired its V2 lease");

        MSG message {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        juce::Thread::sleep(5);
    } while (juce::Time::getMillisecondCounterHiRes() < releasedBundleDeadline);
    for (int block = 0; block < 4; ++block)
        processAudioBlock(*control, controlAudio);

    WriterLeaseSnapshot leaseAfterUnownedControlBlocks;
    const bool unownedLeaseReadable
        = readWriterLease(telemetryInstanceId, leaseAfterUnownedControlBlocks);
    if (unownedLeaseReadable && leaseAfterUnownedControlBlocks.active())
        return fail("editor/control dummy callbacks acquired an unowned V2 writer lease");

    // A split host may construct the editor before it receives the component's
    // saved instance ID, then start the audio writer later. This used to remain
    // permanently connected to diagnostics/live while its initially-missing
    // PCA mapping was never retried.
    auto lateXml = juce::AudioProcessor::getXmlFromBinary(
        state.getData(), static_cast<int>(state.getSize()));
    if (lateXml == nullptr)
        return fail("could not create late-writer telemetry state");
    const auto lateInstanceId = juce::Uuid().toString().removeCharacters("{}-");
    lateXml->setAttribute("NatAmbioTelemetryInstance", lateInstanceId);
    juce::MemoryBlock lateState;
    juce::AudioProcessor::copyXmlToBinary(*lateXml, lateState);

    auto lateReader = std::make_unique<PluginProcessor>();
    std::unique_ptr<juce::AudioProcessorEditor> lateEditor(lateReader->createEditor());
    lateReader->setStateInformation(lateState.getData(), static_cast<int>(lateState.getSize()));
    lateReader->setPlayConfigDetails(2, 2, foobarSampleRate, foobarMaximumBlockSize);
    lateReader->prepareToPlay(foobarSampleRate, foobarMaximumBlockSize);
    if (lateEditor == nullptr || lateReader->getRealtimePcaVisualization().valid)
        return fail("late-writer regression did not begin without PCA telemetry");

    auto lateWriter = std::make_unique<PluginProcessor>();
    lateWriter->setStateInformation(lateState.getData(), static_cast<int>(lateState.getSize()));
    lateWriter->setPlayConfigDetails(2, 2, foobarSampleRate, foobarMaximumBlockSize);
    lateWriter->prepareToPlay(foobarSampleRate, foobarMaximumBlockSize);
    juce::AudioBuffer<float> lateAudio(2, foobarMaximumBlockSize);

    bool lateBundleRecovered = false;
    for (int step = 0; step < 100; ++step)
    {
        lateAudio.setSize(2, (step & 1) == 0 ? 278 : 277,
                          false, false, false);
        processAudioBlock(*lateWriter, lateAudio);

        MSG message {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        const auto writerLive = lateWriter->getRealtimeVisualization();
        const auto readerLive = lateReader->getRealtimeVisualization();
        const auto readerPca = lateReader->getRealtimePcaVisualization();
        if (writerLive.valid && readerLive.valid && readerPca.valid
            && readerLive.writerSessionId == writerLive.writerSessionId
            && readerPca.writerSessionId == writerLive.writerSessionId)
        {
            lateBundleRecovered = true;
            break;
        }
        juce::Thread::sleep(10);
    }
    if (!lateBundleRecovered)
        return fail("editor created before audio never reconnected its PCA mapping");

    std::cout << "PASS: deterministic V2 signal-priority replacement and control exclusion\n";
    std::cout << "PASS: editor-before-audio PCA mapping recovery\n";
#endif
    return 0;
}
