#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>

class RealtimePeakLatch
{
public:
    static constexpr float maximumMeterPeak() noexcept
    {
        return 16.0f; // +24.1 dBFS, above any useful plugin meter range.
    }

    void reset() noexcept
    {
        peak.store(0.0f, std::memory_order_relaxed);
    }

    void registerPeak(float value) noexcept
    {
        if (!std::isfinite(value) || value <= 0.0f)
            return;

        value = std::min(value, maximumMeterPeak());

        auto current = peak.load(std::memory_order_relaxed);
        while (value > current
               && !peak.compare_exchange_weak(current, value,
                                              std::memory_order_relaxed,
                                              std::memory_order_relaxed)) {
        }
    }

    float consume() noexcept
    {
        return peak.exchange(0.0f, std::memory_order_relaxed);
    }

    float peek() const noexcept
    {
        return peak.load(std::memory_order_relaxed);
    }

private:
    std::atomic<float> peak { 0.0f };
};
