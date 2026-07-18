#include "DSP/NatAmbio/XtcFilterDesigner.h"
#include "DSP/NatAmbio/PartitionedConvolver.h"
#include "DSP/NatAmbio/XtcProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

constexpr int kSampleRate = 48000;
constexpr int kBlockSize = 257;
constexpr int kBlocks = 12;
constexpr int kRealtimeTaps = 4096;  // Full configured length; no silent cap.
constexpr double kPi = 3.14159265358979323846;

XtcStereoConfig makeConfig()
{
    XtcStereoConfig config;
    config.itd_us = 230;
    config.ild_db = 18.0;
    config.ild_alpha = 2.0;
    config.azimuth_deg = 27;
    config.filter_len = 4096;
    config.amount = 0.73f;
    return config;
}

void fillInput(std::vector<float>& left, std::vector<float>& right, int block)
{
    for (int i = 0; i < kBlockSize; ++i) {
        const double t = static_cast<double>(block * kBlockSize + i) / static_cast<double>(kSampleRate);
        left[static_cast<size_t>(i)] = static_cast<float>(0.17 * std::sin(2.0 * kPi * 317.0 * t)
            + 0.09 * std::sin(2.0 * kPi * 1601.0 * t + 0.2));
        right[static_cast<size_t>(i)] = static_cast<float>(0.13 * std::sin(2.0 * kPi * 503.0 * t + 0.7)
            - 0.06 * std::sin(2.0 * kPi * 1217.0 * t));
    }
}

bool compareProcessToReference()
{
    const XtcStereoConfig config = makeConfig();
    const XtcDesignedFilters filters = XtcFilterDesigner::design(config, kSampleRate);
    const int filterLen = static_cast<int>(filters.direct.size());
    const int tapsToProcess = std::min(filterLen, kRealtimeTaps);
    const int delayBufferSize = filterLen + kBlockSize;

    std::vector<float> left(kBlockSize), right(kBlockSize);
    std::vector<float> actualL(kBlockSize), actualR(kBlockSize);
    std::vector<float> refL(kBlockSize), refR(kBlockSize);
    std::vector<float> delayL(static_cast<size_t>(delayBufferSize), 0.0f);
    std::vector<float> delayR(static_cast<size_t>(delayBufferSize), 0.0f);

    XtcProcessor processor(kSampleRate, kBlockSize);
    processor.configure(config);

    int writePos = 0;
    double rmsError = 0.0;
    double peakError = 0.0;
    int samplesChecked = 0;

    for (int block = 0; block < kBlocks; ++block) {
        fillInput(left, right, block);
        processor.process(left.data(), right.data(), actualL.data(), actualR.data(), kBlockSize, config);

        for (int n = 0; n < kBlockSize; ++n) {
            delayL[static_cast<size_t>(writePos)] = left[static_cast<size_t>(n)];
            delayR[static_cast<size_t>(writePos)] = right[static_cast<size_t>(n)];

            float leftDirect = 0.0f;
            float leftCross = 0.0f;
            float rightDirect = 0.0f;
            float rightCross = 0.0f;

            int histPos = writePos;
            for (int k = 0; k < tapsToProcess; ++k) {
                const auto tap = static_cast<size_t>(k);
                const float histL = delayL[static_cast<size_t>(histPos)];
                const float histR = delayR[static_cast<size_t>(histPos)];
                leftDirect += filters.direct[tap] * histL;
                leftCross += filters.cross[tap] * histR;
                rightDirect += filters.direct[tap] * histR;
                rightCross += filters.cross[tap] * histL;

                if (--histPos < 0)
                    histPos = delayBufferSize - 1;
            }

            const float dry = 1.0f - config.amount;
            refL[static_cast<size_t>(n)] = left[static_cast<size_t>(n)] * dry
                + (leftDirect + leftCross) * config.amount;
            refR[static_cast<size_t>(n)] = right[static_cast<size_t>(n)] * dry
                + (rightDirect + rightCross) * config.amount;

            const double errL = static_cast<double>(actualL[static_cast<size_t>(n)] - refL[static_cast<size_t>(n)]);
            const double errR = static_cast<double>(actualR[static_cast<size_t>(n)] - refR[static_cast<size_t>(n)]);
            rmsError += errL * errL + errR * errR;
            peakError = std::max(peakError, std::max(std::abs(errL), std::abs(errR)));
            samplesChecked += 2;

            if (++writePos >= delayBufferSize)
                writePos = 0;
        }
    }

    rmsError = std::sqrt(rmsError / static_cast<double>(samplesChecked));
    if (rmsError > 3.0e-6 || peakError > 2.0e-5) {
        std::fprintf(stderr, "XTC process reference failed: rms %.9g peak %.9g\n", rmsError, peakError);
        return false;
    }

    return true;
}

bool arbitraryFilterLengthDoesNotCrash()
{
    XtcStereoConfig config = makeConfig();
    config.filter_len = 4080;

    const XtcDesignedFilters filters = XtcFilterDesigner::design(config, kSampleRate);
    if (filters.direct.size() != static_cast<size_t>(config.filter_len)
        || filters.cross.size() != static_cast<size_t>(config.filter_len)) {
        std::fprintf(stderr, "XTC arbitrary-length design returned wrong filter size\n");
        return false;
    }

    for (int i = 0; i < config.filter_len; ++i) {
        if (!std::isfinite(filters.direct[static_cast<size_t>(i)])
            || !std::isfinite(filters.cross[static_cast<size_t>(i)])) {
            std::fprintf(stderr, "XTC arbitrary-length design returned non-finite taps\n");
            return false;
        }
    }

    return true;
}

bool variableBlockConvolverMatchesDirectReference()
{
    constexpr int filterLength = 4096;
    constexpr int partitionSize = 1024;
    constexpr int sampleCount = 8329;
    const int callPattern[] = {64, 960, 17, 1024, 2049, 511, 1, 1536, 73};

    std::vector<float> filter(filterLength, 0.0f);
    for (int tap = 0; tap < filterLength; ++tap) {
        const double decay = std::exp(-static_cast<double>(tap) / 700.0);
        filter[static_cast<size_t>(tap)] = static_cast<float>(
            0.012 * decay * std::cos(0.071 * static_cast<double>(tap)));
    }
    filter[0] += 0.75f;

    std::vector<float> input(sampleCount, 0.0f);
    for (int sample = 0; sample < sampleCount; ++sample) {
        input[static_cast<size_t>(sample)] = static_cast<float>(
            0.16 * std::sin(0.013 * static_cast<double>(sample))
            + 0.07 * std::cos(0.037 * static_cast<double>(sample)));
    }

    std::vector<float> reference(sampleCount, 0.0f);
    for (int sample = 0; sample < sampleCount; ++sample) {
        double sum = 0.0;
        const int taps = std::min(filterLength, sample + 1);
        for (int tap = 0; tap < taps; ++tap) {
            sum += static_cast<double>(filter[static_cast<size_t>(tap)])
                * static_cast<double>(input[static_cast<size_t>(sample - tap)]);
        }
        reference[static_cast<size_t>(sample)] = static_cast<float>(sum);
    }

    // In-place operation also ensures each partial prefix is staged before its
    // corresponding output range is overwritten.
    std::vector<float> actual = input;
    NatAmbio::PartitionedConvolver convolver;
    convolver.prepare(filter.data(), filterLength, partitionSize, kSampleRate);

    int offset = 0;
    int call = 0;
    while (offset < sampleCount) {
        const int requested = callPattern[call % (sizeof(callPattern) / sizeof(callPattern[0]))];
        const int count = std::min(requested, sampleCount - offset);
        convolver.process(actual.data() + offset, actual.data() + offset, count);
        offset += count;
        ++call;
    }

    double squaredError = 0.0;
    double peakError = 0.0;
    for (int sample = 0; sample < sampleCount; ++sample) {
        const double error = static_cast<double>(actual[static_cast<size_t>(sample)])
            - static_cast<double>(reference[static_cast<size_t>(sample)]);
        squaredError += error * error;
        peakError = std::max(peakError, std::abs(error));
    }
    const double rmsError = std::sqrt(squaredError / static_cast<double>(sampleCount));
    if (rmsError > 2.0e-5 || peakError > 2.0e-4) {
        std::fprintf(stderr, "Variable-block convolver failed: rms %.9g peak %.9g\n",
                     rmsError, peakError);
        return false;
    }
    return true;
}

} // namespace

int main()
{
    if (!compareProcessToReference())
        return 1;
    if (!arbitraryFilterLengthDoesNotCrash())
        return 1;
    if (!variableBlockConvolverMatchesDirectReference())
        return 1;

    std::printf("XTC process reference test passed\n");
    return 0;
}
