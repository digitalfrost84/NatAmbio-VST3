#include "PluginProcessor.h"
#ifndef NATAMBIO_USE_LEGACY_EDITOR
#define NATAMBIO_USE_LEGACY_EDITOR 0
#endif

#if NATAMBIO_USE_LEGACY_EDITOR
#include "PluginEditor.h"
#else
#include "UI/Radar2/Radar2PluginEditor.h"
#endif
#include "Parameters.h"
#include "DSP/NatAmbio/NatAmbioConfig.h"
#include "Telemetry/NatAmbioTelemetry.h"
#include "Telemetry/PcaPresentationTiming.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <vector>

#ifndef NATAMBIO_TELEMETRY_PREFIX
#define NATAMBIO_TELEMETRY_PREFIX "NatAmbioVst3Telemetry_"
#endif

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <tlhelp32.h>
#endif

namespace
{
constexpr int xtcRefreshDebounceTicks = 2;
constexpr int naeWindowRefreshDebounceTicks = 4;
constexpr float bypassTransitionMs = 15.0f;
constexpr float outputTrimSmoothingMs = 15.0f;

std::atomic<std::uint32_t> nextTelemetryWriterGeneration { 1 };

std::uint32_t makeTelemetryWriterGeneration() noexcept
{
    auto generation = nextTelemetryWriterGeneration.fetch_add(1, std::memory_order_relaxed);
    if (generation == 0)
        generation = nextTelemetryWriterGeneration.fetch_add(1, std::memory_order_relaxed);
    return generation != 0 ? generation : 1u;
}

#if JUCE_WINDOWS
using SharedRealtimeState = natambio::telemetry::SharedState;
using SharedLiveStereoState = natambio::telemetry::LiveStereoState;
using SharedNaePcaState = natambio::telemetry::NaePcaState;
using SharedWriterLease = natambio::telemetry::WriterLeaseState;
using SharedWriterDirectory = natambio::telemetry::WriterDirectoryState;
using SharedWriterSlot = natambio::telemetry::WriterDirectorySlot;

LONG incrementSequenceValue(LONG value) noexcept
{
    return static_cast<LONG>(static_cast<std::uint32_t>(value) + 1u);
}

bool tryLockSequence(volatile std::int32_t& sequence, LONG& evenSequence) noexcept
{
    auto* value = reinterpret_cast<volatile LONG*>(&sequence);
    evenSequence = InterlockedCompareExchange(value, 0, 0);
    if ((evenSequence & 1) != 0)
        return false;
    return InterlockedCompareExchange(value, incrementSequenceValue(evenSequence), evenSequence)
        == evenSequence;
}

void unlockSequence(volatile std::int32_t& sequence, LONG evenSequence) noexcept
{
    MemoryBarrier();
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&sequence),
                        incrementSequenceValue(incrementSequenceValue(evenSequence)));
}

// Shared views outlive the process that created them, so a writer process that
// is terminated inside tryLockSequence()/unlockSequence() leaves an odd value
// that no live writer will ever release. A live writer holds these locks for
// microseconds; an odd value that has not changed for kStaleAfterMs belongs to
// a dead writer. Take it over by advancing to the next odd value, which keeps
// readers out until the caller's unlockSequence().
template <typename Watch>
bool tryLockSequenceRecovering(volatile std::int32_t& sequence,
                               LONG& evenSequence,
                               Watch& watch,
                               std::uint64_t now) noexcept
{
    if (tryLockSequence(sequence, evenSequence))
    {
        watch = {};
        return true;
    }

    auto* value = reinterpret_cast<volatile LONG*>(&sequence);
    const LONG observed = InterlockedCompareExchange(value, 0, 0);
    if ((observed & 1) == 0)
    {
        watch = {};
        return false;
    }
    if (watch.firstSeenMs == 0 || watch.oddValue != static_cast<std::int32_t>(observed)
        || now < watch.firstSeenMs)
    {
        watch.oddValue = static_cast<std::int32_t>(observed);
        watch.firstSeenMs = now;
        return false;
    }
    if (now - watch.firstSeenMs < natambio::telemetry::kStaleAfterMs)
        return false;

    const LONG takenOver = incrementSequenceValue(incrementSequenceValue(observed));
    watch = {};
    if (InterlockedCompareExchange(value, takenOver, observed) != observed)
        return false;
    evenSequence = incrementSequenceValue(observed);
    return true;
}

bool lockSequenceForTeardown(volatile std::int32_t& sequence,
                             LONG& evenSequence) noexcept
{
    const auto deadline = GetTickCount64() + 25u;
    do
    {
        if (tryLockSequence(sequence, evenSequence))
            return true;
        juce::Thread::yield();
    } while (GetTickCount64() < deadline);
    return false;
}

bool isStaleHeartbeat(std::uint64_t heartbeat, std::uint64_t now) noexcept
{
    return heartbeat == 0 || heartbeat > now
        || now - heartbeat > natambio::telemetry::kStaleAfterMs;
}

bool isStaleWriterLeaseHeartbeat(std::uint64_t heartbeat, std::uint64_t now) noexcept
{
    return heartbeat == 0 || heartbeat > now
        || now - heartbeat > natambio::telemetry::kWriterLeaseStaleAfterMs;
}

bool hasValidDiagnosticsHeader(const SharedRealtimeState& state) noexcept
{
    return state.magic == natambio::telemetry::kMagic
        && state.abiVersion == natambio::telemetry::kAbiVersion
        && state.structureSize == sizeof(SharedRealtimeState);
}

bool hasValidLiveStereoHeader(const SharedLiveStereoState& state) noexcept
{
    return state.magic == natambio::telemetry::kLiveStereoMagic
        && state.abiVersion == natambio::telemetry::kLiveStereoAbiVersion
        && state.structureSize == sizeof(SharedLiveStereoState);
}

bool hasValidNaePcaHeader(const SharedNaePcaState& state) noexcept
{
    return state.magic == natambio::telemetry::kNaePcaMagic
        && state.abiVersion == natambio::telemetry::kNaePcaAbiVersion
        && state.structureSize == sizeof(SharedNaePcaState);
}

bool hasValidWriterLeaseHeader(const SharedWriterLease& state) noexcept
{
    return state.magic == natambio::telemetry::kWriterLeaseMagic
        && state.abiVersion == natambio::telemetry::kWriterLeaseAbiVersion
        && state.structureSize == sizeof(SharedWriterLease);
}

bool hasValidWriterDirectoryHeader(const SharedWriterDirectory& state) noexcept
{
    return state.magic == natambio::telemetry::kWriterDirectoryMagic
        && state.abiVersion == natambio::telemetry::kWriterDirectoryAbiVersion
        && state.structureSize == sizeof(SharedWriterDirectory)
        && state.slotCount == natambio::telemetry::kWriterDirectorySlots;
}

struct VersionTranslation final
{
    WORD language;
    WORD codePage;
};

juce::String readExecutableVersionString(const juce::File& executable,
                                         const wchar_t* property)
{
    DWORD ignored = 0;
    const auto path = executable.getFullPathName();
    const DWORD size = GetFileVersionInfoSizeW(path.toWideCharPointer(), &ignored);
    if (size == 0)
        return {};

    std::vector<std::byte> versionData(size);
    if (GetFileVersionInfoW(path.toWideCharPointer(), 0, size, versionData.data()) == FALSE)
        return {};

    void* translationData = nullptr;
    UINT translationBytes = 0;
    if (VerQueryValueW(versionData.data(), L"\\VarFileInfo\\Translation",
                       &translationData, &translationBytes) == FALSE
        || translationData == nullptr
        || translationBytes < sizeof(VersionTranslation))
        return {};

    const auto* translations = static_cast<const VersionTranslation*>(translationData);
    const auto translationCount = translationBytes / sizeof(VersionTranslation);
    for (UINT index = 0; index < translationCount; ++index)
    {
        const auto query = juce::String("\\StringFileInfo\\")
            + juce::String::formatted("%04x%04x\\",
                                      translations[index].language,
                                      translations[index].codePage)
            + juce::String(property);

        void* value = nullptr;
        UINT valueCharacters = 0;
        if (VerQueryValueW(versionData.data(), query.toWideCharPointer(),
                           &value, &valueCharacters) != FALSE
            && value != nullptr && valueCharacters > 1)
            return juce::String(static_cast<const wchar_t*>(value)).trim();
    }
    return {};
}

bool isEqualizerApoOfflineControlHost()
{
    const juce::File hostExecutable(juce::PluginHostType::getHostPath());
    if (!hostExecutable.getFileName().equalsIgnoreCase("Editor.exe"))
        return false;

    constexpr auto expectedProduct = "Equalizer APO Configuration Editor";
    return readExecutableVersionString(hostExecutable, L"ProductName")
               .equalsIgnoreCase(expectedProduct)
        && readExecutableVersionString(hostExecutable, L"FileDescription")
               .equalsIgnoreCase(expectedProduct)
        && readExecutableVersionString(hostExecutable, L"OriginalFilename")
               .equalsIgnoreCase("Editor.exe");
}

juce::String processExecutableName(std::uint32_t processId)
{
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return {};

    PROCESSENTRY32W entry {};
    entry.dwSize = sizeof(entry);
    juce::String result;
    if (Process32FirstW(snapshot, &entry) != FALSE)
    {
        do
        {
            if (entry.th32ProcessID == processId)
            {
                result = entry.szExeFile;
                break;
            }
        } while (Process32NextW(snapshot, &entry) != FALSE);
    }
    CloseHandle(snapshot);
    return result;
}

void initialiseDiagnosticsState(SharedRealtimeState& state) noexcept
{
    auto* sequence = reinterpret_cast<volatile LONG*>(&state.sequence);
    InterlockedExchange(sequence, 1);
    state.magic = natambio::telemetry::kMagic;
    state.abiVersion = natambio::telemetry::kAbiVersion;
    state.structureSize = static_cast<std::uint16_t>(sizeof(SharedRealtimeState));
    state.heartbeatMs = 0;
    state.processBlockCount = 0;
    state.overBudgetBlockCount = 0;
    state.maxBlockTimeUs = 0;
    state.averageBlockTimeUs = 0;
    state.peakLevel = 0.0f;
    state.cpuPercent = 0.0f;
    state.lastBlockSize = 0;
    state.reserved = 0;
    state.writerSessionId = 0;
    MemoryBarrier();
    InterlockedExchange(sequence, 0);
}

void initialiseLiveStereoState(SharedLiveStereoState& state) noexcept
{
    auto* sequence = reinterpret_cast<volatile LONG*>(&state.sequence);
    InterlockedExchange(sequence, 1);
    state.magic = natambio::telemetry::kLiveStereoMagic;
    state.abiVersion = natambio::telemetry::kLiveStereoAbiVersion;
    state.structureSize = static_cast<std::uint16_t>(sizeof(SharedLiveStereoState));
    state.flags = 0;
    state.heartbeatMs = 0;
    state.renderedSampleCount = 0;
    state.writerSessionId = 0;
    state.rmsLeft = 0.0f;
    state.rmsRight = 0.0f;
    state.peakLeft = 0.0f;
    state.peakRight = 0.0f;
    state.correlation = 0.0f;
    state.bypassDryMix = 0.0f;
    std::fill(std::begin(state.spectrumMid), std::end(state.spectrumMid), 0.0f);
    std::fill(std::begin(state.spectrumSide), std::end(state.spectrumSide), 0.0f);
    std::fill(std::begin(state.reserved), std::end(state.reserved), 0u);
    MemoryBarrier();
    InterlockedExchange(sequence, 0);
}

void initialiseNaePcaState(SharedNaePcaState& state) noexcept
{
    auto* sequence = reinterpret_cast<volatile LONG*>(&state.sequence);
    InterlockedExchange(sequence, 1);
    state.magic = natambio::telemetry::kNaePcaMagic;
    state.abiVersion = natambio::telemetry::kNaePcaAbiVersion;
    state.structureSize = static_cast<std::uint16_t>(sizeof(SharedNaePcaState));
    state.flags = 0;
    state.heartbeatMs = 0;
    state.generation = 0;
    state.writerSessionId = 0;
    state.covMidMid = 0.0f;
    state.covMidSide = 0.0f;
    state.covSideSide = 0.0f;
    state.eigenvaluePrimary = 0.0f;
    state.eigenvalueSecondary = 0.0f;
    state.principalMid = 1.0f;
    state.principalSide = 0.0f;
    state.windowSamples = 0;
    state.analysisSampleCount = 0;
    state.presentationSampleCount = 0;
    state.reserved = 0;
    MemoryBarrier();
    InterlockedExchange(sequence, 0);
}

void initialiseWriterLeaseState(SharedWriterLease& state) noexcept
{
    auto* sequence = reinterpret_cast<volatile LONG*>(&state.sequence);
    InterlockedExchange(sequence, 1);
    state.magic = natambio::telemetry::kWriterLeaseMagic;
    state.abiVersion = natambio::telemetry::kWriterLeaseAbiVersion;
    state.structureSize = static_cast<std::uint16_t>(sizeof(SharedWriterLease));
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&state.ownerProcessId), 0);
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&state.ownerSessionId), 0);
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&state.heartbeatMs), 0);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&state.ownerGeneration), 0);
    std::fill(std::begin(state.reserved), std::end(state.reserved), 0u);
    MemoryBarrier();
    InterlockedExchange(sequence, 2);
}

void initialiseWriterDirectory(SharedWriterDirectory& state) noexcept
{
    std::memset(&state, 0, sizeof(state));
    state.magic = natambio::telemetry::kWriterDirectoryMagic;
    state.abiVersion = natambio::telemetry::kWriterDirectoryAbiVersion;
    state.structureSize = static_cast<std::uint16_t>(sizeof(SharedWriterDirectory));
    state.slotCount = natambio::telemetry::kWriterDirectorySlots;
    MemoryBarrier();
}
#endif

bool validSpectrumBands(const std::array<float,
                        PluginProcessor::RealtimeVisualization::spectrumBandCount>& bands) noexcept
{
    return std::all_of(bands.begin(), bands.end(), [] (float value) {
        return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
    });
}

std::uint64_t makeLiveWriterSessionId()
{
    const auto uuidHash = static_cast<std::uint64_t>(juce::Uuid().toString().hashCode64());
    const auto timeHash = static_cast<std::uint64_t>(juce::Time::getHighResolutionTicks());
    const auto mixed = uuidHash ^ (timeHash + 0x9E3779B97F4A7C15ull + (uuidHash << 6) + (uuidHash >> 2));
    const auto positive = mixed & 0x7fffffffffffffffull;
    return positive != 0 ? positive : 1u;
}

float dbToLinearGain(float db) noexcept
{
    return std::pow(10.0f, db / 20.0f);
}

float onePoleCoeff(double sampleRate, float timeMs) noexcept
{
    const double tau = (static_cast<double>(timeMs) * 0.001) * std::max(1.0, sampleRate);
    return tau > 0.0
        ? std::clamp(static_cast<float>(1.0 - std::exp(-1.0 / tau)), 0.0001f, 1.0f)
        : 1.0f;
}

float finiteChannelPeak(const juce::AudioBuffer<float>& buffer, int channel, int numSamples) noexcept
{
    if (channel < 0 || channel >= buffer.getNumChannels() || numSamples <= 0)
        return 0.0f;

    const int safeSamples = std::min(numSamples, buffer.getNumSamples());
    const auto* samples = buffer.getReadPointer(channel);
    float peak = 0.0f;

    for (int sample = 0; sample < safeSamples; ++sample) {
        const float value = samples[sample];
        if (std::isfinite(value))
            peak = std::max(peak, std::abs(value));
    }

    return peak;
}
}

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                        .withInput("Input", juce::AudioChannelSet::stereo(), true)
                        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, juce::Identifier("Parameters"), PluginParameters::getParamLayout())
{
#if JUCE_WINDOWS
    telemetryEqapoOfflineControl = isEqualizerApoOfflineControlHost();
#endif
    telemetryInstanceId = juce::Uuid().toString().removeCharacters("{}-");
    telemetryMappingInstanceId = telemetryInstanceId;
    liveWriterSessionId.store(makeLiveWriterSessionId(), std::memory_order_relaxed);
    liveStereoMeter.prepare(48000.0);
    liveNaeSpectrum.prepare(48000.0);
    natambioProcessor = std::make_unique<NatAmbioStereoProcessor>(48000, 256);
    cacheParameterPointers();
    lastNatAmbioConfig = NatAmbioConfig::fromAPVTS(apvts, 48000.0, 256);
    publishRealtimeNatAmbioConfig(lastNatAmbioConfig.getConfig());
    registerParameterListeners();
    addListener(this);
    openSharedRealtimeState();
    startTimerHz(10);
}

PluginProcessor::~PluginProcessor()
{
    stopTimer();
    cancelXtcProcessorRebuilds();
    removeListener(this);
    unregisterParameterListeners();
    closeSharedRealtimeState();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    preparedForPlayback.store(false, std::memory_order_release);
    reportedTailSeconds.store(0.0, std::memory_order_release);
    cancelXtcProcessorRebuilds();
    preparedBlockSize.store(samplesPerBlock, std::memory_order_relaxed);
    {
        const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
        closeSharedRealtimeState();
        liveWriterSessionId.store(makeLiveWriterSessionId(), std::memory_order_release);
        telemetryWriterGeneration.store(makeTelemetryWriterGeneration(), std::memory_order_release);
        const bool telemetryWriterCandidate
            = !telemetryEditorInstance.load(std::memory_order_acquire);
        openSharedRealtimeState(telemetryWriterCandidate);
#if JUCE_WINDOWS
        for (int attempt = 0; telemetryWriterCandidate
             && !sharedRealtimeGlobalRendezvous.load(std::memory_order_acquire)
             && attempt < 4; ++attempt)
        {
            closeSharedRealtimeState();
            Sleep(5);
            openSharedRealtimeState(true);
        }
#endif
    }
    floatProcessScratch.setSize(2, std::max(1, samplesPerBlock), false, false, true);
    dryBypassScratch.setSize(2, std::max(1, samplesPerBlock), false, false, true);
    naeSpectrumScratch.setSize(2, std::max(1, samplesPerBlock), false, false, true);
    const int maxInternalBypassDelay = ICORRL * std::max(1, samplesPerBlock);
    dryBypassDelayBuffer.setSize(2, maxInternalBypassDelay + 1, false, true, true);
    dryBypassDelayBuffer.clear();
    dryBypassDelayWritePos = 0;
#if NATAMBIO_ENABLE_RT_DIAGNOSTICS
    processBlockCount.store(0, std::memory_order_relaxed);
    totalBlockTimeUs.store(0, std::memory_order_relaxed);
    maxBlockTimeUs.store(0, std::memory_order_relaxed);
    overBudgetBlockCount.store(0, std::memory_order_relaxed);
    smoothedCpuProportion.store(0.0f, std::memory_order_relaxed);
#endif
    lastObservedBlockSize.store(0, std::memory_order_relaxed);
    peakLevelLatch.reset();
    sharedPeakEnvelope = 0.0f;
    liveStereoMeter.prepare(sampleRate);
    liveNaeSpectrum.prepare(sampleRate);
    livePublishIntervalSamples = std::max(1, static_cast<int>(std::round(sampleRate / 120.0)));
    livePublishSampleAccumulator = 0;
    timestampedPcaGeneration = 0;
    timestampedPcaAnalysisSampleCount = 0;
    timestampedPcaPresentationSampleCount = 0;
    clearLocalLiveStereoState();
    realtimeNatAmbioConfig.store(nullptr, std::memory_order_release);
    realtimeConfigHazard.store(nullptr, std::memory_order_release);
    {
        const std::lock_guard<std::mutex> lock(realtimeConfigMutex);
        realtimeConfigOwners.clear();
        realtimeConfigOwners.reserve(3);
    }
    xtcRefreshDelayTicks.store(0, std::memory_order_release);
    naeWindowRefreshDelayTicks.store(0, std::memory_order_release);

    const auto loadParameter = [](const std::atomic<float>* parameter, float fallback) {
        return parameter != nullptr ? parameter->load(std::memory_order_relaxed) : fallback;
    };

    bypassDryMix = loadParameter(bypassParameter, PluginParameters::bypassDefault) > 0.5f ? 1.0f : 0.0f;
    bypassFadeStep = sampleRate > 0.0
        ? 1.0f / static_cast<float>(std::max(1.0, sampleRate * static_cast<double>(bypassTransitionMs) * 0.001))
        : 1.0f;
    outputTrimSmoothCoeff = onePoleCoeff(sampleRate, outputTrimSmoothingMs);
    outputTrimSmoothedGain = dbToLinearGain(loadParameter(outputTrimParameter, PluginParameters::outputTrimDefault));

    lastNatAmbioConfig = NatAmbioConfig::fromAPVTS(apvts, sampleRate, samplesPerBlock);

    natambioProcessor->prepare(static_cast<int>(sampleRate), samplesPerBlock);

#if NATAMBIO_ENABLE_NAE || NATAMBIO_ENABLE_XTC
    auto preparedConfig = lastNatAmbioConfig.getConfig();

    preparedConfig.nae_enabled = true;
    preparedConfig.xtc_enabled = true;

    if (preparedConfig.xtc_enabled)
        natambioProcessor->configureXtc(preparedConfig.xtc);

    lastNatAmbioConfig.getMutableConfig() = preparedConfig;
    publishRealtimeNatAmbioConfig(preparedConfig);
    preparedForPlayback.store(true, std::memory_order_release);
    setLatencySamples(natambioProcessor->getLatencySamples(preparedConfig));
#else
    preparedForPlayback.store(true, std::memory_order_release);
    setLatencySamples(0);
#endif
}

void PluginProcessor::releaseResources()
{
    preparedForPlayback.store(false, std::memory_order_release);
    {
        const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
        closeSharedRealtimeState();
        telemetryWriterGeneration.store(0, std::memory_order_release);
    }
    reset();
}

void PluginProcessor::reset()
{
    if (natambioProcessor != nullptr)
        natambioProcessor->reset();

    dryBypassDelayBuffer.clear();
    dryBypassScratch.clear();
    floatProcessScratch.clear();
    dryBypassDelayWritePos = 0;
    peakLevelLatch.reset();
    sharedPeakEnvelope = 0.0f;
    liveStereoMeter.reset();
    liveNaeSpectrum.reset();
    livePublishSampleAccumulator = 0;
    timestampedPcaGeneration = 0;
    timestampedPcaAnalysisSampleCount = 0;
    timestampedPcaPresentationSampleCount = 0;
    clearLocalLiveStereoState();
}

double PluginProcessor::getTailLengthSeconds() const
{
    return reportedTailSeconds.load(std::memory_order_acquire);
}

juce::AudioProcessorParameter* PluginProcessor::getBypassParameter() const
{
    return apvts.getParameter(PluginParameters::bypassID);
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    // NatAmbio is strictly a stereo spatial processor.
    // Accept any 2-in / 2-out layout (whether it's the "stereo" channel set
    // or a discrete 2-channel layout). This greatly improves compatibility
    // with hosts like foobar2000 that can propose non-exact channel set
    // objects during VST3 audio format negotiation.
    auto inLayout = layouts.getMainInputChannelSet();
    auto outLayout = layouts.getMainOutputChannelSet();
    
    if (inLayout != outLayout)
        return false;
    
    return inLayout.size() == 2;
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& /* midiMessages */)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamplesThisBlock = buffer.getNumSamples();
    const int preparedCapacity = std::max(1, preparedBlockSize.load(std::memory_order_relaxed));
    if (numSamplesThisBlock > preparedCapacity && buffer.getNumChannels() >= 2) {
        // Hosts occasionally exceed the block-size hint. Split the callback
        // into prepared-size views so bypass staging and the DSP core remain
        // allocation-free and semantically identical.
        int offset = 0;
        while (offset < numSamplesThisBlock) {
            const int chunk = std::min(preparedCapacity, numSamplesThisBlock - offset);
            float* channels[] = { buffer.getWritePointer(0) + offset,
                                  buffer.getWritePointer(1) + offset };
            juce::AudioBuffer<float> chunkBuffer(channels, 2, chunk);
            juce::MidiBuffer emptyMidi;
            processBlock(chunkBuffer, emptyMidi);
            offset += chunk;
        }
        for (int channel = 2; channel < buffer.getNumChannels(); ++channel)
            buffer.clear(channel, 0, numSamplesThisBlock);
        return;
    }
#if NATAMBIO_ENABLE_RT_DIAGNOSTICS
    const auto blockStartTicks = juce::Time::getHighResolutionTicks();
    const auto blockTimeHz = juce::Time::getHighResolutionTicksPerSecond();
    lastObservedBlockSize.store(numSamplesThisBlock, std::memory_order_relaxed);
#endif

    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    // Clear unused output channels
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, buffer.getNumSamples());

    const auto loadParameter = [](const std::atomic<float>* parameter, float fallback) {
        return parameter != nullptr ? parameter->load(std::memory_order_relaxed) : fallback;
    };

    const bool bypassFlag = loadParameter(bypassParameter, PluginParameters::bypassDefault) > 0.5f;
    const auto* realtimeConfig = acquireRealtimeNatAmbioConfig();
    NatAmbioStereoConfig automatedConfig;
    if (realtimeConfig != nullptr) {
        automatedConfig = *realtimeConfig;
        automatedConfig.nae.gain_main = naeFrontGainParameter != nullptr
            ? naeFrontGainParameter->load(std::memory_order_relaxed)
            : PluginParameters::naeFrontGainDefault;
        automatedConfig.nae.gain_amb = naeAmbienceGainParameter != nullptr
            ? naeAmbienceGainParameter->load(std::memory_order_relaxed)
            : PluginParameters::naeAmbienceGainDefault;
        // SYM compare is applied by the core together with its filter set.
        automatedConfig.nae.amb_balance_db = naeAmbienceBalanceParameter != nullptr
            ? naeAmbienceBalanceParameter->load(std::memory_order_relaxed)
            : PluginParameters::naeAmbienceBalanceDefault;
        automatedConfig.nae.main_balance_db = naeFrontBalanceParameter != nullptr
            ? naeFrontBalanceParameter->load(std::memory_order_relaxed)
            : PluginParameters::naeFrontBalanceDefault;
        realtimeConfig = &automatedConfig;
    }
    const bool needsDryForBypass = bypassFlag || bypassDryMix > 0.0f;
    const bool canBlendBypass = needsDryForBypass
        && buffer.getNumChannels() >= 2
        && dryBypassScratch.getNumChannels() >= 2
        && dryBypassScratch.getNumSamples() >= numSamplesThisBlock;

    processInternalBypassDelay(buffer, numSamplesThisBlock, canBlendBypass);

    // Default the analyser tap to the NAE input. The shared core overwrites it
    // with the latency-aligned post-NAE/pre-XTC signal whenever DSP runs.
    if (buffer.getNumChannels() >= 2
        && naeSpectrumScratch.getNumSamples() >= numSamplesThisBlock)
    {
        naeSpectrumScratch.copyFrom(0, 0, buffer, 0, 0, numSamplesThisBlock);
        naeSpectrumScratch.copyFrom(1, 0, buffer, 1, 0, numSamplesThisBlock);
    }

    // Keep the DSP path warm even while bypassed; the output crossfade below
    // decides how much processed signal reaches the host.
#if NATAMBIO_ENABLE_NAE || NATAMBIO_ENABLE_XTC
    // REALTIME-SAFE: parameter changes are prepared outside the audio callback.
    if (realtimeConfig != nullptr)
        natambioProcessor->processWithNaeTap(buffer, naeSpectrumScratch, *realtimeConfig);
#endif

    const auto naeSpectrumSnapshot = liveNaeSpectrum.process(
        naeSpectrumScratch.getNumChannels() > 0 ? naeSpectrumScratch.getReadPointer(0) : nullptr,
        naeSpectrumScratch.getNumChannels() > 1 ? naeSpectrumScratch.getReadPointer(1) : nullptr,
        numSamplesThisBlock);

    RealtimePcaVisualization pcaVisualization;
    pcaVisualization.writerSessionId = liveWriterSessionId.load(std::memory_order_relaxed);
    if (natambioProcessor != nullptr)
    {
        const auto pca = natambioProcessor->getNaePcaAnalysis();
        const auto representable = [] (double value) noexcept {
            return std::isfinite(value)
                && std::abs(value) <= static_cast<double>(std::numeric_limits<float>::max());
        };
        const bool payloadRepresentable = representable(pca.covMidMid)
            && representable(pca.covMidSide) && representable(pca.covSideSide)
            && representable(pca.eigenvaluePrimary) && representable(pca.eigenvalueSecondary)
            && representable(pca.principalMid) && representable(pca.principalSide);
        pcaVisualization.valid = pca.valid && payloadRepresentable;
        pcaVisualization.active = realtimeConfig != nullptr && realtimeConfig->nae_enabled;
        pcaVisualization.rearMode = pca.mode == NaeMode::Rear;
        pcaVisualization.generation = pca.generation;
        if (payloadRepresentable)
        {
            pcaVisualization.covMidMid = static_cast<float>(pca.covMidMid);
            pcaVisualization.covMidSide = static_cast<float>(pca.covMidSide);
            pcaVisualization.covSideSide = static_cast<float>(pca.covSideSide);
            pcaVisualization.eigenvaluePrimary = static_cast<float>(pca.eigenvaluePrimary);
            pcaVisualization.eigenvalueSecondary = static_cast<float>(pca.eigenvalueSecondary);
            pcaVisualization.principalMid = static_cast<float>(pca.principalMid);
            pcaVisualization.principalSide = static_cast<float>(pca.principalSide);
        }
        pcaVisualization.windowSamples = pca.windowSamples;
        if (pcaVisualization.valid)
            pcaVisualization.flags |= natambio::telemetry::naePcaValid;
        if (pcaVisualization.active)
            pcaVisualization.flags |= natambio::telemetry::naePcaActive;
        if (pcaVisualization.rearMode)
            pcaVisualization.flags |= natambio::telemetry::naePcaRear;
    }

    applySmoothedOutputTrim(buffer, numSamplesThisBlock);

    // Meter the processed path before bypass blending so the DSP visualization
    // stays stable while the host output crossfades between wet and dry.
    const auto leftPeak = finiteChannelPeak(buffer, 0, numSamplesThisBlock);
    const auto rightPeak = finiteChannelPeak(buffer, 1, numSamplesThisBlock);
    const float blockPeak = std::max(leftPeak, rightPeak);
    peakLevelLatch.registerPeak(blockPeak);

    // The cross-process editor is a read-only telemetry consumer and cannot
    // clear the in-process peak latch. Publish an audio-thread envelope instead:
    // instantaneous attack and a 20 dB/second release, slow enough for the UI
    // to observe even short host blocks without freezing at max-ever.
    const double meterSampleRate = getSampleRate();
    const float releaseGain = meterSampleRate > 0.0
        ? std::pow(10.0f, -static_cast<float>(numSamplesThisBlock / meterSampleRate))
        : 0.98f;
    const float boundedBlockPeak = std::min(blockPeak, RealtimePeakLatch::maximumMeterPeak());
    sharedPeakEnvelope = std::max(boundedBlockPeak, sharedPeakEnvelope * releaseGain);

    if (canBlendBypass)
        applyBypassCrossfade(buffer, numSamplesThisBlock, bypassFlag);
    else
        bypassDryMix = bypassFlag ? 1.0f : 0.0f;

    // The Radar's live layer represents the final stereo signal returned to
    // the host. The meter is fixed-state, allocation-free, and updates with
    // per-sample coefficients so host callback partitioning cannot change it.
    const auto liveMeterSnapshot = liveStereoMeter.process(
        buffer.getNumChannels() > 0 ? buffer.getReadPointer(0) : nullptr,
        buffer.getNumChannels() > 1 ? buffer.getReadPointer(1) : nullptr,
        numSamplesThisBlock);

    RealtimeVisualization liveVisualization;
    liveVisualization.valid = true;
    liveVisualization.writerSessionId = liveWriterSessionId.load(std::memory_order_relaxed);
    liveVisualization.renderedSampleCount = liveMeterSnapshot.renderedSampleCount;
    liveVisualization.rmsLeft = liveMeterSnapshot.rmsLeft;
    liveVisualization.rmsRight = liveMeterSnapshot.rmsRight;
    liveVisualization.peakLeft = liveMeterSnapshot.peakLeft;
    liveVisualization.peakRight = liveMeterSnapshot.peakRight;
    liveVisualization.correlation = liveMeterSnapshot.correlation;
    liveVisualization.bypassDryMix = std::clamp(bypassDryMix, 0.0f, 1.0f);
    liveVisualization.spectrumMid = naeSpectrumSnapshot.mid;
    liveVisualization.spectrumSide = naeSpectrumSnapshot.side;

    // The covariance describes a trailing input window, while NAE returns an
    // older, latency-aligned output block.  Timestamp the centre of that PCA
    // window on the output sample timeline.  The editor can then use the
    // already-existing DSP latency as visual look-ahead without delaying audio.
    if (pcaVisualization.valid && pcaVisualization.generation != 0)
    {
        if (pcaVisualization.generation != timestampedPcaGeneration)
        {
            timestampedPcaGeneration = pcaVisualization.generation;
            timestampedPcaAnalysisSampleCount = liveVisualization.renderedSampleCount;
            const int algorithmLatency = realtimeConfig != nullptr
                && natambioProcessor != nullptr
                    ? natambioProcessor->getLatencySamples(*realtimeConfig) : 0;
            timestampedPcaPresentationSampleCount
                = natambio::telemetry::pcaPresentationSample(
                    timestampedPcaAnalysisSampleCount,
                    algorithmLatency,
                    pcaVisualization.windowSamples);
        }
        pcaVisualization.analysisSampleCount = timestampedPcaAnalysisSampleCount;
        pcaVisualization.presentationSampleCount = timestampedPcaPresentationSampleCount;
    }
    if (liveMeterSnapshot.signalPresent)
        liveVisualization.flags |= natambio::telemetry::liveSignalPresent;
    if (liveVisualization.bypassDryMix >= 0.999f)
        liveVisualization.flags |= natambio::telemetry::liveFullyBypassed;
    else if (liveVisualization.bypassDryMix > 0.001f)
        liveVisualization.flags |= natambio::telemetry::liveBypassTransition;
    if (liveMeterSnapshot.telemetryClipped)
        liveVisualization.flags |= natambio::telemetry::liveTelemetryClipped;
    if (liveMeterSnapshot.sanitizedNonFinite)
        liveVisualization.flags |= natambio::telemetry::liveSanitizedNonFinite;

    livePublishSampleAccumulator += numSamplesThisBlock;
    const bool firstLiveSnapshot = numSamplesThisBlock > 0
        && liveVisualization.renderedSampleCount
            == static_cast<std::uint64_t>(numSamplesThisBlock);
    const bool shouldPublishLive = firstLiveSnapshot
        || livePublishSampleAccumulator >= livePublishIntervalSamples;
    if (shouldPublishLive)
    {
        livePublishSampleAccumulator %= livePublishIntervalSamples;
        publishLocalLiveStereoState(liveVisualization);
        publishLocalPcaState(pcaVisualization);
    }

#if NATAMBIO_ENABLE_RT_DIAGNOSTICS
    const auto elapsedTicks = juce::Time::getHighResolutionTicks() - blockStartTicks;
    const auto elapsedUs = static_cast<uint64_t>(
        (static_cast<double>(elapsedTicks) * 1000000.0) / static_cast<double>(blockTimeHz));

    processBlockCount.fetch_add(1, std::memory_order_relaxed);
    totalBlockTimeUs.fetch_add(elapsedUs, std::memory_order_relaxed);

    auto previousMax = maxBlockTimeUs.load(std::memory_order_relaxed);
    while (elapsedUs > previousMax
           && !maxBlockTimeUs.compare_exchange_weak(previousMax, elapsedUs,
                                                    std::memory_order_relaxed,
                                                    std::memory_order_relaxed)) {
    }

    const double sampleRate = getSampleRate();
    if (sampleRate > 0.0 && numSamplesThisBlock > 0) {
        const auto budgetUs = static_cast<uint64_t>(
            (static_cast<double>(numSamplesThisBlock) * 1000000.0) / sampleRate);
        if (elapsedUs > budgetUs)
            overBudgetBlockCount.fetch_add(1, std::memory_order_relaxed);

        if (budgetUs > 0) {
            const auto instantLoad = static_cast<float>(
                static_cast<double>(elapsedUs) / static_cast<double>(budgetUs));
            // A time-based 500 ms EMA keeps the readout equally calm for every
            // host block size instead of changing its behaviour per callback.
            constexpr double kCpuSmoothingSeconds = 0.5;
            const auto smoothing = static_cast<float>(1.0 - std::exp(
                -static_cast<double>(numSamplesThisBlock)
                    / (sampleRate * kCpuSmoothingSeconds)));
            const auto previous = smoothedCpuProportion.load(std::memory_order_relaxed);
            smoothedCpuProportion.store(instantLoad * smoothing + previous * (1.0f - smoothing),
                                        std::memory_order_relaxed);
        }
    }
#endif
    publishSharedRealtimeState(sharedPeakEnvelope,
                               liveMeterSnapshot.signalPresent,
                               shouldPublishLive ? &liveVisualization : nullptr,
                               shouldPublishLive ? &pcaVisualization : nullptr);
    releaseRealtimeNatAmbioConfig();
}

void PluginProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamplesThisBlock = buffer.getNumSamples();
    if (numSamplesThisBlock <= 0)
        return;

    const int capacity = std::max(1, floatProcessScratch.getNumSamples());
    const int channelsToCopy = std::min(2, buffer.getNumChannels());
    int offset = 0;
    while (offset < numSamplesThisBlock) {
        const int chunk = std::min(capacity, numSamplesThisBlock - offset);
        for (int channel = 0; channel < channelsToCopy; ++channel) {
            const auto* source = buffer.getReadPointer(channel) + offset;
            auto* target = floatProcessScratch.getWritePointer(channel);
            for (int sample = 0; sample < chunk; ++sample)
                target[sample] = static_cast<float>(source[sample]);
        }
        for (int channel = channelsToCopy; channel < 2; ++channel)
            floatProcessScratch.clear(channel, 0, chunk);

        float* channelData[] = { floatProcessScratch.getWritePointer(0),
                                 floatProcessScratch.getWritePointer(1) };
        juce::AudioBuffer<float> chunkBuffer(channelData, 2, chunk);
        processBlock(chunkBuffer, midiMessages);

        for (int channel = 0; channel < channelsToCopy; ++channel) {
            const auto* source = floatProcessScratch.getReadPointer(channel);
            auto* target = buffer.getWritePointer(channel) + offset;
            for (int sample = 0; sample < chunk; ++sample)
                target[sample] = static_cast<double>(source[sample]);
        }
        offset += chunk;
    }

    for (int channel = 2; channel < buffer.getNumChannels(); ++channel)
        buffer.clear(channel, 0, numSamplesThisBlock);
}

void PluginProcessor::applySmoothedOutputTrim(juce::AudioBuffer<float>& buffer, int numSamples)
{
    const int channels = std::min(2, buffer.getNumChannels());
    if (channels <= 0 || numSamples <= 0)
        return;

    const float outputTrimDb = outputTrimParameter != nullptr
        ? outputTrimParameter->load(std::memory_order_relaxed)
        : PluginParameters::outputTrimDefault;
    const float targetGain = dbToLinearGain(outputTrimDb);
    float gain = outputTrimSmoothedGain;

    float* left = buffer.getWritePointer(0);
    float* right = channels > 1 ? buffer.getWritePointer(1) : nullptr;

    for (int sample = 0; sample < numSamples; ++sample) {
        gain += outputTrimSmoothCoeff * (targetGain - gain);
        left[sample] *= gain;
        if (right != nullptr)
            right[sample] *= gain;
    }

    outputTrimSmoothedGain = gain;
}

void PluginProcessor::applyBypassCrossfade(juce::AudioBuffer<float>& buffer,
                                           int numSamples,
                                           bool targetBypassed)
{
    if (buffer.getNumChannels() < 2
        || dryBypassScratch.getNumChannels() < 2
        || dryBypassScratch.getNumSamples() < numSamples
        || numSamples <= 0) {
        bypassDryMix = targetBypassed ? 1.0f : 0.0f;
        return;
    }

    const float targetDryMix = targetBypassed ? 1.0f : 0.0f;
    float dryMix = bypassDryMix;

    auto* wetLeft = buffer.getWritePointer(0);
    auto* wetRight = buffer.getWritePointer(1);
    const auto* dryLeft = dryBypassScratch.getReadPointer(0);
    const auto* dryRight = dryBypassScratch.getReadPointer(1);

    for (int sample = 0; sample < numSamples; ++sample) {
        const float wetMix = 1.0f - dryMix;
        wetLeft[sample] = wetLeft[sample] * wetMix + dryLeft[sample] * dryMix;
        wetRight[sample] = wetRight[sample] * wetMix + dryRight[sample] * dryMix;

        if (dryMix < targetDryMix)
            dryMix = std::min(targetDryMix, dryMix + bypassFadeStep);
        else if (dryMix > targetDryMix)
            dryMix = std::max(targetDryMix, dryMix - bypassFadeStep);
    }

    bypassDryMix = dryMix;
}

void PluginProcessor::openSharedRealtimeState(bool createForWriter)
{
    const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
#if JUCE_WINDOWS
    if (telemetryInstanceId.isEmpty())
        return;
    createForWriter = createForWriter
        && !telemetryEditorInstance.load(std::memory_order_acquire);
    if (createForWriter)
        telemetryMappingInstanceId = telemetryInstanceId;
    if (telemetryMappingInstanceId.isEmpty())
        telemetryMappingInstanceId = telemetryInstanceId;

    telemetryMappingInstanceIdUtf8.fill('\0');
    const auto mappingIdUtf8 = telemetryMappingInstanceId.toRawUTF8();
    std::memcpy(telemetryMappingInstanceIdUtf8.data(), mappingIdUtf8,
                std::min(static_cast<size_t>(telemetryMappingInstanceId.getNumBytesAsUTF8()),
                         telemetryMappingInstanceIdUtf8.size() - 1));

    const auto mapPair = [&] (const juce::String& base,
                              size_t mappingSize,
                              auto& handles,
                              auto& states,
                              auto initialise,
                              auto isValid) {
        const juce::String names[] = { "Global\\" + base, "Local\\" + base };
        for (size_t i = 0; i < std::size(names); ++i)
        {
            bool created = false;
            HANDLE handle = OpenFileMappingW(createForWriter ? FILE_MAP_ALL_ACCESS : FILE_MAP_READ,
                                             FALSE, names[i].toWideCharPointer());
            if (handle == nullptr)
            {
                SECURITY_DESCRIPTOR descriptor {};
                SECURITY_ATTRIBUTES attributes {};
                attributes.nLength = sizeof(attributes);
                if (InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION)
                    && SetSecurityDescriptorDacl(&descriptor, TRUE, nullptr, FALSE))
                    attributes.lpSecurityDescriptor = &descriptor;
                SetLastError(ERROR_SUCCESS);
                handle = CreateFileMappingW(INVALID_HANDLE_VALUE, &attributes, PAGE_READWRITE, 0,
                                            static_cast<DWORD>(mappingSize),
                                            names[i].toWideCharPointer());
                created = handle != nullptr && GetLastError() != ERROR_ALREADY_EXISTS;
            }
            if (handle == nullptr)
                continue;

            const DWORD access = (createForWriter || created) ? FILE_MAP_ALL_ACCESS : FILE_MAP_READ;
            void* state = MapViewOfFile(handle, access, 0, 0, mappingSize);
            if (state == nullptr)
            {
                CloseHandle(handle);
                continue;
            }

            // CreateFileMapping designates exactly one initializer. A process
            // that races that initializer simply skips this namespace and the
            // existing non-RT retry reopens it; it never repairs a live map.
            if (created)
                initialise(state);
            else
            {
                const auto deadline = GetTickCount64() + 10u;
                while (!isValid(state) && GetTickCount64() < deadline)
                    Sleep(1);
                if (!isValid(state))
                {
                    UnmapViewOfFile(state);
                    CloseHandle(handle);
                    continue;
                }
            }

            // Editor-first mappings must be initialized while writable, then
            // immediately downgraded. The editor never writes through a view
            // retained by the component/processor instance.
            if (!createForWriter && created)
            {
                UnmapViewOfFile(state);
                state = MapViewOfFile(handle, FILE_MAP_READ, 0, 0, mappingSize);
                if (state == nullptr)
                {
                    CloseHandle(handle);
                    continue;
                }
            }

            handles[i] = handle;
            states[i] = state;
        }
    };

    const auto mappingId = telemetryMappingInstanceId;
    const juce::String diagnosticsBase = juce::String(NATAMBIO_TELEMETRY_PREFIX)
                                               + "RealtimeV2_" + mappingId;
    mapPair(diagnosticsBase,
            sizeof(SharedRealtimeState),
            sharedRealtimeHandles,
            sharedRealtimeStates,
            [] (void* state) { initialiseDiagnosticsState(*static_cast<SharedRealtimeState*>(state)); },
            [] (void* state) {
                return hasValidDiagnosticsHeader(*static_cast<SharedRealtimeState*>(state));
            });

    const juce::String liveStereoBase = juce::String(NATAMBIO_TELEMETRY_PREFIX)
                                              + "LiveStereoV5_" + mappingId;
    mapPair(liveStereoBase,
            sizeof(SharedLiveStereoState),
            sharedLiveStereoHandles,
            sharedLiveStereoStates,
            [] (void* state) { initialiseLiveStereoState(*static_cast<SharedLiveStereoState*>(state)); },
            [] (void* state) {
                return hasValidLiveStereoHeader(*static_cast<SharedLiveStereoState*>(state));
            });

    const juce::String naePcaBase = juce::String(NATAMBIO_TELEMETRY_PREFIX)
                                          + "NaePcaV3_" + mappingId;
    mapPair(naePcaBase,
            sizeof(SharedNaePcaState),
            sharedNaePcaHandles,
            sharedNaePcaStates,
            [] (void* state) { initialiseNaePcaState(*static_cast<SharedNaePcaState*>(state)); },
            [] (void* state) {
                return hasValidNaePcaHeader(*static_cast<SharedNaePcaState*>(state));
            });

    const juce::String writerLeaseBase = juce::String(NATAMBIO_TELEMETRY_PREFIX)
                                              + "WriterLeaseV2_" + mappingId;
    mapPair(writerLeaseBase,
            sizeof(SharedWriterLease),
            sharedWriterLeaseHandles,
            sharedWriterLeaseStates,
            [] (void* state) { initialiseWriterLeaseState(*static_cast<SharedWriterLease*>(state)); },
            [] (void* state) {
                return hasValidWriterLeaseHeader(*static_cast<SharedWriterLease*>(state));
            });

    const juce::String directoryBase = juce::String(NATAMBIO_TELEMETRY_PREFIX)
                                            + "WriterDirectoryV2";
    const juce::String directoryNames[] = { "Global\\" + directoryBase,
                                             "Local\\" + directoryBase };
    for (size_t i = 0; i < std::size(directoryNames); ++i)
    {
        bool created = false;
        HANDLE handle = OpenFileMappingW(createForWriter ? FILE_MAP_ALL_ACCESS : FILE_MAP_READ,
                                         FALSE, directoryNames[i].toWideCharPointer());
        if (handle == nullptr)
        {
            SECURITY_DESCRIPTOR descriptor {};
            SECURITY_ATTRIBUTES attributes {};
            attributes.nLength = sizeof(attributes);
            if (InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION)
                && SetSecurityDescriptorDacl(&descriptor, TRUE, nullptr, FALSE))
                attributes.lpSecurityDescriptor = &descriptor;
            SetLastError(ERROR_SUCCESS);
            handle = CreateFileMappingW(INVALID_HANDLE_VALUE, &attributes, PAGE_READWRITE, 0,
                                        static_cast<DWORD>(sizeof(SharedWriterDirectory)),
                                        directoryNames[i].toWideCharPointer());
            created = handle != nullptr && GetLastError() != ERROR_ALREADY_EXISTS;
        }
        if (handle == nullptr) continue;

        const DWORD access = (createForWriter || created) ? FILE_MAP_ALL_ACCESS : FILE_MAP_READ;
        void* view = MapViewOfFile(handle, access, 0, 0, sizeof(SharedWriterDirectory));
        if (view == nullptr)
        {
            CloseHandle(handle);
            continue;
        }
        auto* directory = static_cast<SharedWriterDirectory*>(view);
        if (created)
            initialiseWriterDirectory(*directory);
        else
        {
            const auto deadline = GetTickCount64() + 10u;
            while (!hasValidWriterDirectoryHeader(*directory)
                   && GetTickCount64() < deadline)
                Sleep(1);
            if (!hasValidWriterDirectoryHeader(*directory))
            {
                UnmapViewOfFile(view);
                CloseHandle(handle);
                continue;
            }
        }
        if (!createForWriter && created)
        {
            UnmapViewOfFile(view);
            view = MapViewOfFile(handle, FILE_MAP_READ, 0, 0, sizeof(SharedWriterDirectory));
            if (view == nullptr)
            {
                CloseHandle(handle);
                continue;
            }
        }
        sharedWriterDirectoryHandles[i] = handle;
        sharedWriterDirectoryStates[i] = view;
    }

    const auto hasPayloadBundle = [this] (size_t index) {
        return index < sharedRealtimeStates.size()
            && sharedRealtimeStates[index] != nullptr
            && sharedLiveStereoStates[index] != nullptr
            && sharedNaePcaStates[index] != nullptr
            && sharedWriterLeaseStates[index] != nullptr;
    };
    const bool hasGlobalRendezvous = hasPayloadBundle(0)
        && sharedWriterDirectoryStates[0] != nullptr
        && hasValidWriterDirectoryHeader(*static_cast<SharedWriterDirectory*>(
            sharedWriterDirectoryStates[0]));
    bool hasWritableNamespace = false;
    if (createForWriter)
    {
        for (size_t i = 0; i < sharedRealtimeStates.size(); ++i)
            hasWritableNamespace = hasWritableNamespace || hasPayloadBundle(i);
    }
    sharedRealtimeOwnedMask.store(0, std::memory_order_release);
    sharedRealtimeGlobalRendezvous.store(hasGlobalRendezvous, std::memory_order_release);
    sharedRealtimeWritable.store(hasWritableNamespace, std::memory_order_release);
#else
    (void) createForWriter;
#endif
}
void PluginProcessor::closeSharedRealtimeState()
{
    const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
    // seq_cst on both sides of the writable/publisher handshake: each side
    // writes one flag and then reads the other (store-buffer pattern), which
    // acquire/release alone does not order.
    const bool wasWritable = sharedRealtimeWritable.exchange(false, std::memory_order_seq_cst);
#if ! JUCE_WINDOWS
    (void) wasWritable;
#endif
    sharedRealtimeGlobalRendezvous.store(false, std::memory_order_release);
    sharedRealtimeOwnedMask.store(0, std::memory_order_release);
#if JUCE_WINDOWS
    // The audio callback may already have passed its writer check. Prevent a
    // mapped view from being unmapped underneath that in-flight publication.
    while (sharedRealtimePublishers.load(std::memory_order_seq_cst) != 0)
        juce::Thread::yield();
    // No publisher is in flight and none can start until the next open.
    sharedSequenceLockWatches = {};

    const auto session = liveWriterSessionId.load(std::memory_order_relaxed);
    const auto generation = telemetryWriterGeneration.load(std::memory_order_relaxed);
    const auto processId = static_cast<std::uint32_t>(GetCurrentProcessId());
    if (wasWritable)
    {
        for (auto* view : sharedWriterLeaseStates)
        {
            auto* lease = static_cast<SharedWriterLease*>(view);
            if (lease == nullptr) continue;
            LONG even = 0;
            if (lockSequenceForTeardown(lease->sequence, even))
            {
                if (hasValidWriterLeaseHeader(*lease)
                    && static_cast<std::uint64_t>(lease->ownerSessionId) == session
                    && lease->ownerProcessId == processId
                    && lease->ownerGeneration == generation)
                {
                    lease->ownerSessionId = 0;
                    lease->heartbeatMs = 0;
                    lease->ownerProcessId = 0;
                    lease->ownerGeneration = 0;
                    lease->reserved[0] = 0;
                }
                unlockSequence(lease->sequence, even);
            }
        }

        for (size_t namespaceIndex = 0;
             namespaceIndex < sharedWriterDirectoryStates.size(); ++namespaceIndex)
        {
            auto* directory = static_cast<SharedWriterDirectory*>(
                sharedWriterDirectoryStates[namespaceIndex]);
            if (directory == nullptr || !hasValidWriterDirectoryHeader(*directory))
                continue;
            LONG directoryEven = 0;
            if (lockSequenceForTeardown(directory->registrySequence, directoryEven))
            {
                for (std::uint32_t i = 0; i < directory->slotCount; ++i)
                {
                    auto& slot = directory->slots[i];
                    if (slot.occupied == 0 || slot.writerSessionId != session)
                        continue;
                    LONG slotEven = 0;
                    if (!tryLockSequence(slot.sequence, slotEven))
                        continue;
                    if (slot.occupied != 0 && slot.writerSessionId == session)
                    {
                        slot.heartbeatMs = 0;
                        slot.writerSessionId = 0;
                        std::memset(slot.instanceId, 0, sizeof(slot.instanceId));
                        slot.flags = 0;
                        slot.ownerProcessId = 0;
                        slot.ownerGeneration = 0;
                        slot.reserved = 0;
                        InterlockedExchange(reinterpret_cast<volatile LONG*>(&slot.occupied), 0);
                    }
                    unlockSequence(slot.sequence, slotEven);
                }
                unlockSequence(directory->registrySequence, directoryEven);
            }
        }
    }
    sharedWriterDirectorySlots.fill(-1);
    for (size_t i = 0; i < sharedRealtimeStates.size(); ++i) {
        if (sharedRealtimeStates[i] != nullptr) UnmapViewOfFile(sharedRealtimeStates[i]);
        if (sharedRealtimeHandles[i] != nullptr) CloseHandle(static_cast<HANDLE>(sharedRealtimeHandles[i]));
        sharedRealtimeStates[i] = nullptr; sharedRealtimeHandles[i] = nullptr;

        if (sharedLiveStereoStates[i] != nullptr) UnmapViewOfFile(sharedLiveStereoStates[i]);
        if (sharedLiveStereoHandles[i] != nullptr) CloseHandle(static_cast<HANDLE>(sharedLiveStereoHandles[i]));
        sharedLiveStereoStates[i] = nullptr; sharedLiveStereoHandles[i] = nullptr;

        if (sharedNaePcaStates[i] != nullptr) UnmapViewOfFile(sharedNaePcaStates[i]);
        if (sharedNaePcaHandles[i] != nullptr) CloseHandle(static_cast<HANDLE>(sharedNaePcaHandles[i]));
        sharedNaePcaStates[i] = nullptr; sharedNaePcaHandles[i] = nullptr;

        if (sharedWriterLeaseStates[i] != nullptr) UnmapViewOfFile(sharedWriterLeaseStates[i]);
        if (sharedWriterLeaseHandles[i] != nullptr) CloseHandle(static_cast<HANDLE>(sharedWriterLeaseHandles[i]));
        sharedWriterLeaseStates[i] = nullptr; sharedWriterLeaseHandles[i] = nullptr;

        if (sharedWriterDirectoryStates[i] != nullptr) UnmapViewOfFile(sharedWriterDirectoryStates[i]);
        if (sharedWriterDirectoryHandles[i] != nullptr) CloseHandle(static_cast<HANDLE>(sharedWriterDirectoryHandles[i]));
        sharedWriterDirectoryStates[i] = nullptr; sharedWriterDirectoryHandles[i] = nullptr;
    }
#endif
}

void PluginProcessor::publishLocalLiveStereoState(
    const RealtimeVisualization& visualization) noexcept
{
    localLiveStereoSequence.fetch_add(1, std::memory_order_acq_rel);
    localLiveRmsLeft.store(visualization.rmsLeft, std::memory_order_relaxed);
    localLiveRmsRight.store(visualization.rmsRight, std::memory_order_relaxed);
    localLivePeakLeft.store(visualization.peakLeft, std::memory_order_relaxed);
    localLivePeakRight.store(visualization.peakRight, std::memory_order_relaxed);
    localLiveCorrelation.store(visualization.correlation, std::memory_order_relaxed);
    localLiveBypassDryMix.store(visualization.bypassDryMix, std::memory_order_relaxed);
    for (size_t i = 0; i < visualization.spectrumMid.size(); ++i)
    {
        localSpectrumMid[i].store(visualization.spectrumMid[i], std::memory_order_relaxed);
        localSpectrumSide[i].store(visualization.spectrumSide[i], std::memory_order_relaxed);
    }
    localLiveFlags.store(visualization.flags, std::memory_order_relaxed);
    localLiveRenderedSampleCount.store(visualization.renderedSampleCount, std::memory_order_relaxed);
    liveWriterSessionId.store(visualization.writerSessionId, std::memory_order_relaxed);
    localLiveStereoSequence.fetch_add(1, std::memory_order_release);
}

void PluginProcessor::publishLocalPcaState(
    const RealtimePcaVisualization& visualization) noexcept
{
    localPcaSequence.fetch_add(1, std::memory_order_acq_rel);
    localPcaGeneration.store(visualization.generation, std::memory_order_relaxed);
    localPcaWriterSessionId.store(visualization.writerSessionId, std::memory_order_relaxed);
    localPcaAnalysisSampleCount.store(visualization.analysisSampleCount, std::memory_order_relaxed);
    localPcaPresentationSampleCount.store(visualization.presentationSampleCount,
                                          std::memory_order_relaxed);
    localPcaCovMidMid.store(visualization.covMidMid, std::memory_order_relaxed);
    localPcaCovMidSide.store(visualization.covMidSide, std::memory_order_relaxed);
    localPcaCovSideSide.store(visualization.covSideSide, std::memory_order_relaxed);
    localPcaEigenPrimary.store(visualization.eigenvaluePrimary, std::memory_order_relaxed);
    localPcaEigenSecondary.store(visualization.eigenvalueSecondary, std::memory_order_relaxed);
    localPcaPrincipalMid.store(visualization.principalMid, std::memory_order_relaxed);
    localPcaPrincipalSide.store(visualization.principalSide, std::memory_order_relaxed);
    localPcaWindowSamples.store(visualization.windowSamples, std::memory_order_relaxed);
    localPcaFlags.store(visualization.flags, std::memory_order_relaxed);
    localPcaSequence.fetch_add(1, std::memory_order_release);
}

void PluginProcessor::clearLocalLiveStereoState() noexcept
{
    RealtimeVisualization empty;
    empty.writerSessionId = liveWriterSessionId.load(std::memory_order_relaxed);
    publishLocalLiveStereoState(empty);

    RealtimePcaVisualization emptyPca;
    emptyPca.writerSessionId = empty.writerSessionId;
    publishLocalPcaState(emptyPca);
}

PluginProcessor::SharedWriterLeaseStatus PluginProcessor::readSharedWriterLease(
    size_t index,
    std::uint64_t now,
    std::uint64_t& ownerSessionId,
    std::uint32_t& ownerProcessId,
    std::uint32_t& ownerGeneration) const noexcept
{
#if JUCE_WINDOWS
    if (index >= sharedWriterLeaseStates.size())
        return SharedWriterLeaseStatus::unavailable;
    auto* lease = static_cast<SharedWriterLease*>(sharedWriterLeaseStates[index]);
    if (lease == nullptr)
        return SharedWriterLeaseStatus::unavailable;
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        const LONG first = lease->sequence;
        MemoryBarrier();
        if ((first & 1) != 0)
            continue;
        const auto magic = lease->magic;
        const auto abiVersion = lease->abiVersion;
        const auto structureSize = lease->structureSize;
        const auto session = static_cast<std::uint64_t>(lease->ownerSessionId);
        const auto heartbeat = static_cast<std::uint64_t>(lease->heartbeatMs);
        const auto processId = lease->ownerProcessId;
        const auto generation = lease->ownerGeneration;
        MemoryBarrier();
        const LONG last = lease->sequence;
        if (first != last || (last & 1) != 0)
            continue;
        if (magic != natambio::telemetry::kWriterLeaseMagic
            || abiVersion != natambio::telemetry::kWriterLeaseAbiVersion
            || structureSize != sizeof(SharedWriterLease))
            return SharedWriterLeaseStatus::unavailable;
        if (session == 0 || processId == 0 || generation == 0
            || isStaleWriterLeaseHeartbeat(heartbeat, now))
            return SharedWriterLeaseStatus::inactive;
        ownerSessionId = session;
        ownerProcessId = processId;
        ownerGeneration = generation;
        return SharedWriterLeaseStatus::active;
    }
#else
    (void) index;
    (void) now;
    (void) ownerSessionId;
    (void) ownerProcessId;
    (void) ownerGeneration;
    return SharedWriterLeaseStatus::unavailable;
#endif
    return SharedWriterLeaseStatus::busy;
}

void PluginProcessor::publishSharedWriterDirectory(size_t index, std::uint64_t now,
                                                   bool signalPresent) noexcept
{
#if JUCE_WINDOWS
    if (index >= sharedWriterDirectoryStates.size())
        return;
    auto* directory = static_cast<SharedWriterDirectory*>(sharedWriterDirectoryStates[index]);
    if (directory == nullptr || !hasValidWriterDirectoryHeader(*directory))
        return;

    auto& lockWatches = sharedSequenceLockWatches[index];
    LONG directoryEven = 0;
    if (!tryLockSequenceRecovering(directory->registrySequence, directoryEven,
                                   lockWatches[directoryLockSite], now))
        return;

    int selected = -1;
    int reusable = -1;
    for (std::uint32_t i = 0; i < directory->slotCount; ++i)
    {
        const auto& slot = directory->slots[i];
        if (slot.occupied != 0
            && std::memcmp(slot.instanceId, telemetryMappingInstanceIdUtf8.data(),
                           telemetryMappingInstanceIdUtf8.size()) == 0)
        {
            selected = static_cast<int>(i);
            break;
        }
        if (reusable < 0
            && (slot.occupied == 0 || isStaleHeartbeat(slot.heartbeatMs, now)))
            reusable = static_cast<int>(i);
    }
    if (selected < 0)
        selected = reusable;

    if (selected >= 0)
    {
        auto& slot = directory->slots[static_cast<size_t>(selected)];
        LONG slotEven = 0;
        if (tryLockSequenceRecovering(slot.sequence, slotEven,
                                      lockWatches[directorySlotLockSite], now))
        {
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&slot.occupied), 1);
            slot.heartbeatMs = now;
            slot.writerSessionId = liveWriterSessionId.load(std::memory_order_relaxed);
            std::memcpy(slot.instanceId, telemetryMappingInstanceIdUtf8.data(),
                        telemetryMappingInstanceIdUtf8.size());
            slot.flags = natambio::telemetry::writerDirectorySlotActive
                | (signalPresent
                       ? natambio::telemetry::writerDirectorySlotSignalPresent
                       : 0u);
            slot.ownerProcessId = static_cast<std::uint32_t>(GetCurrentProcessId());
            slot.ownerGeneration = telemetryWriterGeneration.load(std::memory_order_relaxed);
            slot.reserved = 0;
            unlockSequence(slot.sequence, slotEven);
            sharedWriterDirectorySlots[index] = selected;
        }
    }
    unlockSequence(directory->registrySequence, directoryEven);
#else
    (void) index;
    (void) now;
    (void) signalPresent;
#endif
}

void PluginProcessor::publishSharedRealtimeState(
    float peakLevel,
    bool signalPresent,
    const RealtimeVisualization* visualization,
    const RealtimePcaVisualization* pcaVisualization) noexcept
{
#if JUCE_WINDOWS
    // Reader/editor instances retain FILE_MAP_READ views. The writable gate is
    // checked on both sides of the publisher count so close() can drain safely.
    if (!sharedRealtimeWritable.load(std::memory_order_acquire)
        || telemetryEditorInstance.load(std::memory_order_acquire))
        return;

    sharedRealtimePublishers.fetch_add(1, std::memory_order_seq_cst);
    if (!sharedRealtimeWritable.load(std::memory_order_seq_cst)
        || telemetryEditorInstance.load(std::memory_order_acquire))
    {
        sharedRealtimePublishers.fetch_sub(1, std::memory_order_release);
        return;
    }

    RealtimeDiagnostics diagnostics;
#if NATAMBIO_ENABLE_RT_DIAGNOSTICS
    diagnostics.processBlockCount = processBlockCount.load(std::memory_order_relaxed);
    diagnostics.maxBlockTimeUs = maxBlockTimeUs.load(std::memory_order_relaxed);
    diagnostics.overBudgetBlockCount = overBudgetBlockCount.load(std::memory_order_relaxed);
    diagnostics.lastBlockSize = lastObservedBlockSize.load(std::memory_order_relaxed);
    const auto totalUs = totalBlockTimeUs.load(std::memory_order_relaxed);
    diagnostics.averageBlockTimeUs = diagnostics.processBlockCount > 0
        ? totalUs / diagnostics.processBlockCount : 0;
    diagnostics.smoothedCpuPercent = smoothedCpuProportion.load(std::memory_order_relaxed) * 100.0f;
#endif
    const auto now = static_cast<std::uint64_t>(GetTickCount64());
    const auto session = liveWriterSessionId.load(std::memory_order_relaxed);
    const auto generation = telemetryWriterGeneration.load(std::memory_order_relaxed);
    const auto processId = static_cast<std::uint32_t>(GetCurrentProcessId());
    const float boundedPeak = std::clamp(std::isfinite(peakLevel) ? peakLevel : 0.0f,
                                         0.0f, RealtimePeakLatch::maximumMeterPeak());
    std::uint32_t ownedMask = 0;

    for (size_t index = 0; index < sharedWriterLeaseStates.size(); ++index)
    {
        auto* lease = static_cast<SharedWriterLease*>(sharedWriterLeaseStates[index]);
        auto* diagnosticsState = static_cast<SharedRealtimeState*>(sharedRealtimeStates[index]);
        auto* liveState = static_cast<SharedLiveStereoState*>(sharedLiveStereoStates[index]);
        auto* pcaState = static_cast<SharedNaePcaState*>(sharedNaePcaStates[index]);
        if (lease == nullptr || diagnosticsState == nullptr
            || liveState == nullptr || pcaState == nullptr
            || session == 0 || generation == 0)
            continue;

        auto& lockWatches = sharedSequenceLockWatches[index];
        LONG leaseEven = 0;
        if (!tryLockSequenceRecovering(lease->sequence, leaseEven,
                                       lockWatches[leaseLockSite], now))
            continue;
        if (!hasValidWriterLeaseHeader(*lease))
        {
            unlockSequence(lease->sequence, leaseEven);
            continue;
        }

        const auto ownerSession = static_cast<std::uint64_t>(lease->ownerSessionId);
        const auto ownerHeartbeat = static_cast<std::uint64_t>(lease->heartbeatMs);
        const auto ownerProcess = lease->ownerProcessId;
        const auto ownerGeneration = lease->ownerGeneration;
        const auto ownerFlags = lease->reserved[0];
        const bool ownerSignalPresent
            = (ownerFlags & natambio::telemetry::writerLeaseSignalPresent) != 0;
        const bool exactOwner = ownerSession == session
            && ownerProcess == processId && ownerGeneration == generation;
        const bool newerSameProcessGeneration = ownerSession != 0
            && ownerProcess == processId
            && static_cast<std::int32_t>(generation - ownerGeneration) > 0;
        const bool signalPreemptsSilentOwner = ownerSession != 0
            && signalPresent && !ownerSignalPresent;
        const bool staleOwner = ownerSession != 0
            && isStaleWriterLeaseHeartbeat(ownerHeartbeat, now);
        const bool mayOwn = exactOwner || ownerSession == 0
            || signalPreemptsSilentOwner
            || (newerSameProcessGeneration
                && (signalPresent || !ownerSignalPresent))
            || staleOwner;
        if (!mayOwn)
        {
            unlockSequence(lease->sequence, leaseEven);
            continue;
        }

        lease->ownerSessionId = static_cast<std::int64_t>(session);
        lease->heartbeatMs = static_cast<std::int64_t>(now);
        lease->ownerProcessId = processId;
        lease->ownerGeneration = generation;
        lease->reserved[0] = signalPresent
            ? natambio::telemetry::writerLeaseSignalPresent : 0u;

        LONG payloadEven = 0;
        if (tryLockSequenceRecovering(diagnosticsState->sequence, payloadEven,
                                      lockWatches[diagnosticsLockSite], now))
        {
            diagnosticsState->heartbeatMs = now;
            diagnosticsState->processBlockCount = diagnostics.processBlockCount;
            diagnosticsState->maxBlockTimeUs = diagnostics.maxBlockTimeUs;
            diagnosticsState->averageBlockTimeUs = diagnostics.averageBlockTimeUs;
            diagnosticsState->overBudgetBlockCount = diagnostics.overBudgetBlockCount;
            diagnosticsState->cpuPercent = diagnostics.smoothedCpuPercent;
            diagnosticsState->peakLevel = boundedPeak;
            diagnosticsState->lastBlockSize = diagnostics.lastBlockSize;
            diagnosticsState->writerSessionId = session;
            unlockSequence(diagnosticsState->sequence, payloadEven);
        }

        if (visualization != nullptr
            && tryLockSequenceRecovering(liveState->sequence, payloadEven,
                                         lockWatches[liveLockSite], now))
        {
            liveState->flags = visualization->flags;
            liveState->heartbeatMs = now;
            liveState->renderedSampleCount = visualization->renderedSampleCount;
            liveState->writerSessionId = session;
            liveState->rmsLeft = visualization->rmsLeft;
            liveState->rmsRight = visualization->rmsRight;
            liveState->peakLeft = visualization->peakLeft;
            liveState->peakRight = visualization->peakRight;
            liveState->correlation = visualization->correlation;
            liveState->bypassDryMix = visualization->bypassDryMix;
            std::copy(visualization->spectrumMid.begin(), visualization->spectrumMid.end(),
                      std::begin(liveState->spectrumMid));
            std::copy(visualization->spectrumSide.begin(), visualization->spectrumSide.end(),
                      std::begin(liveState->spectrumSide));
            unlockSequence(liveState->sequence, payloadEven);
        }
        if (pcaVisualization != nullptr
            && tryLockSequenceRecovering(pcaState->sequence, payloadEven,
                                         lockWatches[pcaLockSite], now))
        {
            pcaState->flags = pcaVisualization->flags;
            pcaState->heartbeatMs = now;
            pcaState->generation = pcaVisualization->generation;
            pcaState->writerSessionId = session;
            pcaState->analysisSampleCount = pcaVisualization->analysisSampleCount;
            pcaState->presentationSampleCount = pcaVisualization->presentationSampleCount;
            pcaState->covMidMid = pcaVisualization->covMidMid;
            pcaState->covMidSide = pcaVisualization->covMidSide;
            pcaState->covSideSide = pcaVisualization->covSideSide;
            pcaState->eigenvaluePrimary = pcaVisualization->eigenvaluePrimary;
            pcaState->eigenvalueSecondary = pcaVisualization->eigenvalueSecondary;
            pcaState->principalMid = pcaVisualization->principalMid;
            pcaState->principalSide = pcaVisualization->principalSide;
            pcaState->windowSamples = pcaVisualization->windowSamples;
            unlockSequence(pcaState->sequence, payloadEven);
        }

        publishSharedWriterDirectory(index, now, signalPresent);
        ownedMask |= (1u << static_cast<unsigned int>(index));
        unlockSequence(lease->sequence, leaseEven);
    }

    sharedRealtimeOwnedMask.store(ownedMask, std::memory_order_release);
    sharedRealtimePublishers.fetch_sub(1, std::memory_order_release);
#else
    (void) peakLevel;
    (void) signalPresent;
    (void) visualization;
    (void) pcaVisualization;
#endif
}

bool PluginProcessor::readSharedRealtimeState(RealtimeDiagnostics& diagnostics, float& peakLevel) const noexcept
{
    const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
#if JUCE_WINDOWS
    const auto now = GetTickCount64();
    for (size_t index = 0; index < sharedRealtimeStates.size(); ++index) {
        std::uint64_t leaseSession = 0;
        std::uint32_t leaseProcess = 0;
        std::uint32_t leaseGeneration = 0;
        const auto leaseStatus = readSharedWriterLease(
            index, now, leaseSession, leaseProcess, leaseGeneration);
        if (leaseStatus == SharedWriterLeaseStatus::busy)
            return false;
        if (leaseStatus != SharedWriterLeaseStatus::active)
            continue;
        auto* state = static_cast<SharedRealtimeState*>(sharedRealtimeStates[index]);
        if (state == nullptr) return false;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            const LONG first = state->sequence;
            MemoryBarrier();
            if ((first & 1) != 0) continue;
            const auto magic = state->magic;
            const auto abiVersion = state->abiVersion;
            const auto structureSize = state->structureSize;
            const auto heartbeat = state->heartbeatMs;
            const auto payloadSession = state->writerSessionId;
            RealtimeDiagnostics copy { state->processBlockCount, state->maxBlockTimeUs, state->averageBlockTimeUs,
                                       state->cpuPercent, state->overBudgetBlockCount, state->lastBlockSize };
            const float copiedPeak = state->peakLevel;
            MemoryBarrier();
            const LONG last = state->sequence;
            if (first != last || (last & 1) != 0) continue;
            if (magic != natambio::telemetry::kMagic
                || abiVersion != natambio::telemetry::kAbiVersion
                || structureSize != sizeof(SharedRealtimeState)
                || isStaleHeartbeat(heartbeat, now)
                || payloadSession != leaseSession
                || !std::isfinite(copiedPeak)
                || !std::isfinite(copy.smoothedCpuPercent))
                continue;
            std::uint64_t confirmedSession = 0;
            std::uint32_t confirmedProcess = 0;
            std::uint32_t confirmedGeneration = 0;
            if (readSharedWriterLease(index, now, confirmedSession,
                                      confirmedProcess, confirmedGeneration)
                    != SharedWriterLeaseStatus::active
                || confirmedSession != leaseSession
                || confirmedProcess != leaseProcess
                || confirmedGeneration != leaseGeneration)
                continue;
            diagnostics = copy;
            peakLevel = std::clamp(copiedPeak, 0.0f, RealtimePeakLatch::maximumMeterPeak());
            return true;
        }
        return false;
    }
#else
    (void) diagnostics;
    (void) peakLevel;
#endif
    return false;
}

bool PluginProcessor::readSharedLiveStereoState(
    RealtimeVisualization& visualization) const noexcept
{
    const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
#if JUCE_WINDOWS
    const auto now = GetTickCount64();
    for (size_t index = 0; index < sharedLiveStereoStates.size(); ++index)
    {
        std::uint64_t leaseSession = 0;
        std::uint32_t leaseProcess = 0;
        std::uint32_t leaseGeneration = 0;
        const auto leaseStatus = readSharedWriterLease(
            index, now, leaseSession, leaseProcess, leaseGeneration);
        if (leaseStatus == SharedWriterLeaseStatus::busy)
            return false;
        if (leaseStatus != SharedWriterLeaseStatus::active)
            continue;
        auto* state = static_cast<SharedLiveStereoState*>(sharedLiveStereoStates[index]);
        if (state == nullptr) return false;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            const LONG first = state->sequence;
            MemoryBarrier();
            if ((first & 1) != 0) continue;

            const auto magic = state->magic;
            const auto abiVersion = state->abiVersion;
            const auto structureSize = state->structureSize;
            const auto heartbeat = state->heartbeatMs;
            RealtimeVisualization copy;
            copy.writerSessionId = state->writerSessionId;
            copy.renderedSampleCount = state->renderedSampleCount;
            copy.rmsLeft = state->rmsLeft;
            copy.rmsRight = state->rmsRight;
            copy.peakLeft = state->peakLeft;
            copy.peakRight = state->peakRight;
            copy.correlation = state->correlation;
            copy.bypassDryMix = state->bypassDryMix;
            std::copy(std::begin(state->spectrumMid), std::end(state->spectrumMid),
                      copy.spectrumMid.begin());
            std::copy(std::begin(state->spectrumSide), std::end(state->spectrumSide),
                      copy.spectrumSide.begin());
            copy.flags = state->flags;
            MemoryBarrier();
            const LONG last = state->sequence;
            if (first != last || (last & 1) != 0) continue;

            const auto amplitudeValid = [] (float value) {
                return std::isfinite(value) && value >= 0.0f
                    && value <= RealtimePeakLatch::maximumMeterPeak();
            };
            if (magic != natambio::telemetry::kLiveStereoMagic
                || abiVersion != natambio::telemetry::kLiveStereoAbiVersion
                || structureSize != sizeof(SharedLiveStereoState)
                || isStaleHeartbeat(heartbeat, now)
                || copy.writerSessionId != leaseSession || copy.renderedSampleCount == 0
                || !amplitudeValid(copy.rmsLeft) || !amplitudeValid(copy.rmsRight)
                || !amplitudeValid(copy.peakLeft) || !amplitudeValid(copy.peakRight)
                || !std::isfinite(copy.correlation)
                || copy.correlation < -1.0f || copy.correlation > 1.0f
                || !std::isfinite(copy.bypassDryMix)
                || copy.bypassDryMix < 0.0f || copy.bypassDryMix > 1.0f
                || !validSpectrumBands(copy.spectrumMid)
                || !validSpectrumBands(copy.spectrumSide)
                || (copy.flags & ~natambio::telemetry::kKnownLiveStereoFlags) != 0)
                continue;

            std::uint64_t confirmedSession = 0;
            std::uint32_t confirmedProcess = 0;
            std::uint32_t confirmedGeneration = 0;
            if (readSharedWriterLease(index, now, confirmedSession,
                                      confirmedProcess, confirmedGeneration)
                    != SharedWriterLeaseStatus::active
                || confirmedSession != leaseSession
                || confirmedProcess != leaseProcess
                || confirmedGeneration != leaseGeneration)
                continue;

            copy.valid = true;
            visualization = copy;
            return true;
        }
        return false;
    }
#else
    (void) visualization;
#endif
    return false;
}

bool PluginProcessor::readSharedPcaState(
    RealtimePcaVisualization& visualization) const noexcept
{
    const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
#if JUCE_WINDOWS
    const auto now = GetTickCount64();
    for (size_t index = 0; index < sharedNaePcaStates.size(); ++index)
    {
        std::uint64_t leaseSession = 0;
        std::uint32_t leaseProcess = 0;
        std::uint32_t leaseGeneration = 0;
        const auto leaseStatus = readSharedWriterLease(
            index, now, leaseSession, leaseProcess, leaseGeneration);
        if (leaseStatus == SharedWriterLeaseStatus::busy)
            return false;
        if (leaseStatus != SharedWriterLeaseStatus::active)
            continue;
        auto* state = static_cast<SharedNaePcaState*>(sharedNaePcaStates[index]);
        if (state == nullptr) return false;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            const LONG first = state->sequence;
            MemoryBarrier();
            if ((first & 1) != 0) continue;

            const auto magic = state->magic;
            const auto abiVersion = state->abiVersion;
            const auto structureSize = state->structureSize;
            const auto heartbeat = state->heartbeatMs;
            RealtimePcaVisualization copy;
            copy.flags = state->flags;
            copy.writerSessionId = state->writerSessionId;
            copy.generation = state->generation;
            copy.analysisSampleCount = state->analysisSampleCount;
            copy.presentationSampleCount = state->presentationSampleCount;
            copy.covMidMid = state->covMidMid;
            copy.covMidSide = state->covMidSide;
            copy.covSideSide = state->covSideSide;
            copy.eigenvaluePrimary = state->eigenvaluePrimary;
            copy.eigenvalueSecondary = state->eigenvalueSecondary;
            copy.principalMid = state->principalMid;
            copy.principalSide = state->principalSide;
            copy.windowSamples = state->windowSamples;
            MemoryBarrier();
            const LONG last = state->sequence;
            if (first != last || (last & 1) != 0) continue;

            const float vectorNorm = std::hypot(copy.principalMid, copy.principalSide);
            if (magic != natambio::telemetry::kNaePcaMagic
                || abiVersion != natambio::telemetry::kNaePcaAbiVersion
                || structureSize != sizeof(SharedNaePcaState)
                || isStaleHeartbeat(heartbeat, now)
                || copy.writerSessionId != leaseSession || copy.generation == 0
                || copy.analysisSampleCount == 0
                || copy.presentationSampleCount < copy.analysisSampleCount
                || (copy.flags & ~natambio::telemetry::kKnownNaePcaFlags) != 0
                || (copy.flags & natambio::telemetry::naePcaValid) == 0
                || !std::isfinite(copy.covMidMid) || copy.covMidMid < 0.0f
                || !std::isfinite(copy.covMidSide)
                || !std::isfinite(copy.covSideSide) || copy.covSideSide < 0.0f
                || !std::isfinite(copy.eigenvaluePrimary)
                || !std::isfinite(copy.eigenvalueSecondary)
                || copy.eigenvaluePrimary < copy.eigenvalueSecondary
                || copy.eigenvalueSecondary < 0.0f
                || !std::isfinite(vectorNorm) || vectorNorm < 0.99f || vectorNorm > 1.01f
                || copy.windowSamples <= 1)
                continue;

            std::uint64_t confirmedSession = 0;
            std::uint32_t confirmedProcess = 0;
            std::uint32_t confirmedGeneration = 0;
            if (readSharedWriterLease(index, now, confirmedSession,
                                      confirmedProcess, confirmedGeneration)
                    != SharedWriterLeaseStatus::active
                || confirmedSession != leaseSession
                || confirmedProcess != leaseProcess
                || confirmedGeneration != leaseGeneration)
                continue;

            copy.valid = true;
            copy.active = (copy.flags & natambio::telemetry::naePcaActive) != 0;
            copy.rearMode = (copy.flags & natambio::telemetry::naePcaRear) != 0;
            visualization = copy;
            return true;
        }
        return false;
    }
#else
    (void) visualization;
#endif
    return false;
}

bool PluginProcessor::canDiscoverAnonymousTelemetryWriter() const noexcept
{
#if JUCE_WINDOWS
    if (telemetryInstanceIdRestored.load(std::memory_order_acquire))
        return false;

    return telemetryEqapoOfflineControl
        || telemetryAnonymousDiscoveryOverride.load(std::memory_order_acquire);
#else
    return false;
#endif
}

bool PluginProcessor::isEligibleAnonymousTelemetryWriterProcess(
    std::uint32_t processId) const noexcept
{
#if JUCE_WINDOWS
    if (telemetryAnonymousDiscoveryOverride.load(std::memory_order_acquire))
        return true;
    return processExecutableName(processId).equalsIgnoreCase("audiodg.exe");
#else
    (void) processId;
    return false;
#endif
}

juce::String PluginProcessor::findUniqueActiveTelemetryWriter() const
{
    if (!canDiscoverAnonymousTelemetryWriter())
        return {};

    const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
#if JUCE_WINDOWS
    const auto now = GetTickCount64();
    for (auto* directoryView : sharedWriterDirectoryStates)
    {
        auto* directory = static_cast<SharedWriterDirectory*>(directoryView);
        if (directory == nullptr || !hasValidWriterDirectoryHeader(*directory))
            continue;
        juce::StringArray activeIds;
        juce::StringArray signalIds;
        bool coherentDirectory = false;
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
            for (std::uint32_t i = 0; i < directory->slotCount; ++i)
            {
                const auto& slot = directory->slots[i];
                bool resolved = false;
                for (int attempt = 0; attempt < 3; ++attempt)
                {
                    const LONG first = slot.sequence;
                    MemoryBarrier();
                    if ((first & 1) != 0) continue;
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
                    if (first != last || (last & 1) != 0) continue;
                    resolved = true;
                    if (occupied == 0 || session == 0 || processId == 0 || generation == 0
                        || (flags & ~natambio::telemetry::kKnownWriterDirectorySlotFlags) != 0
                        || (flags & natambio::telemetry::writerDirectorySlotActive) == 0
                        || isStaleHeartbeat(heartbeat, now))
                        break;
                    if (!isEligibleAnonymousTelemetryWriterProcess(processId))
                        break;
                    size_t length = 0;
                    while (length < id.size() && id[length] != '\0') ++length;
                    const auto candidate = juce::String::fromUTF8(
                        id.data(), static_cast<int>(length));
                    if (candidate.isNotEmpty())
                    {
                        if (!activeIds.contains(candidate))
                            activeIds.add(candidate);
                        if ((flags & natambio::telemetry::writerDirectorySlotSignalPresent) != 0
                            && !signalIds.contains(candidate))
                            signalIds.add(candidate);
                    }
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
                coherentDirectory = true;
                break;
            }
            juce::Thread::yield();
        }
        if (!coherentDirectory)
            return {};
        // A host may create one fresh stereo instance per channel pair before
        // it has any opaque state to restore. Those instances necessarily have
        // different temporary IDs. Prefer the one pair that is carrying audio;
        // never guess if more than one pair is active.
        if (signalIds.size() == 1)
            return signalIds[0];
        if (signalIds.size() > 1)
            return {};
        if (activeIds.size() == 1)
            return activeIds[0];
        if (activeIds.size() > 1)
            return {};
    }
#endif
    return {};
}

float PluginProcessor::consumePeakLevel()
{
    RealtimeDiagnostics ignored; float peak = 0.0f;
    return readSharedRealtimeState(ignored, peak) ? peak : peakLevelLatch.consume();
}

void PluginProcessor::setRadarResponseMs(float milliseconds)
{
    const float sanitised = PluginState::sanitiseRadarResponseMs(milliseconds);
    const float previous = radarResponseMs.exchange(sanitised, std::memory_order_relaxed);
    if (previous == sanitised)
        return;

    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}
                          .withNonParameterStateChanged(true));
}

PluginProcessor::RealtimeVisualization PluginProcessor::getRealtimeVisualization() const noexcept
{
    RealtimeVisualization shared;
    const bool hasShared = readSharedLiveStereoState(shared);
    RealtimeVisualization local;

    for (int attempt = 0; attempt < 3; ++attempt)
    {
        const auto first = localLiveStereoSequence.load(std::memory_order_acquire);
        if ((first & 1u) != 0)
            continue;

        RealtimeVisualization copy;
        copy.writerSessionId = liveWriterSessionId.load(std::memory_order_relaxed);
        copy.renderedSampleCount = localLiveRenderedSampleCount.load(std::memory_order_relaxed);
        copy.rmsLeft = localLiveRmsLeft.load(std::memory_order_relaxed);
        copy.rmsRight = localLiveRmsRight.load(std::memory_order_relaxed);
        copy.peakLeft = localLivePeakLeft.load(std::memory_order_relaxed);
        copy.peakRight = localLivePeakRight.load(std::memory_order_relaxed);
        copy.correlation = localLiveCorrelation.load(std::memory_order_relaxed);
        copy.bypassDryMix = localLiveBypassDryMix.load(std::memory_order_relaxed);
        for (size_t i = 0; i < copy.spectrumMid.size(); ++i)
        {
            copy.spectrumMid[i] = localSpectrumMid[i].load(std::memory_order_relaxed);
            copy.spectrumSide[i] = localSpectrumSide[i].load(std::memory_order_relaxed);
        }
        copy.flags = localLiveFlags.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        const auto last = localLiveStereoSequence.load(std::memory_order_acquire);
        if (first != last || (last & 1u) != 0)
            continue;

        const auto amplitudeValid = [] (float value) {
            return std::isfinite(value) && value >= 0.0f
                && value <= RealtimePeakLatch::maximumMeterPeak();
        };
        if (copy.writerSessionId == 0 || copy.renderedSampleCount == 0
            || !amplitudeValid(copy.rmsLeft) || !amplitudeValid(copy.rmsRight)
            || !amplitudeValid(copy.peakLeft) || !amplitudeValid(copy.peakRight)
            || !std::isfinite(copy.correlation)
            || copy.correlation < -1.0f || copy.correlation > 1.0f
            || !std::isfinite(copy.bypassDryMix)
            || copy.bypassDryMix < 0.0f || copy.bypassDryMix > 1.0f
            || !validSpectrumBands(copy.spectrumMid)
            || !validSpectrumBands(copy.spectrumSide)
            || (copy.flags & ~natambio::telemetry::kKnownLiveStereoFlags) != 0)
            continue;
        copy.valid = true;
        local = copy;
        break;
    }

    if (hasShared && local.valid)
    {
        // The active shared lease identifies the host's real audio processor.
        // A split/control processor may still receive intermittent, non-silent
        // callbacks (foobar alternates 277/278-sample blocks here); those local
        // bursts must never displace a different active writer session.
        // A conventional same-instance editor retains the local fast path
        // because its local and shared sessions are identical.
        if (shared.writerSessionId == local.writerSessionId
            && local.renderedSampleCount >= shared.renderedSampleCount)
            return local;
        return shared;
    }
    if (hasShared)
        return shared;
    return local;
}

PluginProcessor::RealtimePcaVisualization
PluginProcessor::getRealtimePcaVisualization() const noexcept
{
    RealtimePcaVisualization shared;
    const bool hasShared = readSharedPcaState(shared);
    RealtimePcaVisualization local;

    for (int attempt = 0; attempt < 3; ++attempt)
    {
        const auto first = localPcaSequence.load(std::memory_order_acquire);
        if ((first & 1u) != 0) continue;
        RealtimePcaVisualization copy;
        copy.writerSessionId = localPcaWriterSessionId.load(std::memory_order_relaxed);
        copy.generation = localPcaGeneration.load(std::memory_order_relaxed);
        copy.analysisSampleCount = localPcaAnalysisSampleCount.load(std::memory_order_relaxed);
        copy.presentationSampleCount = localPcaPresentationSampleCount.load(
            std::memory_order_relaxed);
        copy.covMidMid = localPcaCovMidMid.load(std::memory_order_relaxed);
        copy.covMidSide = localPcaCovMidSide.load(std::memory_order_relaxed);
        copy.covSideSide = localPcaCovSideSide.load(std::memory_order_relaxed);
        copy.eigenvaluePrimary = localPcaEigenPrimary.load(std::memory_order_relaxed);
        copy.eigenvalueSecondary = localPcaEigenSecondary.load(std::memory_order_relaxed);
        copy.principalMid = localPcaPrincipalMid.load(std::memory_order_relaxed);
        copy.principalSide = localPcaPrincipalSide.load(std::memory_order_relaxed);
        copy.windowSamples = localPcaWindowSamples.load(std::memory_order_relaxed);
        copy.flags = localPcaFlags.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        const auto last = localPcaSequence.load(std::memory_order_acquire);
        if (first != last || (last & 1u) != 0) continue;

        const float vectorNorm = std::hypot(copy.principalMid, copy.principalSide);
        if (copy.writerSessionId == 0 || copy.generation == 0
            || copy.analysisSampleCount == 0
            || copy.presentationSampleCount < copy.analysisSampleCount
            || (copy.flags & natambio::telemetry::naePcaValid) == 0
            || (copy.flags & ~natambio::telemetry::kKnownNaePcaFlags) != 0
            || !std::isfinite(copy.covMidMid) || copy.covMidMid < 0.0f
            || !std::isfinite(copy.covMidSide)
            || !std::isfinite(copy.covSideSide) || copy.covSideSide < 0.0f
            || !std::isfinite(copy.eigenvaluePrimary)
            || !std::isfinite(copy.eigenvalueSecondary)
            || copy.eigenvaluePrimary < copy.eigenvalueSecondary
            || copy.eigenvalueSecondary < 0.0f
            || !std::isfinite(vectorNorm) || vectorNorm < 0.99f || vectorNorm > 1.01f
            || copy.windowSamples <= 1)
            continue;
        copy.valid = true;
        copy.active = (copy.flags & natambio::telemetry::naePcaActive) != 0;
        copy.rearMode = (copy.flags & natambio::telemetry::naePcaRear) != 0;
        local = copy;
        break;
    }

    if (hasShared && local.valid)
    {
        if (shared.writerSessionId == local.writerSessionId
            && local.generation >= shared.generation)
            return local;
        return shared;
    }
    if (hasShared) return shared;
    return local;
}

PluginProcessor::RealtimeDiagnostics PluginProcessor::getRealtimeDiagnostics() const
{
    RealtimeDiagnostics localDiagnostics;
#if NATAMBIO_ENABLE_RT_DIAGNOSTICS
    localDiagnostics.processBlockCount = processBlockCount.load(std::memory_order_relaxed);
    localDiagnostics.maxBlockTimeUs = maxBlockTimeUs.load(std::memory_order_relaxed);
    localDiagnostics.overBudgetBlockCount = overBudgetBlockCount.load(std::memory_order_relaxed);
    localDiagnostics.lastBlockSize = lastObservedBlockSize.load(std::memory_order_relaxed);

    const auto totalUs = totalBlockTimeUs.load(std::memory_order_relaxed);
    localDiagnostics.averageBlockTimeUs = localDiagnostics.processBlockCount > 0
        ? totalUs / localDiagnostics.processBlockCount
        : 0;
    localDiagnostics.smoothedCpuPercent = smoothedCpuProportion.load(std::memory_order_relaxed) * 100.0f;
#endif

    // A conventional in-process host can leave a readable shared mapping from
    // an older or companion processor while this processor's own callback is
    // the one feeding the Radar.  Keep the diagnostics attached to the same
    // source selected by the live visualization.  Split-process control views
    // have no advancing local sample stream and continue to use IPC telemetry.
    const auto selectedLive = getRealtimeVisualization();
    const auto localSession = liveWriterSessionId.load(std::memory_order_relaxed);
    const auto localSamples = localLiveRenderedSampleCount.load(std::memory_order_relaxed);
    const bool selectedLiveIsLocal = localDiagnostics.processBlockCount > 0
        && localSamples > 0
        && selectedLive.valid
        && selectedLive.writerSessionId == localSession
        && selectedLive.renderedSampleCount <= localSamples;
    if (selectedLiveIsLocal)
        return localDiagnostics;

    RealtimeDiagnostics sharedDiagnostics;
    float sharedPeak = 0.0f;
    if (readSharedRealtimeState(sharedDiagnostics, sharedPeak))
        return sharedDiagnostics;
    return localDiagnostics;
}

void PluginProcessor::resetRealtimeOverBudgetCount()
{
#if NATAMBIO_ENABLE_RT_DIAGNOSTICS
    overBudgetBlockCount.store(0, std::memory_order_relaxed);
#endif
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    telemetryEditorInstance.store(true, std::memory_order_release);
    // Equalizer APO may suspend its analysis callback while waiting for this
    // function to return. Do not wait here for an in-flight telemetry publisher
    // owned by that callback: doing so makes first panel creation circular.
    // The message-thread timer remaps the retained views read-only once the host
    // has received the editor and resumed processing.
    telemetryEditorRemapPending.store(true, std::memory_order_release);
#if NATAMBIO_USE_LEGACY_EDITOR
    auto* editor = new PluginEditor(*this);
#else
    auto* editor = new Radar2PluginEditor(*this);
#endif
    return editor;
}

void PluginProcessor::setCurrentProgram(int index)
{
    if (index == 0)
        resetParametersToDefaults();
}

void PluginProcessor::resetParametersToDefaults()
{
    PluginState::resetToDefaults(apvts);
    refreshPreparedNatAmbioState(true);
}

void PluginProcessor::refreshPreparedNatAmbioState(bool shouldRebuildXtc)
{
#if NATAMBIO_ENABLE_NAE || NATAMBIO_ENABLE_XTC
    if (!preparedForPlayback.load(std::memory_order_acquire))
    {
        // Some hosts restore state before setupProcessing(), while JUCE still
        // exposes its placeholder block size. NatAmbio latency is defined by
        // the real host block size, so publishing a value here can announce a
        // false latency and force a second change during activation. Wait for
        // prepareToPlay(), where the VST3 processing setup is authoritative.
        return;
    }

    const auto sampleRate = getSampleRate();
    if (sampleRate <= 0.0 || natambioProcessor == nullptr)
        return;

    auto refreshedConfig = NatAmbioConfig::fromAPVTS(apvts, sampleRate, preparedBlockSize.load(std::memory_order_relaxed));
    auto preparedConfig = refreshedConfig.getConfig();

    preparedConfig.nae_enabled = true;
    preparedConfig.xtc_enabled = true;

    if (shouldRebuildXtc && preparedConfig.xtc_enabled)
    {
        // Invalidate and drain asynchronous builds first. A worker job that
        // already passed its generation checks would otherwise publish its
        // older filters after this synchronous replacement.
        cancelXtcProcessorRebuilds();
        rebuildXtcProcessor(preparedConfig.xtc);
    }

    refreshedConfig.getMutableConfig() = preparedConfig;
    lastNatAmbioConfig = refreshedConfig;
    publishRealtimeNatAmbioConfig(preparedConfig);
    setLatencySamples(natambioProcessor->getLatencySamples(preparedConfig));
#endif
}

void PluginProcessor::parameterChanged(const juce::String& parameterID, float)
{
    if (parameterID == PluginParameters::xtcAzimuthID
        || parameterID == PluginParameters::xtcItdID
        || parameterID == PluginParameters::xtcIldID
        || parameterID == PluginParameters::xtcIldAlphaID
        || parameterID == PluginParameters::xtcIldSlopeStartID
        || parameterID == PluginParameters::xtcAlgorithmID
        || parameterID == PluginParameters::xtcAsymmetricID
        || parameterID == PluginParameters::xtcIldRightID
        || parameterID == PluginParameters::xtcItdRightID
        || parameterID == PluginParameters::xtcSymmetricCompareID) {
        xtcRefreshDelayTicks.store(xtcRefreshDebounceTicks, std::memory_order_release);
        xtcRebuildPending.store(true, std::memory_order_release);
    }

    if (parameterID == PluginParameters::naeWindowLengthID) {
        naeWindowRefreshDelayTicks.store(naeWindowRefreshDebounceTicks, std::memory_order_release);
        latencyRefreshPending.store(true, std::memory_order_release);
    }

}

namespace
{
std::uint64_t gestureBit(int parameterIndex) noexcept
{
    return std::uint64_t { 1 } << static_cast<unsigned int>(std::clamp(parameterIndex, 0, 63));
}
}

void PluginProcessor::audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int parameterIndex)
{
    activeParameterGestureMask.fetch_or(gestureBit(parameterIndex), std::memory_order_acq_rel);
}

void PluginProcessor::audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int parameterIndex)
{
    activeParameterGestureMask.fetch_and(~gestureBit(parameterIndex), std::memory_order_acq_rel);
}

void PluginProcessor::endAbandonedParameterGestures()
{
    const auto open = activeParameterGestureMask.load(std::memory_order_acquire);
    if (open == 0)
        return;

    // endChangeGesture() tells the host the touch ended and, through
    // audioProcessorParameterChangeGestureEnd(), clears the bit.
    const auto& parameters = getParameters();
    for (int index = 0; index < parameters.size() && index < 64; ++index)
        if ((open & gestureBit(index)) != 0)
            parameters.getUnchecked(index)->endChangeGesture();

    activeParameterGestureMask.store(0, std::memory_order_release);
}

void PluginProcessor::timerCallback()
{
#if JUCE_WINDOWS
    if (!telemetryEditorInstance.load(std::memory_order_acquire))
    {
        telemetryReaderFailureTicks = 0;
        telemetryReaderPrimaryRetryTicks = 0;
        telemetryReaderPrimaryRetryAttempts = 0;
        telemetryTimerLastLocalSampleCount = 0;
        telemetryTimerLocalSampleAgeTicks = 0;
    }
    else
    {
        // createEditor() deliberately leaves the existing mapping in place so
        // panel construction cannot deadlock with a host-suspended callback.
        // telemetryEditorInstance prevents new publications immediately. Once
        // the final in-flight publisher has left, this non-reentrant timer tick
        // can safely downgrade the control instance to read-only views.
        if (telemetryEditorRemapPending.load(std::memory_order_acquire)
            && sharedRealtimePublishers.load(std::memory_order_acquire) == 0)
        {
            const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
            telemetryMappingInstanceId = telemetryInstanceId;
            closeSharedRealtimeState();
            openSharedRealtimeState(false);
            telemetryEditorRemapPending.store(false, std::memory_order_release);
        }

        RealtimeDiagnostics telemetryDiagnostics;
        RealtimeVisualization telemetryLive;
        RealtimePcaVisualization telemetryPca;
        float telemetryPeak = 0.0f;
        const bool telemetryHealthy
            = readSharedRealtimeState(telemetryDiagnostics, telemetryPeak)
                && readSharedLiveStereoState(telemetryLive)
                && readSharedPcaState(telemetryPca);
        if (telemetryHealthy)
            telemetryReaderFailureTicks = 0;
        else
            telemetryReaderFailureTicks = std::min(telemetryReaderFailureTicks + 1, 3);

        const auto localSampleCount
            = localLiveRenderedSampleCount.load(std::memory_order_relaxed);
        if (localSampleCount != telemetryTimerLastLocalSampleCount)
        {
            telemetryTimerLastLocalSampleCount = localSampleCount;
            telemetryTimerLocalSampleAgeTicks = 0;
        }
        else
        {
            telemetryTimerLocalSampleAgeTicks
                = std::min(telemetryTimerLocalSampleAgeTicks + 1, 3);
        }
        const bool localTransportActive = localSampleCount > 0
            && telemetryTimerLocalSampleAgeTicks <= 2;

        bool primaryRetryDue = false;
        if (sharedRealtimeGlobalRendezvous.load(std::memory_order_acquire)
            || localTransportActive)
        {
            telemetryReaderPrimaryRetryTicks = 0;
            telemetryReaderPrimaryRetryAttempts = 0;
        }
        else
        {
            const int retryIntervalTicks
                = telemetryReaderPrimaryRetryAttempts < 10 ? 5 : 30;
            if (++telemetryReaderPrimaryRetryTicks >= retryIntervalTicks)
            {
                telemetryReaderPrimaryRetryTicks = 0;
                ++telemetryReaderPrimaryRetryAttempts;
                primaryRetryDue = true;
            }
        }

        const bool failedLongEnough = !telemetryHealthy && !localTransportActive
            && telemetryReaderFailureTicks >= 3;
        if (failedLongEnough || primaryRetryDue)
        {
            if (failedLongEnough)
                telemetryReaderFailureTicks = 0;
            const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
            const auto discoveredWriter = canDiscoverAnonymousTelemetryWriter()
                ? findUniqueActiveTelemetryWriter()
                : juce::String();
            const bool discoveredDifferent = discoveredWriter.isNotEmpty()
                && discoveredWriter != telemetryMappingInstanceId;
            bool hasMappedBundle = false;
            for (size_t index = 0; index < sharedRealtimeStates.size(); ++index)
            {
                hasMappedBundle = hasMappedBundle
                    || (sharedRealtimeStates[index] != nullptr
                        && sharedLiveStereoStates[index] != nullptr
                        && sharedNaePcaStates[index] != nullptr
                        && sharedWriterLeaseStates[index] != nullptr
                        && hasValidDiagnosticsHeader(*static_cast<SharedRealtimeState*>(
                            sharedRealtimeStates[index]))
                        && hasValidLiveStereoHeader(*static_cast<SharedLiveStereoState*>(
                            sharedLiveStereoStates[index]))
                        && hasValidNaePcaHeader(*static_cast<SharedNaePcaState*>(
                            sharedNaePcaStates[index]))
                        && hasValidWriterLeaseHeader(*static_cast<SharedWriterLease*>(
                            sharedWriterLeaseStates[index])));
            }
            if (discoveredDifferent)
                telemetryMappingInstanceId = discoveredWriter;
            const bool retryIncompleteGlobal = primaryRetryDue
                && !sharedRealtimeGlobalRendezvous.load(std::memory_order_acquire);
            if (discoveredDifferent || !hasMappedBundle || retryIncompleteGlobal)
            {
                closeSharedRealtimeState();
                openSharedRealtimeState(false);
            }
        }
    }
#endif

#if NATAMBIO_ENABLE_XTC
    // The audio thread retires faded XTC owners into a one-slot mailbox that
    // only non-audio code may free. Producers free it before publishing, but a
    // fade that completes just after that leaves the slot full and the newest
    // command unclaimed until the next producer runs. Free it on every tick.
    if (natambioProcessor != nullptr)
        natambioProcessor->reclaimRetiredXtcOwner();
#endif

    // A structural refresh may notify the host that latency changed. Keep it
    // behind the matching end-of-gesture, and keep latency changes out of an
    // open editor session entirely. Some hosts must stop editor-side processing
    // as soon as they receive a latency restart, which would strand every edit
    // made afterwards. The saved APVTS value is still complete; persistent hosts
    // apply the latency after the editor closes, while control-instance hosts
    // apply it when they recreate the processing instance from that state.
    const bool parameterGestureActive
        = activeParameterGestureMask.load(std::memory_order_acquire) != 0;
    const bool editorActive = getActiveEditor() != nullptr;

    if (!parameterGestureActive && xtcRebuildPending.load(std::memory_order_acquire)) {
        const int delayTicks = xtcRefreshDelayTicks.load(std::memory_order_acquire);
        if (delayTicks > 0 && xtcRefreshDelayTicks.fetch_sub(1, std::memory_order_acq_rel) > 1) {
            // XTC changes rebuild FIRs, so slider drags are coalesced into
            // the latest value instead of rebuilding every intermediate step.
        } else if (xtcRebuildPending.exchange(false, std::memory_order_acq_rel)) {
            xtcRefreshDelayTicks.store(0, std::memory_order_release);
            refreshPreparedNatAmbioState(false);
#if NATAMBIO_ENABLE_XTC
            scheduleXtcProcessorRebuild(lastNatAmbioConfig.getConfig().xtc);
#endif
        }
    }

    if (!parameterGestureActive && !editorActive
        && latencyRefreshPending.load(std::memory_order_acquire)) {
        const int delayTicks = naeWindowRefreshDelayTicks.load(std::memory_order_acquire);
        if (delayTicks > 0 && naeWindowRefreshDelayTicks.fetch_sub(1, std::memory_order_acq_rel) > 1) {
            // Structural NAE window changes are intentionally debounced so
            // dragging the stepped control does not repeatedly disturb history.
        } else if (latencyRefreshPending.exchange(false, std::memory_order_acq_rel)) {
            naeWindowRefreshDelayTicks.store(0, std::memory_order_release);
            refreshPreparedNatAmbioState(false);
        }
    }

}

void PluginProcessor::rebuildXtcProcessor(const XtcStereoConfig& config)
{
#if NATAMBIO_ENABLE_XTC
    const auto sampleRate = getSampleRate();
    if (sampleRate <= 0.0 || natambioProcessor == nullptr)
        return;

    auto newXtcProcessor = std::make_unique<XtcProcessor>(static_cast<int>(sampleRate),
                                                          preparedBlockSize.load(std::memory_order_relaxed));
    newXtcProcessor->prepare(static_cast<int>(sampleRate),
                             preparedBlockSize.load(std::memory_order_relaxed));
    newXtcProcessor->configure(config);
    natambioProcessor->setXtcProcessor(std::move(newXtcProcessor));
#endif
}

void PluginProcessor::scheduleXtcProcessorRebuild(const XtcStereoConfig& config)
{
#if NATAMBIO_ENABLE_XTC
    const auto sampleRate = static_cast<int>(std::lround(getSampleRate()));
    const auto preparedSamplesPerBlock = preparedBlockSize.load(std::memory_order_relaxed);
    if (sampleRate <= 0 || preparedSamplesPerBlock <= 0 || natambioProcessor == nullptr)
        return;

    const auto request = xtcBuildRequestGeneration.fetch_add(
        1, std::memory_order_acq_rel) + 1;
    const auto lifecycle = xtcBuildLifecycleGeneration.load(std::memory_order_acquire);

    xtcBuildPool.addJob([this, config, sampleRate, preparedSamplesPerBlock, request, lifecycle]
    {
        // Coalesce requests that were superseded before this worker began.
        if (request != xtcBuildRequestGeneration.load(std::memory_order_acquire)
            || lifecycle != xtcBuildLifecycleGeneration.load(std::memory_order_acquire))
            return;

        auto replacement = std::make_unique<XtcProcessor>(sampleRate, preparedSamplesPerBlock);
        replacement->configure(config);

        if (request == xtcBuildRequestGeneration.load(std::memory_order_acquire)
            && lifecycle == xtcBuildLifecycleGeneration.load(std::memory_order_acquire)
            && natambioProcessor != nullptr)
            natambioProcessor->setXtcProcessor(std::move(replacement));
    });
#else
    (void) config;
#endif
}

void PluginProcessor::cancelXtcProcessorRebuilds()
{
#if NATAMBIO_ENABLE_XTC
    xtcBuildRequestGeneration.fetch_add(1, std::memory_order_acq_rel);
    xtcBuildLifecycleGeneration.fetch_add(1, std::memory_order_acq_rel);
    // prepare/destruction are non-realtime lifecycle calls. Waiting here keeps
    // the worker from observing a re-prepared or destroyed DSP owner.
    xtcBuildPool.removeAllJobs(true, -1);
#endif
}

void PluginProcessor::cacheParameterPointers()
{
    bypassParameter = apvts.getRawParameterValue(PluginParameters::bypassID);
    outputTrimParameter = apvts.getRawParameterValue(PluginParameters::outputTrimID);
    naeFrontGainParameter = apvts.getRawParameterValue(PluginParameters::naeFrontGainID);
    naeAmbienceGainParameter = apvts.getRawParameterValue(PluginParameters::naeAmbienceGainID);
    naeAmbienceBalanceParameter = apvts.getRawParameterValue(PluginParameters::naeAmbienceBalanceID);
    naeFrontBalanceParameter = apvts.getRawParameterValue(PluginParameters::naeFrontBalanceID);
}

void PluginProcessor::publishRealtimeNatAmbioConfig(const NatAmbioStereoConfig& config)
{
    updateInternalBypassDelay(config);

    const double sampleRate = getSampleRate();
    const int naeTail = config.nae_enabled ? std::max(0, config.nae.steps_length) : 0;
    const int xtcTail = config.xtc_enabled
        ? std::max(0, config.xtc.filter_len - 1)
        : 0;
    reportedTailSeconds.store(sampleRate > 0.0
                                  ? static_cast<double>(naeTail + xtcTail) / sampleRate
                                  : 0.0,
                              std::memory_order_release);

    auto snapshot = std::make_unique<NatAmbioStereoConfig>(config);
    auto* rawSnapshot = snapshot.get();
    const std::lock_guard<std::mutex> lock(realtimeConfigMutex);
    realtimeConfigOwners.push_back(std::move(snapshot));
    realtimeNatAmbioConfig.store(rawSnapshot, std::memory_order_seq_cst);

    const auto* hazard = realtimeConfigHazard.load(std::memory_order_seq_cst);
    realtimeConfigOwners.erase(
        std::remove_if(realtimeConfigOwners.begin(),
                       realtimeConfigOwners.end(),
                       [rawSnapshot, hazard](const auto& owner) {
                           return owner.get() != rawSnapshot && owner.get() != hazard;
                       }),
        realtimeConfigOwners.end());
}

const NatAmbioStereoConfig* PluginProcessor::acquireRealtimeNatAmbioConfig() noexcept
{
    const NatAmbioStereoConfig* config = nullptr;
    do {
        config = realtimeNatAmbioConfig.load(std::memory_order_seq_cst);
        realtimeConfigHazard.store(config, std::memory_order_seq_cst);
    } while (config != realtimeNatAmbioConfig.load(std::memory_order_seq_cst));
    return config;
}

void PluginProcessor::releaseRealtimeNatAmbioConfig() noexcept
{
    realtimeConfigHazard.store(nullptr, std::memory_order_seq_cst);
}

void PluginProcessor::updateInternalBypassDelay(const NatAmbioStereoConfig& config)
{
    const int delaySamples = natambioProcessor != nullptr
        ? natambioProcessor->getLatencySamples(config)
        : 0;

    internalBypassDelaySamples.store(std::max(0, delaySamples), std::memory_order_release);
}

void PluginProcessor::processInternalBypassDelay(const juce::AudioBuffer<float>& input,
                                                 int numSamples,
                                                 bool writeDelayedDry)
{
    if (numSamples <= 0)
        return;

    const int inputChannels = input.getNumChannels();
    const bool canWriteDry = writeDelayedDry
        && dryBypassScratch.getNumChannels() >= 2
        && dryBypassScratch.getNumSamples() >= numSamples;

    if (inputChannels < 2) {
        if (canWriteDry)
            dryBypassScratch.clear(0, numSamples);
        return;
    }

    const int delayBufferSamples = dryBypassDelayBuffer.getNumSamples();
    if (dryBypassDelayBuffer.getNumChannels() < 2 || delayBufferSamples <= 1) {
        if (canWriteDry) {
            dryBypassScratch.copyFrom(0, 0, input.getReadPointer(0), numSamples);
            dryBypassScratch.copyFrom(1, 0, input.getReadPointer(1), numSamples);
        }
        return;
    }

    const int delaySamples = std::clamp(internalBypassDelaySamples.load(std::memory_order_acquire),
                                        0,
                                        delayBufferSamples - 1);

    auto* delayLeft = dryBypassDelayBuffer.getWritePointer(0);
    auto* delayRight = dryBypassDelayBuffer.getWritePointer(1);
    auto* dryLeft = canWriteDry ? dryBypassScratch.getWritePointer(0) : nullptr;
    auto* dryRight = canWriteDry ? dryBypassScratch.getWritePointer(1) : nullptr;
    const auto* inLeft = input.getReadPointer(0);
    const auto* inRight = input.getReadPointer(1);

    int writePos = std::clamp(dryBypassDelayWritePos, 0, delayBufferSamples - 1);

    for (int sample = 0; sample < numSamples; ++sample) {
        const float currentLeft = inLeft[sample];
        const float currentRight = inRight[sample];

        if (canWriteDry) {
            if (delaySamples > 0) {
                int readPos = writePos - delaySamples;
                if (readPos < 0)
                    readPos += delayBufferSamples;
                dryLeft[sample] = delayLeft[readPos];
                dryRight[sample] = delayRight[readPos];
            } else {
                dryLeft[sample] = currentLeft;
                dryRight[sample] = currentRight;
            }
        }

        delayLeft[writePos] = currentLeft;
        delayRight[writePos] = currentRight;

        if (++writePos >= delayBufferSamples)
            writePos = 0;
    }

    dryBypassDelayWritePos = writePos;
}

void PluginProcessor::registerParameterListeners()
{
    apvts.addParameterListener(PluginParameters::xtcAzimuthID, this);
    apvts.addParameterListener(PluginParameters::xtcItdID, this);
    apvts.addParameterListener(PluginParameters::xtcIldID, this);
    apvts.addParameterListener(PluginParameters::xtcIldAlphaID, this);
    apvts.addParameterListener(PluginParameters::xtcIldSlopeStartID, this);
    apvts.addParameterListener(PluginParameters::xtcAlgorithmID, this);
    apvts.addParameterListener(PluginParameters::xtcAsymmetricID, this);
    apvts.addParameterListener(PluginParameters::xtcIldRightID, this);
    apvts.addParameterListener(PluginParameters::xtcItdRightID, this);
    apvts.addParameterListener(PluginParameters::xtcSymmetricCompareID, this);
    apvts.addParameterListener(PluginParameters::naeWindowLengthID, this);
}

void PluginProcessor::unregisterParameterListeners()
{
    apvts.removeParameterListener(PluginParameters::xtcAzimuthID, this);
    apvts.removeParameterListener(PluginParameters::xtcItdID, this);
    apvts.removeParameterListener(PluginParameters::xtcIldID, this);
    apvts.removeParameterListener(PluginParameters::xtcIldAlphaID, this);
    apvts.removeParameterListener(PluginParameters::xtcIldSlopeStartID, this);
    apvts.removeParameterListener(PluginParameters::xtcAlgorithmID, this);
    apvts.removeParameterListener(PluginParameters::xtcAsymmetricID, this);
    apvts.removeParameterListener(PluginParameters::xtcIldRightID, this);
    apvts.removeParameterListener(PluginParameters::xtcItdRightID, this);
    apvts.removeParameterListener(PluginParameters::xtcSymmetricCompareID, this);
    apvts.removeParameterListener(PluginParameters::naeWindowLengthID, this);
}

void PluginProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("NatAmbioTelemetryInstance", telemetryInstanceId, nullptr);
    state.setProperty(PluginState::radarResponseMsProperty,
                      getRadarResponseMs(), nullptr);
    PluginState::stampCurrentSchema(state);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void PluginProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
    {
        radarResponseMs.store(PluginState::radarResponseDefaultMs,
                              std::memory_order_relaxed);
        resetParametersToDefaults();
        return;
    }

    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    
    if (xmlState != nullptr && xmlState->hasTagName(apvts.state.getType()))
    {
        auto restoredState = juce::ValueTree::fromXml(*xmlState);
        const auto restoredTelemetryId = restoredState.getProperty("NatAmbioTelemetryInstance").toString();
        if (restoredTelemetryId.isNotEmpty())
            telemetryInstanceIdRestored.store(true, std::memory_order_release);
        if (restoredTelemetryId.isNotEmpty()
            && (restoredTelemetryId != telemetryInstanceId
                || restoredTelemetryId != telemetryMappingInstanceId)) {
            const std::lock_guard<std::recursive_mutex> mappingLock(sharedRealtimeMappingMutex);
            closeSharedRealtimeState();
            telemetryInstanceId = restoredTelemetryId;
            telemetryMappingInstanceId = telemetryInstanceId;
            const bool telemetryWriterCandidate
                = !telemetryEditorInstance.load(std::memory_order_acquire)
                    && telemetryWriterGeneration.load(std::memory_order_acquire) != 0;
            openSharedRealtimeState(telemetryWriterCandidate);
#if JUCE_WINDOWS
            for (int attempt = 0; telemetryWriterCandidate
                 && !sharedRealtimeGlobalRendezvous.load(std::memory_order_acquire)
                 && attempt < 4; ++attempt)
            {
                closeSharedRealtimeState();
                Sleep(5);
                openSharedRealtimeState(true);
            }
#endif
        }
        if (PluginState::migrateToCurrentSchema(restoredState))
        {
            // APVTS stores each parameter in a PARAM child, and replaceState()
            // otherwise creates a missing child from the parameter's currently
            // active value. Append explicit defaults so an incomplete state
            // cannot inherit unrelated values that happened to be active.
            const juce::Identifier parameterIdProperty { "id" };
            const juce::Identifier parameterValueProperty { "value" };
            const auto currentParameterState = apvts.copyState();
            const auto appendDefaultIfMissing = [&] (const char* parameterId,
                                                     float defaultValue)
            {
                if (restoredState.getChildWithProperty(parameterIdProperty,
                                                       parameterId).isValid())
                    return;

                auto parameterState = currentParameterState.getChildWithProperty(
                    parameterIdProperty, parameterId).createCopy();
                if (!parameterState.isValid())
                {
                    parameterState = juce::ValueTree { "PARAM" };
                    parameterState.setProperty(parameterIdProperty, parameterId, nullptr);
                }
                parameterState.setProperty(parameterValueProperty, defaultValue, nullptr);
                restoredState.appendChild(parameterState, nullptr);
            };

            appendDefaultIfMissing(PluginParameters::xtcIldSlopeStartID,
                                   PluginParameters::xtcIldSlopeStartDefault);
            appendDefaultIfMissing(PluginParameters::xtcAlgorithmID,
                                   static_cast<float>(PluginParameters::xtcAlgorithmDefault));
            // Parameters appended with the asymmetric XTC port.
            appendDefaultIfMissing(PluginParameters::naeAmbienceBalanceID,
                                   PluginParameters::naeAmbienceBalanceDefault);
            appendDefaultIfMissing(PluginParameters::naeFrontBalanceID,
                                   PluginParameters::naeFrontBalanceDefault);
            appendDefaultIfMissing(PluginParameters::xtcAsymmetricID,
                                   PluginParameters::xtcAsymmetricDefault ? 1.0f : 0.0f);
            appendDefaultIfMissing(PluginParameters::xtcIldRightID,
                                   PluginParameters::xtcIldRightDefault);
            appendDefaultIfMissing(PluginParameters::xtcItdRightID,
                                   PluginParameters::xtcItdRightDefault);
            appendDefaultIfMissing(PluginParameters::xtcSymmetricCompareID,
                                   PluginParameters::xtcSymmetricCompareDefault ? 1.0f : 0.0f);

            const float restoredRadarResponse = PluginState::sanitiseRadarResponseMs(
                static_cast<float>(restoredState.getProperty(
                    PluginState::radarResponseMsProperty,
                    PluginState::radarResponseDefaultMs)));
            restoredState.setProperty(PluginState::radarResponseMsProperty,
                                      restoredRadarResponse, nullptr);
            apvts.replaceState(restoredState);
            radarResponseMs.store(restoredRadarResponse, std::memory_order_relaxed);
            refreshPreparedNatAmbioState(true);
            return;
        }
    }

    radarResponseMs.store(PluginState::radarResponseDefaultMs,
                          std::memory_order_relaxed);
    resetParametersToDefaults();
}
