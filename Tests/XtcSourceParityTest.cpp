#include "DSP/NatAmbio/XtcFilterDesigner.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

namespace {
constexpr double kDbOct = 6.0;
constexpr double kFLim = 200.0;
constexpr double kHighShelfHz = 20000.0;
constexpr double kHighShelfDbOct = -36.0;
constexpr int kNumSteps = 32;
constexpr double kLogEps = 1.0e-12;

int nextPow2(int value)
{
    int out = 1;
    while (out < value)
        out <<= 1;
    return out;
}

void fft(std::vector<std::complex<double>>& data, bool inverse)
{
    const int n = static_cast<int>(data.size());
    if (n > 1 && (n & (n - 1)) != 0) {
        std::vector<std::complex<double>> transformed(static_cast<size_t>(n));
        const double direction = inverse ? 2.0 : -2.0;
        for (int k = 0; k < n; ++k) {
            std::complex<double> sum(0.0, 0.0);
            for (int sample = 0; sample < n; ++sample) {
                const auto phaseIndex = static_cast<long long>(sample) * static_cast<long long>(k)
                    % static_cast<long long>(n);
                const double angle = direction * M_PI * static_cast<double>(phaseIndex)
                    / static_cast<double>(n);
                const std::complex<double> phase(std::cos(angle), std::sin(angle));
                sum += data[static_cast<size_t>(sample)] * phase;
            }
            transformed[static_cast<size_t>(k)] = inverse ? sum / static_cast<double>(n) : sum;
        }
        data.swap(transformed);
        return;
    }
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(data[static_cast<size_t>(i)], data[static_cast<size_t>(j)]);
    }

    for (int len = 2; len <= n; len <<= 1) {
        const double angle = (inverse ? 2.0 : -2.0) * M_PI / static_cast<double>(len);
        const std::complex<double> wlen(std::cos(angle), std::sin(angle));
        for (int i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (int j = 0; j < len / 2; ++j) {
                const auto u = data[static_cast<size_t>(i + j)];
                const auto v = data[static_cast<size_t>(i + j + len / 2)] * w;
                data[static_cast<size_t>(i + j)] = u + v;
                data[static_cast<size_t>(i + j + len / 2)] = u - v;
                w *= wlen;
            }
        }
    }

    if (inverse) {
        const double scale = 1.0 / static_cast<double>(n);
        for (auto& value : data)
            value *= scale;
    }
}

std::vector<std::complex<double>> rfft(const std::vector<double>& input, int fftSize)
{
    std::vector<std::complex<double>> data(static_cast<size_t>(fftSize));
    for (int i = 0; i < std::min(static_cast<int>(input.size()), fftSize); ++i)
        data[static_cast<size_t>(i)] = input[static_cast<size_t>(i)];
    fft(data, false);
    data.resize(static_cast<size_t>(fftSize / 2 + 1));
    return data;
}

std::vector<double> irfft(const std::vector<std::complex<double>>& halfSpectrum, int fftSize)
{
    std::vector<std::complex<double>> spectrum(static_cast<size_t>(fftSize));
    for (int i = 0; i < static_cast<int>(halfSpectrum.size()); ++i)
        spectrum[static_cast<size_t>(i)] = halfSpectrum[static_cast<size_t>(i)];
    for (int i = 1; i <= (fftSize - 1) / 2; ++i)
        spectrum[static_cast<size_t>(fftSize - i)] = std::conj(spectrum[static_cast<size_t>(i)]);
    fft(spectrum, true);

    std::vector<double> out(static_cast<size_t>(fftSize), 0.0);
    for (int i = 0; i < fftSize; ++i)
        out[static_cast<size_t>(i)] = spectrum[static_cast<size_t>(i)].real();
    return out;
}

double rms(const std::vector<double>& data)
{
    double sum = 0.0;
    for (double value : data)
        sum += value * value;
    return data.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(data.size()));
}

double l2Norm(const std::vector<double>& data)
{
    double sum = 0.0;
    for (double value : data)
        sum += value * value;
    return std::sqrt(sum);
}

void normalize(std::vector<double>& data, double divisor)
{
    if (divisor <= 0.0)
        return;
    for (double& value : data)
        value /= divisor;
}

double ildLogEmpirical(double theta, double frequencyHz, double alpha)
{
    const double f = std::max(200.0, frequencyHz);
    return alpha * 10.0 * std::log10(f / 1000.0 + 1.0) * std::sin(theta);
}

double ildDbModel(double frequencyHz, double theta, double alpha)
{
    double db = 0.0;
    if (frequencyHz > kFLim) {
        db = -ildLogEmpirical(theta, frequencyHz, alpha);
    } else {
        const double ildFLim = ildLogEmpirical(theta, kFLim, alpha);
        db = -kDbOct * (std::log2(kFLim) - std::log2(frequencyHz)) - ildFLim;
    }
    if (frequencyHz > kHighShelfHz)
        db += kHighShelfDbOct * std::log2(frequencyHz / kHighShelfHz);
    return db;
}

std::vector<double> sourceFirwin2(int numTaps, int sampleRate, double theta, double alpha)
{
    const int nfreqs = 1 + nextPow2(numTaps);
    const int realSize = 2 * (nfreqs - 1);
    const double nyquistHz = 0.5 * static_cast<double>(sampleRate);
    const double delay = 0.5 * static_cast<double>(numTaps - 1);

    std::vector<std::complex<double>> spectrum(static_cast<size_t>(nfreqs));
    for (int i = 0; i < nfreqs; ++i) {
        double gain = 0.0;
        if (i != 0 && i != nfreqs - 1) {
            const double fHz = (static_cast<double>(i) / static_cast<double>(nfreqs - 1)) * nyquistHz;
            gain = std::pow(10.0, ildDbModel(fHz, theta, alpha) / 20.0);
        }
        const double x = static_cast<double>(i) / static_cast<double>(nfreqs - 1);
        const double phase = -M_PI * x * delay;
        spectrum[static_cast<size_t>(i)] = gain * std::complex<double>(std::cos(phase), std::sin(phase));
    }

    std::vector<double> time = irfft(spectrum, realSize);
    std::vector<double> out(static_cast<size_t>(numTaps), 0.0);
    for (int i = 0; i < numTaps; ++i) {
        const double window = 0.54 - 0.46 * std::cos(2.0 * M_PI * static_cast<double>(i)
                                                      / static_cast<double>(numTaps - 1));
        out[static_cast<size_t>(i)] = time[static_cast<size_t>(i)] * window;
    }
    return out;
}

std::vector<double> sourceMinimumPhase(const std::vector<double>& input)
{
    const int n = static_cast<int>(input.size());
    std::vector<std::complex<double>> xFreq = rfft(input, n);
    std::vector<std::complex<double>> logMag(static_cast<size_t>(n / 2 + 1));
    for (int i = 0; i <= n / 2; ++i)
        logMag[static_cast<size_t>(i)] = std::log(std::abs(xFreq[static_cast<size_t>(i)]) + kLogEps);

    std::vector<double> ceps = irfft(logMag, n);
    if ((n % 2) == 0) {
        for (int i = 1; i < n / 2; ++i)
            ceps[static_cast<size_t>(i)] *= 2.0;
        for (int i = n / 2 + 1; i < n; ++i)
            ceps[static_cast<size_t>(i)] = 0.0;
    } else {
        for (int i = 1; i <= (n - 1) / 2; ++i)
            ceps[static_cast<size_t>(i)] *= 2.0;
        for (int i = (n - 1) / 2 + 1; i < n; ++i)
            ceps[static_cast<size_t>(i)] = 0.0;
    }

    std::vector<std::complex<double>> cepsFreq = rfft(ceps, n);
    for (auto& value : cepsFreq)
        value = std::exp(value);
    return irfft(cepsFreq, n);
}

std::vector<double> sourceFftConvolveTruncate(const std::vector<double>& a,
                                              const std::vector<double>& b,
                                              int outputLength)
{
    const int convLength = static_cast<int>(a.size() + b.size() - 1);
    const int fftSize = nextPow2(convLength);
    std::vector<std::complex<double>> af(static_cast<size_t>(fftSize));
    std::vector<std::complex<double>> bf(static_cast<size_t>(fftSize));
    for (size_t i = 0; i < a.size(); ++i)
        af[i] = a[i];
    for (size_t i = 0; i < b.size(); ++i)
        bf[i] = b[i];
    fft(af, false);
    fft(bf, false);
    for (int i = 0; i < fftSize; ++i)
        af[static_cast<size_t>(i)] *= bf[static_cast<size_t>(i)];
    fft(af, true);

    std::vector<double> out(static_cast<size_t>(outputLength), 0.0);
    for (int i = 0; i < std::min(outputLength, convLength); ++i)
        out[static_cast<size_t>(i)] = af[static_cast<size_t>(i)].real();
    return out;
}

void sourceGetXtc(int length, double attenuationDb, int delaySamples,
                  const std::vector<double>& ildFilter,
                  std::vector<double>& direct,
                  std::vector<double>& cross)
{
    direct.assign(static_cast<size_t>(length), 0.0);
    cross.assign(static_cast<size_t>(length), 0.0);

    int n = (kNumSteps - 1) * delaySamples;
    double crossAtt = -attenuationDb * static_cast<double>(kNumSteps - 1);
    double dirAtt = -attenuationDb * static_cast<double>(kNumSteps);
    while (n > 0) {
        if (n + delaySamples < length)
            direct[static_cast<size_t>(n + delaySamples)] += std::pow(10.0, dirAtt / 20.0);
        if (n < length)
            cross[static_cast<size_t>(n)] += -std::pow(10.0, crossAtt / 20.0);

        direct = sourceFftConvolveTruncate(direct, ildFilter, length);
        cross = sourceFftConvolveTruncate(cross, ildFilter, length);

        dirAtt += 2.0 * attenuationDb;
        crossAtt += 2.0 * attenuationDb;
        n -= 2 * delaySamples;
    }
    direct[0] = 1.0;
}

void sourceProcess(int itdUs, double ildDb, double alpha, int azimuth,
                   int sampleRate, int filterLen,
                   std::vector<double>& direct,
                   std::vector<double>& cross)
{
    const int itdSamples = std::max(1, static_cast<int>(std::llround(static_cast<double>(itdUs) * 1.0e-6
                                                                     * static_cast<double>(sampleRate))));
    const double theta = static_cast<double>(azimuth) * M_PI / 180.0;
    std::vector<double> linear = sourceFirwin2(filterLen, sampleRate, theta, alpha);
    normalize(linear, rms(linear));
    std::vector<double> minPhase = sourceMinimumPhase(linear);
    normalize(minPhase, rms(minPhase));
    normalize(minPhase, l2Norm(minPhase));
    sourceGetXtc(filterLen, ildDb, itdSamples, minPhase, direct, cross);
}

bool compareFilters(int sampleRate, int filterLen, int itdUs, double ildDb, double alpha, int azimuth)
{
    XtcStereoConfig config;
    config.itd_us = itdUs;
    config.ild_db = ildDb;
    config.ild_alpha = alpha;
    config.azimuth_deg = azimuth;
    config.filter_len = filterLen;
    config.amount = 1.0f;
    config.algorithm = XtcAlgorithm::Legacy33b1c86;

    const XtcDesignedFilters actual = XtcFilterDesigner::design(config, sampleRate);
    std::vector<double> direct;
    std::vector<double> cross;
    sourceProcess(itdUs, ildDb, alpha, azimuth, sampleRate, filterLen, direct, cross);

    double rmsError = 0.0;
    double peakError = 0.0;
    for (int i = 0; i < filterLen; ++i) {
        const double dd = static_cast<double>(actual.direct[static_cast<size_t>(i)]) - direct[static_cast<size_t>(i)];
        const double dc = static_cast<double>(actual.cross[static_cast<size_t>(i)]) - cross[static_cast<size_t>(i)];
        rmsError += dd * dd + dc * dc;
        peakError = std::max(peakError, std::max(std::abs(dd), std::abs(dc)));
    }
    rmsError = std::sqrt(rmsError / static_cast<double>(filterLen * 2));

    if (rmsError > 2.0e-6 || peakError > 2.0e-5) {
        std::fprintf(stderr,
                     "XTC source parity failed: sr=%d len=%d itd=%d ild=%.3f alpha=%.3f az=%d rms %.9g peak %.9g\n",
                     sampleRate, filterLen, itdUs, ildDb, alpha, azimuth, rmsError, peakError);
        return false;
    }
    return true;
}

bool checkAdjustableSlopeBoundary()
{
    constexpr int sampleRate = 48000;
    XtcStereoConfig config;
    config.itd_us = 235;
    config.ild_db = 18.0;
    config.ild_alpha = 1.4;
    config.azimuth_deg = 27;
    config.filter_len = 4096;

    for (const auto algorithm : { XtcAlgorithm::Legacy33b1c86,
                                  XtcAlgorithm::Corrected6723da8 }) {
        config.algorithm = algorithm;
        const auto faithful = XtcFilterDesigner::design(config, sampleRate);
        config.ild_slope_start_hz = 500.0;
        const auto adjusted = XtcFilterDesigner::design(config, sampleRate);
        config.ild_slope_start_hz = 200.0;
        bool finiteAndBounded = true;
        for (const auto* filter : { &adjusted.direct, &adjusted.cross })
            for (float sample : *filter)
                finiteAndBounded = finiteAndBounded
                    && std::isfinite(sample) && std::abs(sample) < 100.0f;

        const bool ok = faithful.latencySamples == 0
                     && adjusted.latencySamples == 0
                     && adjusted.direct.size() == static_cast<std::size_t>(config.filter_len)
                     && adjusted.cross.size() == static_cast<std::size_t>(config.filter_len)
                     && adjusted.direct != faithful.direct
                     && adjusted.cross != faithful.cross
                     && finiteAndBounded;
        if (!ok) {
            std::fprintf(stderr,
                         "adjustable slope boundary failed for algorithm %d: latency=%d finite=%d\n",
                         static_cast<int>(algorithm), adjusted.latencySamples,
                         finiteAndBounded ? 1 : 0);
            return false;
        }
    }
    return true;
}

bool checkCorrectedRaulFixtures()
{
    constexpr int sampleRate = 48000;
    XtcStereoConfig config;
    config.itd_us = 235;
    config.ild_db = 18.0;
    config.ild_alpha = 1.4;
    config.azimuth_deg = 27;
    config.filter_len = 4096;
    config.algorithm = XtcAlgorithm::Corrected6723da8;
    const auto actual = XtcFilterDesigner::design(config, sampleRate);

    struct Fixture { int index; float direct; float cross; };
    constexpr Fixture fixtures[] {
        { 0, 1.0f, 7.115076756936123e-19f },
        { 11, 1.5670109524204556e-20f, -0.11062663793563843f },
        { 22, 0.013927068561315536f, 0.0019418244482949376f },
        { 100, -0.00021407828899100423f, 0.001187854097224772f },
        { 500, -1.6836071381476359e-07f, -4.7706587793072686e-05f },
        { 1000, -8.630679815269104e-08f, -4.818333763978444e-06f },
        { 2000, 6.281256901274901e-07f, 4.7930261644069105e-06f },
        { 4095, 3.2933058946582605e-07f, 2.613978722365573e-06f },
    };
    for (const auto& fixture : fixtures) {
        const float directError = std::abs(actual.direct[static_cast<size_t>(fixture.index)]
                                           - fixture.direct);
        const float crossError = std::abs(actual.cross[static_cast<size_t>(fixture.index)]
                                          - fixture.cross);
        if (directError > 2.0e-6f || crossError > 2.0e-6f) {
            std::fprintf(stderr,
                         "Corrected upstream 6723da8 fixture failed at %d: direct %.9g cross %.9g\n",
                         fixture.index, directError, crossError);
            return false;
        }
    }
    return true;
}
}

int main()
{
    const bool ok =
        compareFilters(48000, 128, 500, 10.0, 1.8, 27) &&
        compareFilters(48000, 256, 500, 10.0, 1.8, 27) &&
        compareFilters(48000, 512, 237, 10.0, 1.8, 27) &&
        compareFilters(48000, 1024, 180, 8.0, 2.0, 20) &&
        compareFilters(96000, 1024, 237, 10.0, 1.8, 35) &&
        compareFilters(48000, 1000, 237, 10.0, 1.8, 27) &&
        compareFilters(44100, 999, 237, 8.0, 2.0, 20) &&
        checkCorrectedRaulFixtures() &&
        checkAdjustableSlopeBoundary();

    if (!ok)
        return 1;

    std::printf("XTC source parity test passed\n");
    return 0;
}
