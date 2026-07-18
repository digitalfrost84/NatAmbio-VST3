#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

class OvrMeterState
{
public:
    struct Snapshot
    {
        float peakDb = silenceDb();
        float displayDb = silenceDb();
        float markerNorm = 0.0f;
        bool overLatched = false;
    };

    static constexpr float meterMinDb() noexcept { return -60.0f; }
    static constexpr float meterMaxDb() noexcept { return 10.0f; }
    static constexpr float silenceDb() noexcept { return -90.0f; }
    static constexpr float displayMaxDb() noexcept { return meterMaxDb(); }
    static constexpr int holdTicks() noexcept { return 18; } // 300 ms at the 60 Hz UI timer.

    static float meterNormForDb(float db) noexcept
    {
        if (!std::isfinite(db))
            db = silenceDb();

        return std::clamp((db - meterMinDb()) / (meterMaxDb() - meterMinDb()), 0.0f, 1.0f);
    }

    Snapshot update(float consumedPeak, uint64_t processBlockCount) noexcept
    {
        const bool hasPeakTelemetry = std::isfinite(consumedPeak) && consumedPeak > 0.000001f;
        const bool blocksAdvanced = processBlockCount != lastProcessBlockCount;

        if (blocksAdvanced)
            lastProcessBlockCount = processBlockCount;

        if (hasPeakTelemetry) {
            lastPeakDb = peakToDb(consumedPeak);
            noTelemetryTicks = 0;

            if (lastPeakDb >= 0.0f) {
                overLatched = true;
                overPeakDb = std::max(overPeakDb, lastPeakDb);
            }
        } else if (++noTelemetryTicks >= holdTicks()) {
            lastPeakDb = silenceDb();
        }

        const float displayDb = overLatched ? std::max(lastPeakDb, overPeakDb) : lastPeakDb;
        const float markerDb = overLatched ? overPeakDb : lastPeakDb;
        return { lastPeakDb, displayDb, meterNormForDb(markerDb), overLatched };
    }

    void clearOverLatch() noexcept
    {
        overLatched = false;
        overPeakDb = silenceDb();
    }

private:
    static float peakToDb(float peak) noexcept
    {
        const float safePeak = std::clamp(peak, 0.000001f, 16.0f);
        return std::clamp(20.0f * std::log10(safePeak), silenceDb(), displayMaxDb());
    }

    float lastPeakDb = silenceDb();
    float overPeakDb = silenceDb();
    uint64_t lastProcessBlockCount = 0;
    int noTelemetryTicks = 0;
    bool overLatched = false;
};
