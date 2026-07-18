#include "DSP/NatAmbio/NaeProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

struct NaeProcessorTestAccess {
    static int eigen2x2Symmetric(const NaeProcessor& processor,
                                 double a, double b, double d,
                                 double& eig1, double& eig2,
                                 double v1[2], double v2[2])
    {
        return processor.eigen_2x2_symmetric(a, b, d, &eig1, &eig2, v1, v2);
    }
};

namespace {
constexpr int kBlockSize = 256;
constexpr int kSampleRate = 48000;
constexpr int kCovSteps = 5;
constexpr double kRearPanMinimum = 0.55;
constexpr double kRearPanCorrelationScale = 0.45;

double dbToLinear(double db)
{
    return std::pow(10.0, db / 20.0);
}

void eigen2x2Symmetric(double a, double b, double d,
                       double& eig1, double& eig2,
                       double v1[2], double v2[2])
{
    const double trace = a + d;
    const double delta = a - d;
    const double discrim = std::hypot(delta, 2.0 * b);

    eig1 = 0.5 * (trace + discrim);
    eig2 = 0.5 * (trace - discrim);

    if (std::abs(b) > 1.0e-12) {
        v1[0] = 1.0;
        v1[1] = (eig1 - a) / b;
        const double norm1 = std::hypot(v1[0], v1[1]);
        v1[0] /= norm1;
        v1[1] /= norm1;

        v2[0] = 1.0;
        v2[1] = (eig2 - a) / b;
        const double norm2 = std::hypot(v2[0], v2[1]);
        v2[0] /= norm2;
        v2[1] /= norm2;
    } else if (a >= d) {
        v1[0] = 1.0;
        v1[1] = 0.0;
        v2[0] = 0.0;
        v2[1] = 1.0;
    } else {
        v1[0] = 0.0;
        v1[1] = 1.0;
        v2[0] = 1.0;
        v2[1] = 0.0;
    }
}

class UpstreamStyleNaeReference {
public:
    UpstreamStyleNaeReference()
    {
        const size_t history = static_cast<size_t>(kCovSteps * kBlockSize);
        midStep.assign(history, 0.0);
        sideStep.assign(history, 0.0);
        midLeft.assign(history, 0.0);
        midRight.assign(history, 0.0);
        sideLeft.assign(history, 0.0);
        sideRight.assign(history, 0.0);
        sumXy.assign(kCovSteps, 0.0);
        sumX2.assign(kCovSteps, 0.0);
        sumY2.assign(kCovSteps, 0.0);
        sumX.assign(kCovSteps, 0.0);
        sumY.assign(kCovSteps, 0.0);
        corrSumXy.assign(ICORRL, 0.0);
        corrSumX2.assign(ICORRL, 0.0);
        corrSumY2.assign(ICORRL, 0.0);
        corrSumX.assign(ICORRL, 0.0);
        corrSumY.assign(ICORRL, 0.0);
    }

    void process(const float* left, const float* right,
                 float* leftOut, float* rightOut,
                 const NaeStereoConfig& config)
    {
        double pan = 1.0;
        if (config.mode == NaeMode::Rear) {
            const int corrLast = ICORRL - 1;
            corrSumXy[corrLast] = 0.0;
            corrSumX2[corrLast] = 0.0;
            corrSumY2[corrLast] = 0.0;
            corrSumX[corrLast] = 0.0;
            corrSumY[corrLast] = 0.0;

            for (int i = 0; i < kBlockSize; ++i) {
                const double l = left[i];
                const double r = right[i];
                corrSumXy[corrLast] += l * r;
                corrSumX2[corrLast] += l * l;
                corrSumY2[corrLast] += r * r;
                corrSumX[corrLast] += l;
                corrSumY[corrLast] += r;
            }

            double cxy = 0.0;
            double cx2 = 0.0;
            double cy2 = 0.0;
            double cx = 0.0;
            double cy = 0.0;
            for (int i = 0; i < ICORRL; ++i) {
                cxy += corrSumXy[i];
                cx2 += corrSumX2[i];
                cy2 += corrSumY2[i];
                cx += corrSumX[i];
                cy += corrSumY[i];
            }

            const double count = static_cast<double>(ICORRL * kBlockSize);
            const double varianceLeft = count * cx2 - cx * cx;
            const double varianceRight = count * cy2 - cy * cy;
            double absoluteCorrelation = 1.0;
            if (varianceLeft > 0.0 && varianceRight > 0.0) {
                absoluteCorrelation = std::abs(count * cxy - cx * cy)
                    / std::sqrt(varianceLeft * varianceRight);
            }
            pan = kRearPanMinimum + kRearPanCorrelationScale * absoluteCorrelation;
        }

        const int last = kCovSteps - 1;
        sumXy[last] = 0.0;
        sumX2[last] = 0.0;
        sumY2[last] = 0.0;
        sumX[last] = 0.0;
        sumY[last] = 0.0;

        for (int i = 0, j = last * kBlockSize; i < kBlockSize; ++i, ++j) {
            midStep[static_cast<size_t>(j)] = left[i] + right[i];
            sideStep[static_cast<size_t>(j)] = pan * (left[i] - right[i]);
            sumXy[last] += midStep[static_cast<size_t>(j)] * sideStep[static_cast<size_t>(j)];
            sumX2[last] += midStep[static_cast<size_t>(j)] * midStep[static_cast<size_t>(j)];
            sumY2[last] += sideStep[static_cast<size_t>(j)] * sideStep[static_cast<size_t>(j)];
            sumX[last] += midStep[static_cast<size_t>(j)];
            sumY[last] += sideStep[static_cast<size_t>(j)];
        }

        double sxy = 0.0;
        double sx2 = 0.0;
        double sy2 = 0.0;
        double sx = 0.0;
        double sy = 0.0;
        for (int i = 0; i < kCovSteps; ++i) {
            sxy += sumXy[i];
            sx2 += sumX2[i];
            sy2 += sumY2[i];
            sx += sumX[i];
            sy += sumY[i];
        }

        const double n = static_cast<double>(kCovSteps * kBlockSize);
        const double covXx = (sx2 - 2.0 * sx * sx / n + sx * sx / n) / (n - 1.0);
        const double covYy = (sy2 - 2.0 * sy * sy / n + sy * sy / n) / (n - 1.0);
        const double covXy = (sxy - sy * sx / n) / (n - 1.0);

        double eig1 = 0.0;
        double eig2 = 0.0;
        double eigVectors[2][2] = {};
        eigen2x2Symmetric(covXx, covXy, covYy, eig1, eig2, eigVectors[0], eigVectors[1]);

        const size_t history = static_cast<size_t>(kCovSteps * kBlockSize);
        const double normCovSteps = static_cast<double>(kCovSteps + 1);
        if (config.mode == NaeMode::Rear) {
            for (size_t i = 0; i < history; ++i) {
                const double sideFactor = eigVectors[1][0] * midStep[i]
                    + eigVectors[1][1] * sideStep[i];
                sideLeft[i] += sideFactor * eigVectors[1][0];
                sideRight[i] += sideFactor * eigVectors[1][1];
            }

            const double gainSurr = dbToLinear(config.gain_surr);
            for (int i = 0; i < kBlockSize; ++i) {
                const double leftSurr = (sideLeft[static_cast<size_t>(i)] + sideRight[static_cast<size_t>(i)]) / normCovSteps;
                const double rightSurr = (sideLeft[static_cast<size_t>(i)] - sideRight[static_cast<size_t>(i)]) / normCovSteps;
                leftOut[i] = static_cast<float>(gainSurr * leftSurr);
                rightOut[i] = static_cast<float>(gainSurr * rightSurr);
            }
        } else {
            for (size_t i = 0; i < history; ++i) {
                const double midFactor = eigVectors[0][0] * midStep[i] + eigVectors[0][1] * sideStep[i];
                const double sideFactor = eigVectors[1][0] * midStep[i] + eigVectors[1][1] * sideStep[i];
                midLeft[i] += midFactor * eigVectors[0][0];
                midRight[i] += midFactor * eigVectors[0][1];
                sideLeft[i] += sideFactor * eigVectors[1][0];
                sideRight[i] += sideFactor * eigVectors[1][1];
            }

            const double gainMain = dbToLinear(config.gain_main);
            const double gainAmb = dbToLinear(config.gain_amb);
            for (int i = 0; i < kBlockSize; ++i) {
                const double leftMain = (midLeft[static_cast<size_t>(i)] + midRight[static_cast<size_t>(i)]) / normCovSteps;
                const double rightMain = (midLeft[static_cast<size_t>(i)] - midRight[static_cast<size_t>(i)]) / normCovSteps;
                const double leftAmb = (sideLeft[static_cast<size_t>(i)] + sideRight[static_cast<size_t>(i)]) / normCovSteps;
                const double rightAmb = (sideLeft[static_cast<size_t>(i)] - sideRight[static_cast<size_t>(i)]) / normCovSteps;
                leftOut[i] = static_cast<float>(gainMain * leftMain + gainAmb * leftAmb);
                rightOut[i] = static_cast<float>(gainMain * rightMain + gainAmb * rightAmb);
            }
        }

        for (int i = 0, j = kBlockSize; i < kBlockSize * (kCovSteps - 1); ++i, ++j) {
            midLeft[static_cast<size_t>(i)] = midLeft[static_cast<size_t>(j)];
            midRight[static_cast<size_t>(i)] = midRight[static_cast<size_t>(j)];
            sideLeft[static_cast<size_t>(i)] = sideLeft[static_cast<size_t>(j)];
            sideRight[static_cast<size_t>(i)] = sideRight[static_cast<size_t>(j)];
            midStep[static_cast<size_t>(i)] = midStep[static_cast<size_t>(j)];
            sideStep[static_cast<size_t>(i)] = sideStep[static_cast<size_t>(j)];
        }

        for (int i = kBlockSize * (kCovSteps - 1); i < kBlockSize * kCovSteps; ++i) {
            midLeft[static_cast<size_t>(i)] = 0.0;
            midRight[static_cast<size_t>(i)] = 0.0;
            sideLeft[static_cast<size_t>(i)] = 0.0;
            sideRight[static_cast<size_t>(i)] = 0.0;
        }

        for (int i = 0; i < last; ++i) {
            sumXy[i] = sumXy[i + 1];
            sumX2[i] = sumX2[i + 1];
            sumY2[i] = sumY2[i + 1];
            sumX[i] = sumX[i + 1];
            sumY[i] = sumY[i + 1];
        }

        if (config.mode == NaeMode::Rear) {
            for (int i = 0; i < ICORRL - 1; ++i) {
                corrSumXy[i] = corrSumXy[i + 1];
                corrSumX2[i] = corrSumX2[i + 1];
                corrSumY2[i] = corrSumY2[i + 1];
                corrSumX[i] = corrSumX[i + 1];
                corrSumY[i] = corrSumY[i + 1];
            }
        }
    }

private:
    std::vector<double> midStep;
    std::vector<double> sideStep;
    std::vector<double> midLeft;
    std::vector<double> midRight;
    std::vector<double> sideLeft;
    std::vector<double> sideRight;
    std::vector<double> sumXy;
    std::vector<double> sumX2;
    std::vector<double> sumY2;
    std::vector<double> sumX;
    std::vector<double> sumY;
    std::vector<double> corrSumXy;
    std::vector<double> corrSumX2;
    std::vector<double> corrSumY2;
    std::vector<double> corrSumX;
    std::vector<double> corrSumY;
};

bool runParityCase(NaeMode mode)
{
    NaeProcessor actual(kSampleRate, kBlockSize);
    UpstreamStyleNaeReference reference;

    NaeStereoConfig config;
    config.mode = mode;
    config.gain_main = mode == NaeMode::Front ? 0.0 : 6.0;
    config.gain_amb = mode == NaeMode::Front ? 0.0 : -12.0;
    config.gain_surr = -4.5;
    config.steps_length = kCovSteps * kBlockSize;

    std::vector<float> left(kBlockSize, 0.0f);
    std::vector<float> right(kBlockSize, 0.0f);
    std::vector<float> actualLeft(kBlockSize, 0.0f);
    std::vector<float> actualRight(kBlockSize, 0.0f);
    std::vector<float> refLeft(kBlockSize, 0.0f);
    std::vector<float> refRight(kBlockSize, 0.0f);

    double sumSquaredError = 0.0;
    double peakError = 0.0;
    int samples = 0;

    const int blockCount = mode == NaeMode::Rear ? 48 : 32;
    for (int block = 0; block < blockCount; ++block) {
        for (int i = 0; i < kBlockSize; ++i) {
            const int n = block * kBlockSize + i;
            const double t = static_cast<double>(n) / static_cast<double>(kSampleRate);
            const double mono = 0.18 * std::sin(2.0 * M_PI * 997.0 * t);
            const double side = 0.11 * std::sin(2.0 * M_PI * 1361.0 * t + 0.35);
            if (mode == NaeMode::Rear) {
                const double independentLeft = 0.07 * std::sin(2.0 * M_PI * 613.0 * t + 0.19);
                const double independentRight = 0.09 * std::sin(2.0 * M_PI * 1877.0 * t + 0.73);
                left[static_cast<size_t>(i)] = static_cast<float>(mono + side + independentLeft);
                right[static_cast<size_t>(i)] = static_cast<float>(0.62 * mono - side + independentRight);
            } else {
                left[static_cast<size_t>(i)] = static_cast<float>(mono + side);
                right[static_cast<size_t>(i)] = static_cast<float>(mono - side);
            }
        }
        if (block == 0)
            left[0] = 0.75f;
        if (block == 7)
            right[13] = -0.5f;

        actual.process(left.data(), right.data(), actualLeft.data(), actualRight.data(), kBlockSize, config);
        reference.process(left.data(), right.data(), refLeft.data(), refRight.data(), config);

        for (int i = 0; i < kBlockSize; ++i) {
            const double dl = static_cast<double>(actualLeft[static_cast<size_t>(i)]) - refLeft[static_cast<size_t>(i)];
            const double dr = static_cast<double>(actualRight[static_cast<size_t>(i)]) - refRight[static_cast<size_t>(i)];
            sumSquaredError += dl * dl + dr * dr;
            peakError = std::max(peakError, std::max(std::abs(dl), std::abs(dr)));
            samples += 2;
        }
    }

    const double rmsError = std::sqrt(sumSquaredError / static_cast<double>(samples));
    if (rmsError > 2.0e-6 || peakError > 2.0e-5) {
        std::fprintf(stderr, "NAE %s source parity failed: rms %.9g peak %.9g\n",
                     mode == NaeMode::Rear ? "rear" : "front", rmsError, peakError);
        return false;
    }

    return true;
}

bool runNearIsotropicEigenCase()
{
    NaeProcessor processor(kSampleRate, 1);
    double eig1 = 0.0;
    double eig2 = 0.0;
    double v1[2] = {};
    double v2[2] = {};
    NaeProcessorTestAccess::eigen2x2Symmetric(
        processor, 1.0, 1.0e-11, 1.0, eig1, eig2, v1, v2);

    constexpr double expectedComponent = 0.7071067811865475244;
    const double norm1 = std::hypot(v1[0], v1[1]);
    const double norm2 = std::hypot(v2[0], v2[1]);
    const double orthogonality = v1[0] * v2[0] + v1[1] * v2[1];
    const bool valid = std::isfinite(eig1) && std::isfinite(eig2)
        && std::abs(v1[0] - expectedComponent) < 1.0e-6
        && std::abs(v1[1] - expectedComponent) < 1.0e-6
        && std::abs(v2[0] - expectedComponent) < 1.0e-6
        && std::abs(v2[1] + expectedComponent) < 1.0e-6
        && std::abs(norm1 - 1.0) < 1.0e-12
        && std::abs(norm2 - 1.0) < 1.0e-12
        && std::abs(orthogonality) < 1.0e-6;

    if (!valid) {
        std::fprintf(stderr,
                     "NAE near-isotropic eigen regression: eig=(%.17g, %.17g) "
                     "v1=(%.17g, %.17g) v2=(%.17g, %.17g)\n",
                     eig1, eig2, v1[0], v1[1], v2[0], v2[1]);
    }
    return valid;
}
}

int main()
{
    if (!runNearIsotropicEigenCase()
        || !runParityCase(NaeMode::Front)
        || !runParityCase(NaeMode::Rear))
        return 1;

    std::printf("NAE source parity test passed\n");
    return 0;
}
