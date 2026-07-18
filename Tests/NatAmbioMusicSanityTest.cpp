#include "DSP/NatAmbio/NatAmbioCoreProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

constexpr int kSampleRate = 48000;
constexpr int kBlockSize = 512;
constexpr int kSeconds = 3;
constexpr int kFrames = kSampleRate * kSeconds;
constexpr double kPi = 3.14159265358979323846;

struct Metrics {
    double inputRms = 0.0;
    double outputRms = 0.0;
    double outputPeak = 0.0;
    double correlation = 0.0;
    int latency = 0;
};

struct RenderedAudio {
    std::vector<float> inputLeft;
    std::vector<float> inputRight;
    std::vector<float> outputLeft;
    std::vector<float> outputRight;
    Metrics metrics;
};

void makeMusicLikeInput(std::vector<float>& left, std::vector<float>& right)
{
    left.assign(kFrames, 0.0f);
    right.assign(kFrames, 0.0f);

    for (int i = 0; i < kFrames; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(kSampleRate);
        const double envelope = 0.45 + 0.55 * std::sin(2.0 * kPi * 0.73 * t) * std::sin(2.0 * kPi * 0.73 * t);
        const double center = envelope * (0.10 * std::sin(2.0 * kPi * 147.0 * t)
            + 0.06 * std::sin(2.0 * kPi * 523.0 * t + 0.11)
            + 0.035 * std::sin(2.0 * kPi * 1601.0 * t + 0.31));
        const double side = envelope * (0.08 * std::sin(2.0 * kPi * 211.0 * t + 0.41)
            + 0.045 * std::sin(2.0 * kPi * 997.0 * t + 0.73)
            + 0.020 * std::sin(2.0 * kPi * 3011.0 * t + 1.37));

        left[static_cast<size_t>(i)] = static_cast<float>(center + side);
        right[static_cast<size_t>(i)] = static_cast<float>(center - 0.82 * side);
    }
}

double rms(const std::vector<float>& left, const std::vector<float>& right)
{
    double sum = 0.0;
    for (size_t i = 0; i < left.size(); ++i)
        sum += static_cast<double>(left[i]) * left[i] + static_cast<double>(right[i]) * right[i];
    return std::sqrt(sum / static_cast<double>(2 * left.size()));
}

double peak(const std::vector<float>& left, const std::vector<float>& right)
{
    double out = 0.0;
    for (size_t i = 0; i < left.size(); ++i)
        out = std::max(out, std::max(std::abs(static_cast<double>(left[i])), std::abs(static_cast<double>(right[i]))));
    return out;
}

double monoCorrelation(const std::vector<float>& inL,
                       const std::vector<float>& inR,
                       const std::vector<float>& outL,
                       const std::vector<float>& outR,
                       int latency)
{
    double xy = 0.0;
    double xx = 0.0;
    double yy = 0.0;
    int count = 0;
    for (int i = latency; i < kFrames; ++i) {
        const auto inIndex = static_cast<size_t>(i - latency);
        const auto outIndex = static_cast<size_t>(i);
        const double in = 0.5 * (static_cast<double>(inL[inIndex]) + static_cast<double>(inR[inIndex]));
        const double out = 0.5 * (static_cast<double>(outL[outIndex]) + static_cast<double>(outR[outIndex]));
        xy += in * out;
        xx += in * in;
        yy += out * out;
        ++count;
    }

    if (count == 0 || xx <= 0.0 || yy <= 0.0)
        return 0.0;

    return xy / std::sqrt(xx * yy);
}

NatAmbioStereoConfig vst3DefaultConfig()
{
    NatAmbioStereoConfig config;
    config.nae_enabled = true;
    config.xtc_enabled = true;
    config.nae.gain_main = -3.0;
    config.nae.gain_amb = -3.0;
    config.nae.steps_length = 5 * kBlockSize;
    config.xtc.azimuth_deg = 30;
    config.xtc.itd_us = 260;
    config.xtc.ild_db = 14.0;
    config.xtc.ild_alpha = 1.8;
    config.xtc.filter_len = 4096;
    config.xtc.amount = 1.0f;
    return config;
}

Metrics runConfig(const char* name, const NatAmbioStereoConfig& config, double outputTrimDb)
{
    std::vector<float> inL;
    std::vector<float> inR;
    makeMusicLikeInput(inL, inR);

    std::vector<float> outL(kFrames, 0.0f);
    std::vector<float> outR(kFrames, 0.0f);

    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    for (int offset = 0; offset < kFrames; offset += kBlockSize) {
        processor.process(inL.data() + offset,
                          inR.data() + offset,
                          outL.data() + offset,
                          outR.data() + offset,
                          std::min(kBlockSize, kFrames - offset),
                          config);
    }

    const float trim = static_cast<float>(std::pow(10.0, outputTrimDb / 20.0));
    for (size_t i = 0; i < outL.size(); ++i) {
        outL[i] *= trim;
        outR[i] *= trim;
        if (!std::isfinite(outL[i]) || !std::isfinite(outR[i])) {
            std::fprintf(stderr, "%s produced non-finite output\n", name);
            return {};
        }
    }

    Metrics metrics;
    metrics.inputRms = rms(inL, inR);
    metrics.outputRms = rms(outL, outR);
    metrics.outputPeak = peak(outL, outR);
    metrics.latency = processor.getLatencySamples(config);
    metrics.correlation = monoCorrelation(inL, inR, outL, outR, metrics.latency);

    std::printf("%s input_rms=%.9f output_rms=%.9f ratio=%.3f peak=%.9f mono_corr=%.6f latency=%d\n",
                name,
                metrics.inputRms,
                metrics.outputRms,
                metrics.outputRms / std::max(1.0e-12, metrics.inputRms),
                metrics.outputPeak,
                metrics.correlation,
                metrics.latency);

    return metrics;
}

RenderedAudio renderVariableBlocks(const char* name,
                                   const NatAmbioStereoConfig& config,
                                   double outputTrimDb,
                                   bool inPlace)
{
    RenderedAudio rendered;
    makeMusicLikeInput(rendered.inputLeft, rendered.inputRight);
    rendered.outputLeft = inPlace ? rendered.inputLeft : std::vector<float>(kFrames, 0.0f);
    rendered.outputRight = inPlace ? rendered.inputRight : std::vector<float>(kFrames, 0.0f);

    NatAmbioCoreProcessor processor(kSampleRate, kBlockSize);
    processor.configureXtc(config.xtc);

    constexpr int kPattern[] = { 448, 192, 511, 96, 320, 256, 384 };
    int patternIndex = 0;
    for (int offset = 0; offset < kFrames;) {
        const int requested = kPattern[patternIndex++ % (sizeof(kPattern) / sizeof(kPattern[0]))];
        const int samplesThisBlock = std::min(requested, kFrames - offset);
        const float* inLeft = inPlace ? rendered.outputLeft.data() : rendered.inputLeft.data();
        const float* inRight = inPlace ? rendered.outputRight.data() : rendered.inputRight.data();

        processor.process(inLeft + offset,
                          inRight + offset,
                          rendered.outputLeft.data() + offset,
                          rendered.outputRight.data() + offset,
                          samplesThisBlock,
                          config);
        offset += samplesThisBlock;
    }

    const float trim = static_cast<float>(std::pow(10.0, outputTrimDb / 20.0));
    for (size_t i = 0; i < rendered.outputLeft.size(); ++i) {
        rendered.outputLeft[i] *= trim;
        rendered.outputRight[i] *= trim;
        if (!std::isfinite(rendered.outputLeft[i]) || !std::isfinite(rendered.outputRight[i])) {
            std::fprintf(stderr, "%s produced non-finite output\n", name);
            return {};
        }
    }

    rendered.metrics.inputRms = rms(rendered.inputLeft, rendered.inputRight);
    rendered.metrics.outputRms = rms(rendered.outputLeft, rendered.outputRight);
    rendered.metrics.outputPeak = peak(rendered.outputLeft, rendered.outputRight);
    rendered.metrics.latency = processor.getLatencySamples(config);
    rendered.metrics.correlation = monoCorrelation(rendered.inputLeft,
                                                   rendered.inputRight,
                                                   rendered.outputLeft,
                                                   rendered.outputRight,
                                                   rendered.metrics.latency);

    std::printf("%s input_rms=%.9f output_rms=%.9f ratio=%.3f peak=%.9f mono_corr=%.6f latency=%d\n",
                name,
                rendered.metrics.inputRms,
                rendered.metrics.outputRms,
                rendered.metrics.outputRms / std::max(1.0e-12, rendered.metrics.inputRms),
                rendered.metrics.outputPeak,
                rendered.metrics.correlation,
                rendered.metrics.latency);

    return rendered;
}

double normalizedErrorAfterLatency(const RenderedAudio& expected, const RenderedAudio& actual)
{
    const int latency = std::max(expected.metrics.latency, actual.metrics.latency);
    double error = 0.0;
    double reference = 0.0;
    int count = 0;
    for (int i = latency; i < kFrames; ++i) {
        const auto index = static_cast<size_t>(i);
        const double dl = static_cast<double>(expected.outputLeft[index]) - actual.outputLeft[index];
        const double dr = static_cast<double>(expected.outputRight[index]) - actual.outputRight[index];
        error += dl * dl + dr * dr;
        reference += static_cast<double>(expected.outputLeft[index]) * expected.outputLeft[index]
            + static_cast<double>(expected.outputRight[index]) * expected.outputRight[index];
        ++count;
    }

    if (count == 0 || reference <= 0.0)
        return 1.0;

    return std::sqrt(error / reference);
}

} // namespace

int main()
{
    const Metrics defaults = runConfig("vst3_defaults", vst3DefaultConfig(), -6.0);
    if (!std::isfinite(defaults.outputRms) || defaults.outputRms <= 1.0e-6 || defaults.outputPeak > 1.5) {
        std::fprintf(stderr, "VST3 default music sanity failed basic level checks\n");
        return 1;
    }

    if (defaults.correlation < 0.25) {
        std::fprintf(stderr, "VST3 default music sanity failed: mono correlation %.6f is too low\n",
                     defaults.correlation);
        return 1;
    }

    const auto variableSeparate = renderVariableBlocks("variable_out_of_place",
                                                       vst3DefaultConfig(),
                                                       -6.0,
                                                       false);
    const auto variableInPlace = renderVariableBlocks("variable_in_place",
                                                     vst3DefaultConfig(),
                                                     -6.0,
                                                     true);
    const double inPlaceError = normalizedErrorAfterLatency(variableSeparate, variableInPlace);
    std::printf("variable_in_place_normalized_error=%.9f\n", inPlaceError);
    if (!std::isfinite(inPlaceError) || inPlaceError > 1.0e-5) {
        std::fprintf(stderr,
                     "VST3 music sanity failed: variable-block in-place processing diverged from out-of-place by %.9f\n",
                     inPlaceError);
        return 1;
    }

    return 0;
}
