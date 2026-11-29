#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <memory>
#include <mutex>
#include <vector>
#include "Parameters.h"
#include "State.h"
#include "DSP/Metering/LiveStereoMeter.h"
#include "DSP/Metering/LiveStereoSpectrum.h"
#include "DSP/Metering/PeakLatch.h"
#include "DSP/NatAmbio/NatAmbioConstants.h"
#include "DSP/NatAmbio/NatAmbioConfig.h"
#include "DSP/NatAmbio/NatAmbioStereoProcessor.h"

/**
 * @brief Main audio processor for NatAmbio VST3 plugin.
 * 
 * Responsibilities:
 * - Audio processing (via DSPProcessor)
 * - Parameter management (APVTS)
 * - State serialization
 * - Editor creation
 * 
 * Architecture:
 * - Audio callback deferred to DSPProcessor
 * - No UI logic in audio thread
 * - Atomic variables for parameter communication
 * - Lock-free communication where possible
 */
class PluginProcessor : public juce::AudioProcessor,
                         private juce::AudioProcessorValueTreeState::Listener,
                         private juce::AudioProcessorListener,
                         private juce::Timer
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    // =========================================================================
    // AudioProcessor Implementation
    // =========================================================================

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return false; }

    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override { return index == 0 ? "Default" : juce::String(); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // =========================================================================
    // Public Interface
    // =========================================================================

    /**
     * @brief Get reference to the AudioProcessorValueTreeState.
     * Needed for parameter attachments in editor.
     */
    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    const juce::AudioProcessorValueTreeState& getAPVTS() const { return apvts; }

    /**
     * Ends every parameter gesture that the editor began but never finished.
     * Editors call this from their destructor: a window closed while a control
     * is held never delivers mouseUp, and an open gesture would otherwise keep
     * structural XTC/NAE refreshes deferred for the life of this instance.
     */
    void endAbandonedParameterGestures();

    /** UI-only Radar ballistics state; deliberately not host-automatable. */
    float getRadarResponseMs() const noexcept
    {
        return radarResponseMs.load(std::memory_order_relaxed);
    }
    void setRadarResponseMs(float milliseconds);

    /**
     * @brief Consume the max peak registered by the audio thread since the previous read.
     */
    float consumePeakLevel();

    struct RealtimeDiagnostics {
        uint64_t processBlockCount = 0;
        uint64_t maxBlockTimeUs = 0;
        uint64_t averageBlockTimeUs = 0;
        float smoothedCpuPercent = 0.0f;
        uint64_t overBudgetBlockCount = 0;
        int lastBlockSize = 0;
    };

    RealtimeDiagnostics getRealtimeDiagnostics() const;
    void resetRealtimeOverBudgetCount();

    struct RealtimeVisualization
    {
        static constexpr int spectrumBandCount = natambio::metering::LiveStereoSpectrum::bandCount;
        bool valid = false;
        uint64_t writerSessionId = 0;
        uint64_t renderedSampleCount = 0;
        float rmsLeft = 0.0f;
        float rmsRight = 0.0f;
        float peakLeft = 0.0f;
        float peakRight = 0.0f;
        float correlation = 0.0f;
        float bypassDryMix = 0.0f;
        std::array<float, spectrumBandCount> spectrumMid {};
        std::array<float, spectrumBandCount> spectrumSide {};
        uint32_t flags = 0;
    };

    /** Non-consuming, bounded snapshot used by the live Radar visualization. */
    RealtimeVisualization getRealtimeVisualization() const noexcept;

    struct RealtimePcaVisualization
    {
        bool valid = false;
        bool active = false;
        bool rearMode = false;
        uint64_t writerSessionId = 0;
        uint64_t generation = 0;
        uint64_t analysisSampleCount = 0;
        uint64_t presentationSampleCount = 0;
        float covMidMid = 0.0f;
        float covMidSide = 0.0f;
        float covSideSide = 0.0f;
        float eigenvaluePrimary = 0.0f;
        float eigenvalueSecondary = 0.0f;
        float principalMid = 1.0f;
        float principalSide = 0.0f;
        int windowSamples = 0;
        uint32_t flags = 0;
    };

    /** Raw, non-consuming NAE covariance/eigen snapshot for the PCA field. */
    RealtimePcaVisualization getRealtimePcaVisualization() const noexcept;

private:
    // =========================================================================
    // Member Variables
    // =========================================================================

    // Parameter management
    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> radarResponseMs { PluginState::radarResponseDefaultMs };
    std::atomic<float>* bypassParameter = nullptr;
    std::atomic<float>* outputTrimParameter = nullptr;
    std::atomic<float>* naeFrontGainParameter = nullptr;
    std::atomic<float>* naeAmbienceGainParameter = nullptr;
    std::atomic<float>* naeAmbienceBalanceParameter = nullptr;
    std::atomic<float>* naeFrontBalanceParameter = nullptr;

    // DSP processors
    std::unique_ptr<NatAmbioStereoProcessor> natambioProcessor;

    // Cached and published NatAmbio configuration for realtime-safe processing.
    NatAmbioConfig lastNatAmbioConfig;
    std::atomic<double> reportedTailSeconds { 0.0 };
    std::atomic<const NatAmbioStereoConfig*> realtimeNatAmbioConfig { nullptr };
    std::atomic<const NatAmbioStereoConfig*> realtimeConfigHazard { nullptr };
    std::vector<std::unique_ptr<NatAmbioStereoConfig>> realtimeConfigOwners;
    mutable std::mutex realtimeConfigMutex;

    // Realtime-safe communication
    RealtimePeakLatch peakLevelLatch;
    std::atomic<uint64_t> processBlockCount { 0 };
    std::atomic<uint64_t> totalBlockTimeUs { 0 };
    std::atomic<uint64_t> maxBlockTimeUs { 0 };
    std::atomic<uint64_t> overBudgetBlockCount { 0 };
    std::atomic<float> smoothedCpuProportion { 0.0f };
    std::atomic<int> lastObservedBlockSize { 0 };
    std::atomic<bool> xtcRebuildPending { false };
    std::atomic<bool> latencyRefreshPending { false };
    std::atomic<int> xtcRefreshDelayTicks { 0 };
    std::atomic<int> naeWindowRefreshDelayTicks { 0 };
    // One bit per parameter index with an open change gesture. A set instead
    // of a counter makes a repeated begin or a missing end self-limiting.
    std::atomic<std::uint64_t> activeParameterGestureMask { 0 };
    std::atomic<int> preparedBlockSize { 256 };
    std::atomic<bool> preparedForPlayback { false };
    std::atomic<int> internalBypassDelaySamples { 0 };
    juce::AudioBuffer<float> floatProcessScratch;
    juce::AudioBuffer<float> dryBypassScratch;
    juce::AudioBuffer<float> dryBypassDelayBuffer;
    juce::AudioBuffer<float> naeSpectrumScratch;
    int dryBypassDelayWritePos { 0 };
    float bypassDryMix { 0.0f };
    float bypassFadeStep { 1.0f };
    float outputTrimSmoothedGain { 1.0f };
    float outputTrimSmoothCoeff { 0.001f };

    mutable std::array<void*, 2> sharedRealtimeHandles {};
    mutable std::array<void*, 2> sharedRealtimeStates {};
    mutable std::array<void*, 2> sharedLiveStereoHandles {};
    mutable std::array<void*, 2> sharedLiveStereoStates {};
    mutable std::array<void*, 2> sharedNaePcaHandles {};
    mutable std::array<void*, 2> sharedNaePcaStates {};
    mutable std::array<void*, 2> sharedWriterLeaseHandles {};
    mutable std::array<void*, 2> sharedWriterLeaseStates {};
    mutable std::recursive_mutex sharedRealtimeMappingMutex;
    juce::String telemetryInstanceId;
    juce::String telemetryMappingInstanceId;
    std::array<char, 40> telemetryMappingInstanceIdUtf8 {};
    mutable std::array<void*, 2> sharedWriterDirectoryHandles {};
    mutable std::array<void*, 2> sharedWriterDirectoryStates {};
    std::array<int, 2> sharedWriterDirectorySlots { -1, -1 };

    // Audio-thread-only bookkeeping for shared sequence locks whose writer
    // process died while holding them (odd value that never changes).
    struct SequenceLockWatch
    {
        std::int32_t oddValue = 0;
        std::uint64_t firstSeenMs = 0;
    };
    enum SequenceLockSite : size_t
    {
        leaseLockSite, diagnosticsLockSite, liveLockSite, pcaLockSite,
        directoryLockSite, directorySlotLockSite, sequenceLockSiteCount
    };
    std::array<std::array<SequenceLockWatch, sequenceLockSiteCount>, 2> sharedSequenceLockWatches {};
    std::atomic<bool> sharedRealtimeWritable { false };
    std::atomic<bool> sharedRealtimeGlobalRendezvous { false };
    std::atomic<std::uint32_t> sharedRealtimeOwnedMask { 0 };
    std::atomic<unsigned int> sharedRealtimePublishers { 0 };
    std::atomic<bool> telemetryEditorInstance { false };
    std::atomic<bool> telemetryEditorRemapPending { false };
    std::atomic<bool> telemetryInstanceIdRestored { false };
    std::atomic<bool> telemetryAnonymousDiscoveryOverride { false };
    bool telemetryEqapoOfflineControl = false;
    std::atomic<std::uint32_t> telemetryWriterGeneration { 0 };
    int telemetryReaderFailureTicks = 0;
    int telemetryReaderPrimaryRetryTicks = 0;
    int telemetryReaderPrimaryRetryAttempts = 0;
    std::uint64_t telemetryTimerLastLocalSampleCount = 0;
    int telemetryTimerLocalSampleAgeTicks = 0;
    float sharedPeakEnvelope { 0.0f };

    natambio::metering::LiveStereoMeter liveStereoMeter;
    natambio::metering::LiveStereoSpectrum liveNaeSpectrum;
    std::atomic<uint32_t> localLiveStereoSequence { 0 };
    std::atomic<uint64_t> liveWriterSessionId { 0 };
    std::atomic<uint64_t> localLiveRenderedSampleCount { 0 };
    std::atomic<float> localLiveRmsLeft { 0.0f };
    std::atomic<float> localLiveRmsRight { 0.0f };
    std::atomic<float> localLivePeakLeft { 0.0f };
    std::atomic<float> localLivePeakRight { 0.0f };
    std::atomic<float> localLiveCorrelation { 0.0f };
    std::atomic<float> localLiveBypassDryMix { 0.0f };
    std::array<std::atomic<float>, RealtimeVisualization::spectrumBandCount> localSpectrumMid {};
    std::array<std::atomic<float>, RealtimeVisualization::spectrumBandCount> localSpectrumSide {};
    std::atomic<uint32_t> localLiveFlags { 0 };
    std::atomic<uint32_t> localPcaSequence { 0 };
    std::atomic<uint64_t> localPcaGeneration { 0 };
    std::atomic<uint64_t> localPcaWriterSessionId { 0 };
    std::atomic<uint64_t> localPcaAnalysisSampleCount { 0 };
    std::atomic<uint64_t> localPcaPresentationSampleCount { 0 };
    std::atomic<float> localPcaCovMidMid { 0.0f };
    std::atomic<float> localPcaCovMidSide { 0.0f };
    std::atomic<float> localPcaCovSideSide { 0.0f };
    std::atomic<float> localPcaEigenPrimary { 0.0f };
    std::atomic<float> localPcaEigenSecondary { 0.0f };
    std::atomic<float> localPcaPrincipalMid { 1.0f };
    std::atomic<float> localPcaPrincipalSide { 0.0f };
    std::atomic<int> localPcaWindowSamples { 0 };
    std::atomic<uint32_t> localPcaFlags { 0 };
    uint64_t timestampedPcaGeneration { 0 };
    uint64_t timestampedPcaAnalysisSampleCount { 0 };
    uint64_t timestampedPcaPresentationSampleCount { 0 };
    int livePublishIntervalSamples { 400 };
    int livePublishSampleAccumulator { 0 };

    // FIR design/minimum-phase conversion is intentionally isolated from the
    // host's UI thread. Some in-process hosts serialise editor and processor
    // calls, so even non-audio message-thread work can otherwise interrupt the
    // callback briefly while an XTC control is released.
    juce::ThreadPool xtcBuildPool { 1 };
    std::atomic<uint64_t> xtcBuildRequestGeneration { 0 };
    std::atomic<uint64_t> xtcBuildLifecycleGeneration { 0 };

    // =========================================================================
    // Helper Methods
    // =========================================================================

    void resetParametersToDefaults();
    void refreshPreparedNatAmbioState(bool shouldRebuildXtc);
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(
        juce::AudioProcessor*,
        const juce::AudioProcessorListener::ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int) override;
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override;
    void timerCallback() override;
    void rebuildXtcProcessor(const XtcStereoConfig& config);
    void scheduleXtcProcessorRebuild(const XtcStereoConfig& config);
    void cancelXtcProcessorRebuilds();
    void cacheParameterPointers();
    void publishRealtimeNatAmbioConfig(const NatAmbioStereoConfig& config);
    const NatAmbioStereoConfig* acquireRealtimeNatAmbioConfig() noexcept;
    void releaseRealtimeNatAmbioConfig() noexcept;
    void updateInternalBypassDelay(const NatAmbioStereoConfig& config);
    void processInternalBypassDelay(const juce::AudioBuffer<float>& input,
                                    int numSamples,
                                    bool writeDelayedDry);
    void applySmoothedOutputTrim(juce::AudioBuffer<float>& buffer, int numSamples);
    void applyBypassCrossfade(juce::AudioBuffer<float>& buffer, int numSamples, bool targetBypassed);
    void registerParameterListeners();
    void unregisterParameterListeners();
    void openSharedRealtimeState(bool createForWriter = false);
    void closeSharedRealtimeState();
    void publishLocalLiveStereoState(const RealtimeVisualization& visualization) noexcept;
    void publishLocalPcaState(const RealtimePcaVisualization& visualization) noexcept;
    void clearLocalLiveStereoState() noexcept;
    friend struct NatAmbioTelemetryTestAccess;
    enum class SharedWriterLeaseStatus { unavailable, inactive, active, busy };
    SharedWriterLeaseStatus readSharedWriterLease(size_t index, std::uint64_t now,
                                                   std::uint64_t& ownerSessionId,
                                                   std::uint32_t& ownerProcessId,
                                                   std::uint32_t& ownerGeneration) const noexcept;
    void publishSharedWriterDirectory(size_t index, std::uint64_t now,
                                      bool signalPresent) noexcept;
    void publishSharedRealtimeState(float peakLevel,
                                    bool signalPresent,
                                    const RealtimeVisualization* visualization,
                                    const RealtimePcaVisualization* pcaVisualization) noexcept;
    bool readSharedRealtimeState(RealtimeDiagnostics& diagnostics, float& peakLevel) const noexcept;
    bool readSharedLiveStereoState(RealtimeVisualization& visualization) const noexcept;
    bool readSharedPcaState(RealtimePcaVisualization& visualization) const noexcept;
    bool canDiscoverAnonymousTelemetryWriter() const noexcept;
    bool isEligibleAnonymousTelemetryWriterProcess(std::uint32_t processId) const noexcept;
    juce::String findUniqueActiveTelemetryWriter() const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};
