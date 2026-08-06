#include "DSP/NatAmbio/NatAmbioCoreProcessor.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

namespace {
constexpr int kSampleRate = 48000;
constexpr int kBlockSize = 256;

NatAmbioStereoConfig safeConfig()
{
    NatAmbioStereoConfig config;
    config.nae_enabled = true;
    config.xtc_enabled = true;
    config.nae.gain_main = 0.0;
    config.nae.gain_amb = 0.0;
    config.nae.steps_length = 5 * kBlockSize;
    config.xtc.itd_us = 237;
    config.xtc.ild_db = 10.0;
    config.xtc.ild_alpha = 1.8;
    config.xtc.azimuth_deg = 27;
    config.xtc.filter_len = 1024;
    config.xtc.amount = 1.0f;
    return config;
}

bool finiteOutput(const std::vector<float>& left, const std::vector<float>& right)
{
    for (size_t i = 0; i < left.size(); ++i) {
        if (!std::isfinite(left[i]) || !std::isfinite(right[i]))
            return false;
    }
    return true;
}

bool boundedOutput(const std::vector<float>& left,
                   const std::vector<float>& right,
                   float absoluteLimit)
{
    for (size_t i = 0; i < left.size(); ++i) {
        if (std::abs(left[i]) > absoluteLimit || std::abs(right[i]) > absoluteLimit)
            return false;
    }
    return true;
}

bool hasSignal(const std::vector<float>& left, const std::vector<float>& right)
{
    for (size_t i = 0; i < left.size(); ++i) {
        if (std::abs(left[i]) > 1.0e-6f || std::abs(right[i]) > 1.0e-6f)
            return true;
    }
    return false;
}

bool runPathologicalInput()
{
    auto config = safeConfig();
    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    std::vector<float> left(kBlockSize * 8, 0.0f);
    std::vector<float> right(left.size(), 0.0f);
    const float values[] = {
        0.0f,
        1.0f,
        -1.0f,
        1000000.0f,
        -1000000.0f,
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN(),
    };
    for (size_t i = 0; i < left.size(); ++i) {
        left[i] = values[i % std::size(values)];
        right[i] = values[(i + 3) % std::size(values)];
    }

    std::vector<float> outL(left.size(), 0.0f);
    std::vector<float> outR(right.size(), 0.0f);
    processor.process(left.data(), right.data(), outL.data(), outR.data(),
                      static_cast<int>(left.size()), config);

    if (!finiteOutput(outL, outR)) {
        std::fprintf(stderr, "pathological input produced non-finite output\n");
        return false;
    }
    return true;
}

bool runSustainedDc()
{
    auto config = safeConfig();
    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    std::vector<float> left(kBlockSize, 0.25f);
    std::vector<float> right(kBlockSize, -0.125f);
    std::vector<float> outL(kBlockSize, 0.0f);
    std::vector<float> outR(kBlockSize, 0.0f);

    for (int block = 0; block < 128; ++block) {
        if (block == 64) {
            std::fill(left.begin(), left.end(), -0.25f);
            std::fill(right.begin(), right.end(), 0.125f);
        }

        processor.process(left.data(), right.data(), outL.data(), outR.data(),
                          kBlockSize, config);
        if (!finiteOutput(outL, outR) || !boundedOutput(outL, outR, 8.0f)) {
            std::fprintf(stderr, "sustained DC produced non-finite or unbounded output\n");
            return false;
        }
    }
    return true;
}

bool runDenormalInput()
{
    auto config = safeConfig();
    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    const float tiny = std::numeric_limits<float>::denorm_min();
    std::vector<float> left(kBlockSize, 0.0f);
    std::vector<float> right(kBlockSize, 0.0f);
    std::vector<float> outL(kBlockSize, 0.0f);
    std::vector<float> outR(kBlockSize, 0.0f);

    for (int block = 0; block < 64; ++block) {
        for (int i = 0; i < kBlockSize; ++i) {
            const float sign = ((block * kBlockSize + i) & 1) == 0 ? 1.0f : -1.0f;
            left[static_cast<size_t>(i)] = sign * tiny;
            right[static_cast<size_t>(i)] = -sign * tiny;
        }

        processor.process(left.data(), right.data(), outL.data(), outR.data(),
                          kBlockSize, config);
        if (!finiteOutput(outL, outR) || !boundedOutput(outL, outR, 1.0e-3f)) {
            std::fprintf(stderr, "denormal input produced non-finite or excessive output\n");
            return false;
        }
    }
    return true;
}

bool runImpulse()
{
    auto config = safeConfig();
    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    std::vector<float> left(kBlockSize * 16, 0.0f);
    std::vector<float> right(left.size(), 0.0f);
    left[0] = 1.0f;
    right[13] = -0.5f;

    std::vector<float> outL(left.size(), 0.0f);
    std::vector<float> outR(right.size(), 0.0f);
    processor.process(left.data(), right.data(), outL.data(), outR.data(),
                      static_cast<int>(left.size()), config);

    if (!finiteOutput(outL, outR)) {
        std::fprintf(stderr, "impulse produced non-finite output\n");
        return false;
    }
    if (!hasSignal(outL, outR)) {
        std::fprintf(stderr, "impulse produced silence\n");
        return false;
    }
    return true;
}

bool runVariableBlocks()
{
    auto config = safeConfig();
    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    constexpr int total = 4096;
    std::vector<float> left(total, 0.0f);
    std::vector<float> right(total, 0.0f);
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(kSampleRate);
        left[static_cast<size_t>(i)] = static_cast<float>(0.25 * std::sin(2.0 * M_PI * 997.0 * t));
        right[static_cast<size_t>(i)] = static_cast<float>(0.20 * std::sin(2.0 * M_PI * 1361.0 * t + 0.4));
    }

    std::vector<float> outL(total, 0.0f);
    std::vector<float> outR(total, 0.0f);
    const int pattern[] = {31, 257, 64, 19, 512, 73};
    int offset = 0;
    int patternIndex = 0;
    while (offset < total) {
        const int frames = std::min(pattern[patternIndex % std::size(pattern)], total - offset);
        processor.process(left.data() + offset, right.data() + offset,
                          outL.data() + offset, outR.data() + offset,
                          frames, config);
        offset += frames;
        ++patternIndex;
    }

    if (!finiteOutput(outL, outR)) {
        std::fprintf(stderr, "variable block processing produced non-finite output\n");
        return false;
    }
    return true;
}

bool runHotSignalTransparency()
{
    NatAmbioStereoConfig config;
    config.nae_enabled = false;
    config.xtc_enabled = false;

    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    std::vector<float> left(kBlockSize, 0.0f);
    std::vector<float> right(kBlockSize, 0.0f);
    for (int i = 0; i < kBlockSize; ++i) {
        left[static_cast<size_t>(i)] = (i & 1) != 0 ? 4.25f : -3.5f;
        right[static_cast<size_t>(i)] = (i & 1) != 0 ? -6.0f : 5.5f;
    }

    std::vector<float> outL(kBlockSize, 0.0f);
    std::vector<float> outR(kBlockSize, 0.0f);
    processor.process(left.data(), right.data(), outL.data(), outR.data(),
                      kBlockSize, config);

    for (int i = 0; i < kBlockSize; ++i) {
        const auto index = static_cast<size_t>(i);
        if (outL[index] != left[index] || outR[index] != right[index]) {
            std::fprintf(stderr, "finite hot signal was clipped at sample %d\n", i);
            return false;
        }
    }
    return true;
}

bool runDeterministicAdapter()
{
    auto config = safeConfig();
    config.xtc.filter_len = 512;
    constexpr int total = 32 * kBlockSize;

    std::vector<float> left(total, 0.0f);
    std::vector<float> right(total, 0.0f);
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(kSampleRate);
        left[static_cast<size_t>(i)] = static_cast<float>(
            0.21 * std::sin(2.0 * M_PI * 431.0 * t)
            + 0.07 * std::sin(2.0 * M_PI * 1709.0 * t));
        right[static_cast<size_t>(i)] = static_cast<float>(
            0.18 * std::sin(2.0 * M_PI * 619.0 * t + 0.2)
            - 0.06 * std::sin(2.0 * M_PI * 1237.0 * t));
    }

    auto render = [&](const int* pattern, int patternSize,
                      std::vector<float>& outL, std::vector<float>& outR) {
        NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
        processor.configureXtc(config.xtc);
        int offset = 0;
        int patternIndex = 0;
        while (offset < total) {
            const int frames = std::min(pattern[patternIndex++ % patternSize], total - offset);
            processor.process(left.data() + offset, right.data() + offset,
                              outL.data() + offset, outR.data() + offset,
                              frames, config);
            offset += frames;
        }
        return processor.getLatencySamples(config);
    };

    const int fixedPattern[] = {kBlockSize};
    const int variablePattern[] = {31, 257, 64, 19, 512, 73};
    std::vector<float> fixedL(total, 0.0f), fixedR(total, 0.0f);
    std::vector<float> variableL(total, 0.0f), variableR(total, 0.0f);
    const int fixedLatency = render(fixedPattern, static_cast<int>(std::size(fixedPattern)),
                                    fixedL, fixedR);
    const int variableLatency = render(variablePattern, static_cast<int>(std::size(variablePattern)),
                                       variableL, variableR);

    const int expectedLatency = 5 * kBlockSize;
    if (fixedLatency != expectedLatency || variableLatency != expectedLatency) {
        std::fprintf(stderr,
                     "adapter latency mismatch: fixed=%d variable=%d expected=%d\n",
                     fixedLatency, variableLatency, expectedLatency);
        return false;
    }

    double maxError = 0.0;
    for (int i = 0; i < total; ++i) {
        const auto index = static_cast<size_t>(i);
        maxError = std::max(maxError,
                            std::abs(static_cast<double>(fixedL[index] - variableL[index])));
        maxError = std::max(maxError,
                            std::abs(static_cast<double>(fixedR[index] - variableR[index])));
    }
    if (maxError > 1.0e-6) {
        std::fprintf(stderr, "fixed/variable callback output mismatch: %.9g\n", maxError);
        return false;
    }

    // XTC-only accepts partial callbacks directly and must remain zero-latency
    // while producing the same stream as fixed callbacks.
    config.nae_enabled = false;
    std::fill(fixedL.begin(), fixedL.end(), 0.0f);
    std::fill(fixedR.begin(), fixedR.end(), 0.0f);
    std::fill(variableL.begin(), variableL.end(), 0.0f);
    std::fill(variableR.begin(), variableR.end(), 0.0f);
    const int xtcFixedLatency = render(fixedPattern, static_cast<int>(std::size(fixedPattern)),
                                       fixedL, fixedR);
    const int xtcVariableLatency = render(variablePattern,
                                          static_cast<int>(std::size(variablePattern)),
                                          variableL, variableR);
    if (xtcFixedLatency != 0 || xtcVariableLatency != 0) {
        std::fprintf(stderr,
                     "XTC-only latency mismatch: fixed=%d variable=%d expected=0\n",
                     xtcFixedLatency, xtcVariableLatency);
        return false;
    }

    maxError = 0.0;
    for (int i = 0; i < total; ++i) {
        const auto index = static_cast<size_t>(i);
        maxError = std::max(maxError,
                            std::abs(static_cast<double>(fixedL[index] - variableL[index])));
        maxError = std::max(maxError,
                            std::abs(static_cast<double>(fixedR[index] - variableR[index])));
    }
    if (maxError > 1.0e-6) {
        std::fprintf(stderr, "XTC-only fixed/variable output mismatch: %.9g\n", maxError);
        return false;
    }
    return true;
}

bool naeGainRampMatchesPerSample(int blockSize)
{
    NatAmbioStereoConfig baselineConfig;
    baselineConfig.nae_enabled = true;
    baselineConfig.xtc_enabled = false;
    baselineConfig.nae.steps_length = blockSize;
    baselineConfig.nae.gain_main = 0.0;
    baselineConfig.nae.gain_amb = 0.0;
    auto steppedConfig = baselineConfig;

    NatAmbioCoreProcessor baseline(kSampleRate, blockSize);
    NatAmbioCoreProcessor stepped(kSampleRate, blockSize);
    std::vector<float> inL(static_cast<size_t>(blockSize), 0.25f);
    std::vector<float> inR(static_cast<size_t>(blockSize), 0.25f);
    std::vector<float> baselineL(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> baselineR(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> steppedL(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> steppedR(static_cast<size_t>(blockSize), 0.0f);

    for (int block = 0; block < 4; ++block) {
        baseline.process(inL.data(), inR.data(), baselineL.data(), baselineR.data(),
                         blockSize, baselineConfig);
        stepped.process(inL.data(), inR.data(), steppedL.data(), steppedR.data(),
                        blockSize, steppedConfig);
    }

    steppedConfig.nae.gain_main = -12.0;
    steppedConfig.nae.gain_amb = -12.0;

    // The first call computes the ramp behind the deterministic adapter; the
    // second exposes that first automated frame to the host.
    for (int call = 0; call < 2; ++call) {
        baseline.process(inL.data(), inR.data(), baselineL.data(), baselineR.data(),
                         blockSize, baselineConfig);
        stepped.process(inL.data(), inR.data(), steppedL.data(), steppedR.data(),
                        blockSize, steppedConfig);
    }

    double peakError = 0.0;
    for (int i = 0; i < blockSize; ++i) {
        const auto index = static_cast<size_t>(i);
        if (std::abs(baselineL[index]) < 1.0e-6f || std::abs(baselineR[index]) < 1.0e-6f)
            return false;
        const double expectedDb = -12.0 * (1.0 - std::exp(-static_cast<double>(i + 1) / 480.0));
        const double expectedGain = std::pow(10.0, expectedDb / 20.0);
        peakError = std::max(peakError,
                             std::abs(static_cast<double>(steppedL[index] / baselineL[index]) - expectedGain));
        peakError = std::max(peakError,
                             std::abs(static_cast<double>(steppedR[index] / baselineR[index]) - expectedGain));
    }

    if (peakError > 2.0e-5) {
        std::fprintf(stderr, "per-sample NAE smoothing mismatch at block %d: %.9g\n",
                     blockSize, peakError);
        return false;
    }
    return true;
}

double xtcAmountAtTenMilliseconds(int blockSize)
{
    NatAmbioStereoConfig dryConfig;
    dryConfig.nae_enabled = false;
    dryConfig.xtc_enabled = true;
    dryConfig.xtc = safeConfig().xtc;
    dryConfig.xtc.filter_len = 512;
    dryConfig.xtc.amount = 0.0f;
    NatAmbioStereoConfig wetConfig = dryConfig;
    wetConfig.xtc.amount = 1.0f;
    NatAmbioStereoConfig rampConfig = dryConfig;

    NatAmbioCoreProcessor dry(kSampleRate, blockSize);
    NatAmbioCoreProcessor wet(kSampleRate, blockSize);
    NatAmbioCoreProcessor ramp(kSampleRate, blockSize);
    dry.configureXtc(dryConfig.xtc);
    wet.configureXtc(wetConfig.xtc);
    ramp.configureXtc(rampConfig.xtc);

    std::vector<float> inL(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> inR(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> dryL(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> dryR(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> wetL(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> wetR(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> rampL(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> rampR(static_cast<size_t>(blockSize), 0.0f);

    int absoluteSample = 0;
    auto processBlock = [&]() {
        for (int i = 0; i < blockSize; ++i, ++absoluteSample) {
            const double t = static_cast<double>(absoluteSample) / kSampleRate;
            inL[static_cast<size_t>(i)] = static_cast<float>(
                0.20 * std::sin(2.0 * M_PI * 487.0 * t)
                + 0.08 * std::sin(2.0 * M_PI * 2017.0 * t));
            inR[static_cast<size_t>(i)] = static_cast<float>(
                0.16 * std::sin(2.0 * M_PI * 739.0 * t + 0.37));
        }
        dry.process(inL.data(), inR.data(), dryL.data(), dryR.data(), blockSize, dryConfig);
        wet.process(inL.data(), inR.data(), wetL.data(), wetR.data(), blockSize, wetConfig);
        ramp.process(inL.data(), inR.data(), rampL.data(), rampR.data(), blockSize, rampConfig);
    };

    const int warmBlocks = (4800 + blockSize - 1) / blockSize;
    for (int block = 0; block < warmBlocks; ++block)
        processBlock();

    rampConfig.xtc.amount = 1.0f;
    const int blocksInTenMilliseconds = 480 / blockSize;
    for (int block = 0; block < blocksInTenMilliseconds; ++block)
        processBlock();

    const auto index = static_cast<size_t>(blockSize - 1);
    const double wetDeltaL = static_cast<double>(wetL[index] - dryL[index]);
    const double wetDeltaR = static_cast<double>(wetR[index] - dryR[index]);
    const double rampDeltaL = static_cast<double>(rampL[index] - dryL[index]);
    const double rampDeltaR = static_cast<double>(rampR[index] - dryR[index]);
    const double denominator = wetDeltaL * wetDeltaL + wetDeltaR * wetDeltaR;
    return denominator > 1.0e-12
        ? (rampDeltaL * wetDeltaL + rampDeltaR * wetDeltaR) / denominator
        : 0.0;
}

bool runSmoothingTiming()
{
    const double xtc48 = xtcAmountAtTenMilliseconds(48);
    const double xtc96 = xtcAmountAtTenMilliseconds(96);
    const double expectedXtc = 1.0 - std::exp(-1.0);
    const bool nae512 = naeGainRampMatchesPerSample(512);
    const bool nae1024 = naeGainRampMatchesPerSample(1024);

    if (!nae512
        || !nae1024
        || std::abs(xtc48 - expectedXtc) > 0.02
        || std::abs(xtc96 - expectedXtc) > 0.02
        || std::abs(xtc48 - xtc96) > 0.005) {
        std::fprintf(stderr,
                     "10 ms smoothing mismatch: nae512=%d nae1024=%d xtc48=%.6f xtc96=%.6f expected_xtc=%.6f\n",
                     nae512 ? 1 : 0, nae1024 ? 1 : 0, xtc48, xtc96, expectedXtc);
        return false;
    }
    return true;
}

bool runWarmXtcSwap()
{
    NatAmbioStereoConfig config;
    config.nae_enabled = false;
    config.xtc_enabled = true;
    config.xtc = safeConfig().xtc;
    config.xtc.filter_len = 4096;
    config.xtc.amount = 1.0f;

    auto runScenario = [&](int fullBlocks, bool checkLifetime, const char* label) {
        NatAmbioCoreProcessor reference(kSampleRate, kBlockSize);
        NatAmbioCoreProcessor swapped(kSampleRate, kBlockSize);
        reference.configureXtc(config.xtc);
        swapped.configureXtc(config.xtc);

        std::vector<float> inL(kBlockSize, 0.0f), inR(kBlockSize, 0.0f);
        std::vector<float> refL(kBlockSize, 0.0f), refR(kBlockSize, 0.0f);
        std::vector<float> swapL(kBlockSize, 0.0f), swapR(kBlockSize, 0.0f);
        int absoluteSample = 0;
        auto processSamples = [&](int count) {
            for (int i = 0; i < count; ++i, ++absoluteSample) {
                const double t = static_cast<double>(absoluteSample) / kSampleRate;
                inL[static_cast<size_t>(i)] = static_cast<float>(
                    0.24 * std::sin(2.0 * M_PI * 509.0 * t)
                    + 0.08 * std::sin(2.0 * M_PI * 2203.0 * t));
                inR[static_cast<size_t>(i)] = static_cast<float>(
                    0.19 * std::sin(2.0 * M_PI * 761.0 * t + 0.41));
            }
            reference.process(inL.data(), inR.data(), refL.data(), refR.data(), count, config);
            swapped.process(inL.data(), inR.data(), swapL.data(), swapR.data(), count, config);
        };

        double maxError = 0.0;
        auto compare = [&](int count) {
            for (int i = 0; i < count; ++i) {
                const auto index = static_cast<size_t>(i);
                if (!std::isfinite(swapL[index]) || !std::isfinite(swapR[index]))
                    return false;
                maxError = std::max(maxError,
                                    std::abs(static_cast<double>(refL[index] - swapL[index])));
                maxError = std::max(maxError,
                                    std::abs(static_cast<double>(refR[index] - swapR[index])));
            }
            return true;
        };

        for (int block = 0; block < fullBlocks; ++block)
            processSamples(kBlockSize);
        processSamples(73);

        auto replacement = std::make_unique<XtcProcessor>(kSampleRate, kBlockSize);
        replacement->configure(config.xtc);
        swapped.setXtcProcessor(std::move(replacement));

        const int postSwapPattern[] = {31, 225, 73, 183, 256, 19, 237, 128};
        for (const int count : postSwapPattern) {
            processSamples(count);
            if (!compare(count)) {
                std::fprintf(stderr, "%s XTC hot swap produced non-finite output\n", label);
                return false;
            }
        }
        // The wrapped 64-block history drains at a net three blocks per call;
        // this also covers the two-block crossfade after catch-up.
        for (int block = 0; block < 32; ++block) {
            processSamples(kBlockSize);
            if (!compare(kBlockSize))
                return false;
        }

        if (maxError > 2.0e-5) {
            std::fprintf(stderr, "%s XTC hot swap lost FIR history/phase: %.9g\n",
                         label, maxError);
            return false;
        }

        if (!checkLifetime)
            return true;

        auto secondReplacement = std::make_unique<XtcProcessor>(kSampleRate, kBlockSize);
        secondReplacement->configure(config.xtc);
        swapped.setXtcProcessor(std::move(secondReplacement));
        for (int block = 0; block < 32; ++block) {
            processSamples(kBlockSize);
            if (!compare(kBlockSize))
                return false;
        }

        auto thirdReplacement = std::make_unique<XtcProcessor>(kSampleRate, kBlockSize);
        thirdReplacement->configure(config.xtc);
        swapped.setXtcProcessor(std::move(thirdReplacement));
        return true;
    };

    return runScenario(16, true, "partial-history")
        && runScenario(66, false, "wrapped-history");
}

bool runXtcOwnershipMailbox()
{
    NatAmbioStereoConfig config;
    config.nae_enabled = false;
    config.xtc_enabled = true;
    config.xtc = safeConfig().xtc;
    config.xtc.filter_len = XTC_FILTER_LEN_MIN;
    config.xtc.amount = 1.0f;

    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    std::vector<float> inL(kBlockSize, 0.0f), inR(kBlockSize, 0.0f);
    std::vector<float> outL(kBlockSize, 0.0f), outR(kBlockSize, 0.0f);
    int absoluteSample = 0;
    auto processBlock = [&]() {
        for (int i = 0; i < kBlockSize; ++i, ++absoluteSample) {
            const double t = static_cast<double>(absoluteSample) / kSampleRate;
            inL[static_cast<size_t>(i)] = static_cast<float>(
                0.23 * std::sin(2.0 * M_PI * 503.0 * t)
                + 0.07 * std::sin(2.0 * M_PI * 1999.0 * t));
            inR[static_cast<size_t>(i)] = static_cast<float>(
                0.18 * std::sin(2.0 * M_PI * 733.0 * t + 0.31));
        }
        processor.process(inL.data(), inR.data(), outL.data(), outR.data(),
                          kBlockSize, config);
        return finiteOutput(outL, outR);
    };

    for (int block = 0; block < 24; ++block) {
        if (!processBlock())
            return false;
    }

    // A null owner is an explicit disable command, distinct from an empty
    // mailbox. Let the dry crossfade finish and verify that no stale processor
    // command is resurrected.
    processor.setXtcProcessor(std::unique_ptr<XtcProcessor> {});
    for (int block = 0; block < 8; ++block) {
        if (!processBlock())
            return false;
    }
    double disabledError = 0.0;
    if (!processBlock())
        return false;
    for (int i = 0; i < kBlockSize; ++i) {
        const auto index = static_cast<size_t>(i);
        disabledError = std::max(disabledError,
                                 std::abs(static_cast<double>(outL[index] - inL[index])));
        disabledError = std::max(disabledError,
                                 std::abs(static_cast<double>(outR[index] - inR[index])));
    }
    if (disabledError != 0.0) {
        std::fprintf(stderr, "XTC disable command was not dry: %.9g\n", disabledError);
        return false;
    }

    auto enabled = std::make_unique<XtcProcessor>(kSampleRate, kBlockSize);
    enabled->configure(config.xtc);
    processor.setXtcProcessor(std::move(enabled));
    for (int block = 0; block < 40; ++block) {
        if (!processBlock())
            return false;
    }

    double enabledDelta = 0.0;
    if (!processBlock())
        return false;
    for (int i = 0; i < kBlockSize; ++i) {
        const auto index = static_cast<size_t>(i);
        enabledDelta += std::abs(static_cast<double>(outL[index] - inL[index]));
        enabledDelta += std::abs(static_cast<double>(outR[index] - inR[index]));
    }
    if (enabledDelta < 1.0e-3) {
        std::fprintf(stderr, "XTC re-enable command remained dry: %.9g\n", enabledDelta);
        return false;
    }

    // Publish prepared owners while the main thread continuously processes.
    // Rapid exchanges intentionally exercise coalescing, disable tokens, the
    // one-slot retirement backpressure, and final lifecycle reclamation.
    constexpr int concurrentRequests = 24;
    constexpr int checkpointInterval = 4;
    constexpr int blocksPerCheckpoint = 40;
    constexpr int finalDisableEpoch = concurrentRequests + 1;

    std::atomic<bool> start { false };
    std::atomic<int> publishedEpoch { 0 };
    std::atomic<int> acknowledgedEpoch { 0 };
    std::atomic<bool> producerDone { false };
    std::thread producer([&] {
        while (!start.load(std::memory_order_acquire))
            std::this_thread::yield();

        for (int request = 0; request < concurrentRequests; ++request) {
            if (request % 7 == 3) {
                processor.setXtcProcessor(std::unique_ptr<XtcProcessor> {});
            } else {
                auto replacementConfig = config.xtc;
                replacementConfig.itd_us += request % 5;
                replacementConfig.azimuth_deg += request % 3;
                auto replacement = std::make_unique<XtcProcessor>(kSampleRate, kBlockSize);
                replacement->configure(replacementConfig);
                processor.setXtcProcessor(std::move(replacement));
            }

            const int epoch = request + 1;
            publishedEpoch.store(epoch, std::memory_order_release);
            if (epoch % checkpointInterval == 0) {
                while (acknowledgedEpoch.load(std::memory_order_acquire) < epoch)
                    std::this_thread::yield();
            }
        }

        // Make the final concurrent command observable. The audio side must
        // claim this disable after all coalesced replacements, not merely keep
        // processing through an arbitrary earlier owner.
        processor.setXtcProcessor(std::unique_ptr<XtcProcessor> {});
        publishedEpoch.store(finalDisableEpoch, std::memory_order_release);
        while (acknowledgedEpoch.load(std::memory_order_acquire) < finalDisableEpoch)
            std::this_thread::yield();
        producerDone.store(true, std::memory_order_release);
    });

    start.store(true, std::memory_order_release);
    bool finite = true;
    int acknowledged = 0;
    while (!producerDone.load(std::memory_order_acquire)
           || acknowledged < publishedEpoch.load(std::memory_order_acquire)) {
        const int published = publishedEpoch.load(std::memory_order_acquire);
        if (published <= acknowledged) {
            std::this_thread::yield();
            continue;
        }

        // Claim at least one published command before releasing a checkpoint.
        // Continue processing after the acknowledgement so the producer can
        // publish the next burst while warming/crossfade/retirement advances.
        finite = processBlock() && finite;
        acknowledged = published;
        acknowledgedEpoch.store(acknowledged, std::memory_order_release);
        for (int block = 1; block < blocksPerCheckpoint; ++block)
            finite = processBlock() && finite;
    }
    producer.join();

    // Drain the last disable even if it arrived behind an in-flight warm/fade.
    for (int block = 0; block < 96; ++block)
        finite = processBlock() && finite;
    if (!finite) {
        std::fprintf(stderr, "concurrent XTC mailbox processing produced non-finite output\n");
        return false;
    }

    double finalDisabledError = 0.0;
    if (!processBlock())
        return false;
    for (int i = 0; i < kBlockSize; ++i) {
        const auto index = static_cast<size_t>(i);
        finalDisabledError = std::max(
            finalDisabledError,
            std::abs(static_cast<double>(outL[index] - inL[index])));
        finalDisabledError = std::max(
            finalDisabledError,
            std::abs(static_cast<double>(outR[index] - inR[index])));
    }
    if (finalDisabledError != 0.0) {
        std::fprintf(stderr, "final coalesced disable command was not installed: %.9g\n",
                     finalDisabledError);
        return false;
    }

    auto finalReplacement = std::make_unique<XtcProcessor>(kSampleRate, kBlockSize);
    finalReplacement->configure(config.xtc);
    processor.setXtcProcessor(std::move(finalReplacement));
    for (int block = 0; block < 96; ++block) {
        if (!processBlock())
            return false;
    }

    enabledDelta = 0.0;
    if (!processBlock())
        return false;
    for (int i = 0; i < kBlockSize; ++i) {
        const auto index = static_cast<size_t>(i);
        enabledDelta += std::abs(static_cast<double>(outL[index] - inL[index]));
        enabledDelta += std::abs(static_cast<double>(outR[index] - inR[index]));
    }
    if (enabledDelta < 1.0e-3) {
        std::fprintf(stderr, "XTC mailbox did not re-enable after final disable: %.9g\n",
                     enabledDelta);
        return false;
    }

    // reset() may run on a host's realtime thread and must only return or retain
    // ownership. prepare() is the stopped-audio boundary that drains all raw
    // mailbox owners before rebuilding the core.
    processor.reset();
    auto pendingAtPrepare = std::make_unique<XtcProcessor>(kSampleRate, kBlockSize);
    pendingAtPrepare->configure(config.xtc);
    processor.setXtcProcessor(std::move(pendingAtPrepare));
    processor.prepare(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);
    if (!processBlock()) {
        std::fprintf(stderr, "XTC mailbox prepare lifecycle produced non-finite output\n");
        return false;
    }

    // Exercise coalesced pending destruction and final raw-command reclamation
    // at teardown. Leak/ownership sanitizers make this scope an explicit guard.
    {
        NatAmbioCoreProcessor teardown(kSampleRate, kBlockSize);
        auto superseded = std::make_unique<XtcProcessor>(kSampleRate, kBlockSize);
        superseded->configure(config.xtc);
        teardown.setXtcProcessor(std::move(superseded));
        teardown.setXtcProcessor(std::unique_ptr<XtcProcessor> {});
        auto pendingAtTeardown = std::make_unique<XtcProcessor>(kSampleRate, kBlockSize);
        pendingAtTeardown->configure(config.xtc);
        teardown.setXtcProcessor(std::move(pendingAtTeardown));
    }
    return true;
}

bool runWindowChanges()
{
    auto config = safeConfig();
    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    constexpr int blocks = 96;
    std::vector<float> left(kBlockSize, 0.0f);
    std::vector<float> right(kBlockSize, 0.0f);
    std::vector<float> outL(kBlockSize, 0.0f);
    std::vector<float> outR(kBlockSize, 0.0f);
    const int windowPattern[] = {5, 6, 8, 12, 20, 4, 10, 3, 15, 5};

    for (int block = 0; block < blocks; ++block) {
        if (block >= 24 && block < 24 + static_cast<int>(std::size(windowPattern)))
            config.nae.steps_length = windowPattern[block - 24] * kBlockSize;

        for (int i = 0; i < kBlockSize; ++i) {
            const double t = static_cast<double>(block * kBlockSize + i)
                / static_cast<double>(kSampleRate);
            left[static_cast<size_t>(i)] = static_cast<float>(
                0.24 * std::sin(2.0 * M_PI * 440.0 * t)
                + 0.08 * std::sin(2.0 * M_PI * 997.0 * t));
            right[static_cast<size_t>(i)] = static_cast<float>(
                0.20 * std::sin(2.0 * M_PI * 660.0 * t + 0.35)
                + 0.05 * std::sin(2.0 * M_PI * 1231.0 * t));
        }

        processor.process(left.data(), right.data(), outL.data(), outR.data(),
                          kBlockSize, config);

        if (!finiteOutput(outL, outR)) {
            std::fprintf(stderr, "window change processing produced non-finite output\n");
            return false;
        }

        if (block > 32 && !hasSignal(outL, outR)) {
            std::fprintf(stderr, "window change processing collapsed to silence\n");
            return false;
        }
    }

    return true;
}

bool isCase(const char* requested, const char* name)
{
    return std::strcmp(requested, "all") == 0 || std::strcmp(requested, name) == 0;
}
}

int main(int argc, char** argv)
{
    if (argc > 2) {
        std::fprintf(stderr,
                     "usage: NatAmbioCoreSafetyTest [pathological|dc|denormal|impulse|variable_blocks|hot_signal|deterministic_adapter|smoothing|xtc_swap|xtc_mailbox|window_changes|all]\n");
        return 2;
    }

    const char* requested = argc == 2 ? argv[1] : "all";
    bool ok = true;
    if (isCase(requested, "pathological"))
        ok = runPathologicalInput() && ok;
    if (isCase(requested, "dc"))
        ok = runSustainedDc() && ok;
    if (isCase(requested, "denormal"))
        ok = runDenormalInput() && ok;
    if (isCase(requested, "impulse"))
        ok = runImpulse() && ok;
    if (isCase(requested, "variable_blocks"))
        ok = runVariableBlocks() && ok;
    if (isCase(requested, "hot_signal"))
        ok = runHotSignalTransparency() && ok;
    if (isCase(requested, "deterministic_adapter"))
        ok = runDeterministicAdapter() && ok;
    if (isCase(requested, "smoothing"))
        ok = runSmoothingTiming() && ok;
    if (isCase(requested, "xtc_swap"))
        ok = runWarmXtcSwap() && ok;
    if (isCase(requested, "xtc_mailbox"))
        ok = runXtcOwnershipMailbox() && ok;
    if (isCase(requested, "window_changes"))
        ok = runWindowChanges() && ok;

    if (!ok)
        return 1;

    std::printf("NatAmbio core safety test passed\n");
    return 0;
}
