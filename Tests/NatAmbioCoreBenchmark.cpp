#include "DSP/NatAmbio/NaeProcessor.h"
#include "DSP/NatAmbio/NatAmbioCoreProcessor.h"
#include "DSP/NatAmbio/XtcProcessor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <vector>

namespace {

constexpr int kSampleRate = 48000;
constexpr int kBlockSize = 256;
constexpr int kBlocks = 2000;
constexpr double kPi = 3.14159265358979323846;

struct Stats {
    double ms = 0.0;
    double realtimePercent = 0.0;
    float checksum = 0.0f;
};

NatAmbioStereoConfig benchmarkConfig()
{
    NatAmbioStereoConfig config;
    config.nae_enabled = true;
    config.xtc_enabled = true;
    config.nae.gain_main = -3.0;
    config.nae.gain_amb = -3.0;
    config.nae.steps_length = 5 * kBlockSize;
    config.xtc.itd_us = 230;
    config.xtc.ild_db = 18.0;
    config.xtc.ild_alpha = 2.0;
    config.xtc.azimuth_deg = 27;
    config.xtc.filter_len = 4096;
    config.xtc.amount = 1.0f;
    return config;
}

void fillInput(std::vector<float>& left, std::vector<float>& right)
{
    for (int i = 0; i < kBlockSize; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(kSampleRate);
        const double mid = 0.22 * std::sin(2.0 * kPi * 440.0 * t)
            + 0.08 * std::sin(2.0 * kPi * 997.0 * t + 0.3);
        const double side = 0.12 * std::sin(2.0 * kPi * 1511.0 * t + 0.7);
        left[static_cast<size_t>(i)] = static_cast<float>(mid + side);
        right[static_cast<size_t>(i)] = static_cast<float>(mid - side);
    }
}

template <typename Fn>
Stats timeBlocks(Fn&& fn)
{
    std::vector<double> runs;
    runs.reserve(5);
    float checksum = 0.0f;

    for (int run = 0; run < 5; ++run) {
        const auto start = std::chrono::steady_clock::now();
        checksum += fn();
        const auto end = std::chrono::steady_clock::now();
        runs.push_back(std::chrono::duration<double, std::milli>(end - start).count());
    }

    std::sort(runs.begin(), runs.end());
    const double medianMs = runs[runs.size() / 2];
    const double audioMs = (static_cast<double>(kBlocks * kBlockSize) * 1000.0) / kSampleRate;
    return { medianMs, medianMs * 100.0 / audioMs, checksum };
}

Stats benchmarkNae(const NatAmbioStereoConfig& config)
{
    std::vector<float> left(kBlockSize), right(kBlockSize), outL(kBlockSize), outR(kBlockSize);
    fillInput(left, right);

    return timeBlocks([&]() {
        NaeProcessor processor(kSampleRate, kBlockSize);
        float checksum = 0.0f;
        for (int block = 0; block < kBlocks; ++block) {
            processor.process(left.data(), right.data(), outL.data(), outR.data(), kBlockSize, config.nae);
            checksum += outL[static_cast<size_t>((block * 17) % kBlockSize)];
        }
        return checksum;
    });
}

Stats benchmarkXtc(const NatAmbioStereoConfig& config)
{
    std::vector<float> left(kBlockSize), right(kBlockSize), outL(kBlockSize), outR(kBlockSize);
    fillInput(left, right);

    return timeBlocks([&]() {
        XtcProcessor processor(kSampleRate, kBlockSize);
        processor.configure(config.xtc);
        float checksum = 0.0f;
        for (int block = 0; block < kBlocks; ++block) {
            processor.process(left.data(), right.data(), outL.data(), outR.data(), kBlockSize, config.xtc);
            checksum += outL[static_cast<size_t>((block * 17) % kBlockSize)];
        }
        return checksum;
    });
}

Stats benchmarkCore(const NatAmbioStereoConfig& config)
{
    std::vector<float> left(kBlockSize), right(kBlockSize), outL(kBlockSize), outR(kBlockSize);
    fillInput(left, right);

    return timeBlocks([&]() {
        NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
        processor.configureXtc(config.xtc);
        float checksum = 0.0f;
        for (int block = 0; block < kBlocks; ++block) {
            processor.process(left.data(), right.data(), outL.data(), outR.data(), kBlockSize, config);
            checksum += outL[static_cast<size_t>((block * 17) % kBlockSize)];
        }
        return checksum;
    });
}

void printStats(const char* name, const Stats& stats)
{
    std::printf("%-8s median_ms=%8.3f realtime_cpu=%6.3f%% checksum=% .6f\n",
                name,
                stats.ms,
                stats.realtimePercent,
                static_cast<double>(stats.checksum));
}

} // namespace

int main()
{
    const auto config = benchmarkConfig();
    printStats("NAE", benchmarkNae(config));
    printStats("XTC", benchmarkXtc(config));
    printStats("CORE", benchmarkCore(config));
    return 0;
}
