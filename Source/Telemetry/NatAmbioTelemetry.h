#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace natambio::telemetry {
constexpr std::uint32_t kMagic = 0x4E41544Du; // NATM
constexpr std::uint16_t kAbiVersion = 2;
constexpr std::uint64_t kStaleAfterMs = 3000;

// Fixed-width ABI shared only by NatAmbio's processing and editor instances.
// sequence is a Windows Interlocked seqlock counter, not a C++ atomic object.
struct SharedState final {
    volatile std::int32_t sequence;
    std::uint32_t magic;
    std::uint16_t abiVersion;
    std::uint16_t structureSize;
    std::uint64_t heartbeatMs;
    std::uint64_t processBlockCount;
    std::uint64_t overBudgetBlockCount;
    std::uint64_t maxBlockTimeUs;
    std::uint64_t averageBlockTimeUs;
    float peakLevel;
    float cpuPercent; // zero when realtime diagnostics are disabled
    std::int32_t lastBlockSize;
    std::uint32_t reserved;
    std::uint64_t writerSessionId;
};
static_assert(std::is_standard_layout_v<SharedState>);
static_assert(std::is_trivially_copyable_v<SharedState>);
static_assert(alignof(SharedState) == 8, "Telemetry ABI alignment changed");
static_assert(sizeof(SharedState) == 80, "Telemetry ABI size changed");
static_assert(offsetof(SharedState, sequence) == 0);
static_assert(offsetof(SharedState, heartbeatMs) == 16);
static_assert(offsetof(SharedState, writerSessionId) == 72);

// Live audio uses a companion mapping. Each ABI revision uses an isolated
// mapping name so older loaded processors cannot co-write a different layout.
constexpr std::uint32_t kLiveStereoMagic = 0x4E41564Cu; // NAVL
constexpr std::uint16_t kLiveStereoAbiVersion = 5;
constexpr std::size_t kLiveSpectrumBandCount = 32;

enum LiveStereoFlags : std::uint32_t
{
    liveSignalPresent       = 1u << 0,
    liveFullyBypassed       = 1u << 1,
    liveBypassTransition    = 1u << 2,
    liveTelemetryClipped    = 1u << 3,
    liveSanitizedNonFinite  = 1u << 4
};

constexpr std::uint32_t kKnownLiveStereoFlags = liveSignalPresent
                                                | liveFullyBypassed
                                                | liveBypassTransition
                                                | liveTelemetryClipped
                                                | liveSanitizedNonFinite;

struct LiveStereoState final
{
    volatile std::int32_t sequence;
    std::uint32_t magic;
    std::uint16_t abiVersion;
    std::uint16_t structureSize;
    std::uint32_t flags;
    std::uint64_t heartbeatMs;
    std::uint64_t renderedSampleCount;
    std::uint64_t writerSessionId;
    float rmsLeft;
    float rmsRight;
    float peakLeft;
    float peakRight;
    float correlation;
    float bypassDryMix;
    float spectrumMid[kLiveSpectrumBandCount];
    float spectrumSide[kLiveSpectrumBandCount];
    std::uint32_t reserved[8];
};

static_assert(std::is_standard_layout_v<LiveStereoState>);
static_assert(std::is_trivially_copyable_v<LiveStereoState>);
static_assert(alignof(LiveStereoState) == 8, "Live stereo ABI alignment changed");
static_assert(sizeof(LiveStereoState) == 352, "Live stereo ABI size changed");
static_assert(offsetof(LiveStereoState, sequence) == 0);
static_assert(offsetof(LiveStereoState, magic) == 4);
static_assert(offsetof(LiveStereoState, abiVersion) == 8);
static_assert(offsetof(LiveStereoState, structureSize) == 10);
static_assert(offsetof(LiveStereoState, flags) == 12);
static_assert(offsetof(LiveStereoState, heartbeatMs) == 16);
static_assert(offsetof(LiveStereoState, renderedSampleCount) == 24);
static_assert(offsetof(LiveStereoState, writerSessionId) == 32);
static_assert(offsetof(LiveStereoState, rmsLeft) == 40);
static_assert(offsetof(LiveStereoState, rmsRight) == 44);
static_assert(offsetof(LiveStereoState, peakLeft) == 48);
static_assert(offsetof(LiveStereoState, peakRight) == 52);
static_assert(offsetof(LiveStereoState, correlation) == 56);
static_assert(offsetof(LiveStereoState, bypassDryMix) == 60);
static_assert(offsetof(LiveStereoState, spectrumMid) == 64);
static_assert(offsetof(LiveStereoState, spectrumSide) == 192);
static_assert(offsetof(LiveStereoState, reserved) == 320);

// Raw NAE/PCA analysis uses its own companion mapping. Geometry is deliberately
// not pre-normalized here: readers receive the covariance/eigen quantities that
// the DSP actually used and choose only a visual scale.
constexpr std::uint32_t kNaePcaMagic = 0x4E415650u; // NAVP
constexpr std::uint16_t kNaePcaAbiVersion = 3;

enum NaePcaFlags : std::uint32_t
{
    naePcaValid  = 1u << 0,
    naePcaActive = 1u << 1,
    naePcaRear   = 1u << 2
};

constexpr std::uint32_t kKnownNaePcaFlags = naePcaValid | naePcaActive | naePcaRear;

struct NaePcaState final
{
    volatile std::int32_t sequence;
    std::uint32_t magic;
    std::uint16_t abiVersion;
    std::uint16_t structureSize;
    std::uint32_t flags;
    std::uint64_t heartbeatMs;
    std::uint64_t generation;
    std::uint64_t writerSessionId;
    float covMidMid;
    float covMidSide;
    float covSideSide;
    float eigenvaluePrimary;
    float eigenvalueSecondary;
    float principalMid;
    float principalSide;
    std::int32_t windowSamples;
    std::uint64_t analysisSampleCount;
    std::uint64_t presentationSampleCount;
    std::uint32_t reserved;
};

static_assert(std::is_standard_layout_v<NaePcaState>);
static_assert(std::is_trivially_copyable_v<NaePcaState>);
static_assert(alignof(NaePcaState) == 8, "NAE/PCA ABI alignment changed");
static_assert(sizeof(NaePcaState) == 96, "NAE/PCA ABI size changed");
static_assert(offsetof(NaePcaState, sequence) == 0);
static_assert(offsetof(NaePcaState, writerSessionId) == 32);
static_assert(offsetof(NaePcaState, covMidMid) == 40);
static_assert(offsetof(NaePcaState, windowSamples) == 68);
static_assert(offsetof(NaePcaState, analysisSampleCount) == 72);
static_assert(offsetof(NaePcaState, presentationSampleCount) == 80);

// Cross-process, process-activity-owned writer lease. sequence is both the
// reader seqlock and a bounded CAS writer lock. The writer holds it only while
// renewing ownership and publishing one telemetry snapshot, so ownership
// cannot change underneath an in-flight payload write.
constexpr std::uint32_t kWriterLeaseMagic = 0x4E41574Cu; // NAWL
constexpr std::uint16_t kWriterLeaseAbiVersion = 2;
constexpr std::uint64_t kWriterLeaseStaleAfterMs = kStaleAfterMs;

// reserved[0] is an ABI-compatible ownership hint. Hosts may instantiate the
// same saved stereo state once per channel pair; an active silent clone must
// not hide the clone that is carrying the audible signal.
enum WriterLeaseFlags : std::uint32_t
{
    writerLeaseSignalPresent = 1u << 0
};

constexpr std::uint32_t kKnownWriterLeaseFlags = writerLeaseSignalPresent;

struct WriterLeaseState final
{
    volatile std::int32_t sequence;
    std::uint32_t magic;
    std::uint16_t abiVersion;
    std::uint16_t structureSize;
    volatile std::uint32_t ownerProcessId;
    alignas(8) volatile std::int64_t ownerSessionId;
    volatile std::int64_t heartbeatMs;
    volatile std::uint32_t ownerGeneration;
    std::uint32_t reserved[7]; // reserved[0] contains WriterLeaseFlags
};

static_assert(std::is_standard_layout_v<WriterLeaseState>);
static_assert(std::is_trivially_copyable_v<WriterLeaseState>);
static_assert(alignof(WriterLeaseState) == 8, "Writer lease ABI alignment changed");
static_assert(sizeof(WriterLeaseState) == 64, "Writer lease ABI size changed");
static_assert(offsetof(WriterLeaseState, sequence) == 0);
static_assert(offsetof(WriterLeaseState, ownerProcessId) == 12);
static_assert(offsetof(WriterLeaseState, ownerSessionId) == 16);
static_assert(offsetof(WriterLeaseState, heartbeatMs) == 24);
static_assert(offsetof(WriterLeaseState, ownerGeneration) == 32);
static_assert(offsetof(WriterLeaseState, reserved) == 36);

// Rendezvous for split control/audio processes. Anonymous adoption is a narrow
// Equalizer APO compatibility path for its separately hosted control editor;
// ordinary plug-in hosts use only their exact saved instance ID. An eligible
// reader may adopt the sole signal-bearing system-audio writer or, when no
// signal hint is available, the sole active one. Ambiguous writers are never
// guessed.
constexpr std::uint32_t kWriterDirectoryMagic = 0x4E415744u; // NAWD
constexpr std::uint16_t kWriterDirectoryAbiVersion = 2;
constexpr std::uint32_t kWriterDirectorySlots = 8;
constexpr std::size_t kTelemetryInstanceIdBytes = 40;

enum WriterDirectorySlotFlags : std::uint32_t
{
    writerDirectorySlotActive        = 1u << 0,
    writerDirectorySlotSignalPresent = 1u << 1
};

constexpr std::uint32_t kKnownWriterDirectorySlotFlags = writerDirectorySlotActive
                                                          | writerDirectorySlotSignalPresent;

struct WriterDirectorySlot final
{
    volatile std::int32_t sequence;
    volatile std::int32_t occupied;
    std::uint64_t heartbeatMs;
    std::uint64_t writerSessionId;
    char instanceId[kTelemetryInstanceIdBytes];
    std::uint32_t flags;
    std::uint32_t ownerProcessId;
    std::uint32_t ownerGeneration;
    std::uint32_t reserved;
};

struct WriterDirectoryState final
{
    std::uint32_t magic;
    std::uint16_t abiVersion;
    std::uint16_t structureSize;
    std::uint32_t slotCount;
    volatile std::int32_t registrySequence;
    WriterDirectorySlot slots[kWriterDirectorySlots];
};

static_assert(std::is_standard_layout_v<WriterDirectorySlot>);
static_assert(std::is_trivially_copyable_v<WriterDirectorySlot>);
static_assert(sizeof(WriterDirectorySlot) == 80);
static_assert(offsetof(WriterDirectorySlot, instanceId) == 24);
static_assert(offsetof(WriterDirectorySlot, flags) == 64);
static_assert(offsetof(WriterDirectorySlot, ownerProcessId) == 68);
static_assert(offsetof(WriterDirectorySlot, ownerGeneration) == 72);
static_assert(std::is_standard_layout_v<WriterDirectoryState>);
static_assert(std::is_trivially_copyable_v<WriterDirectoryState>);
static_assert(sizeof(WriterDirectoryState) == 656);
static_assert(offsetof(WriterDirectoryState, registrySequence) == 12);
static_assert(offsetof(WriterDirectoryState, slots) == 16);
}
