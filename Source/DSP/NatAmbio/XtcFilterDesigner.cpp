#include "XtcFilterDesigner.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace {
constexpr double kDbOct = 6.0;
constexpr double kHighShelfHz = 20000.0;
constexpr double kHighShelfDbOct = -36.0;
constexpr int kNumSteps = 32;
// The asymmetric recursion is written in round trips (upstream NRUNGS).
constexpr int kNumRungs = kNumSteps / 2;
constexpr double kLogEps = 1.0e-12;
// Upstream DSP_MAX_LEN: bound on any transform length handled here.
constexpr int kMaxTransformLen = 1 << 26;

int ceilLog2Pow(int value)
{
    int power = 1;
    while (power < value)
        power <<= 1;
    return power;
}

bool isPowerOfTwo(int value)
{
    return value > 0 && (value & (value - 1)) == 0;
}

double rms(const std::vector<double>& data)
{
    if (data.empty())
        return 0.0;

    double sum = 0.0;
    for (double v : data)
        sum += v * v;
    return std::sqrt(sum / static_cast<double>(data.size()));
}

double l2Norm(const std::vector<double>& data)
{
    double sum = 0.0;
    for (double v : data)
        sum += v * v;
    return std::sqrt(sum);
}

void normalizeBy(std::vector<double>& data, double divisor)
{
    if (divisor <= 0.0)
        return;

    for (double& v : data)
        v /= divisor;
}

void radix2Fft(std::vector<std::complex<double>>& a, bool inverse, bool exactTwiddles = false)
{
    const int n = static_cast<int>(a.size());
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[static_cast<size_t>(i)], a[static_cast<size_t>(j)]);
    }

    for (int len = 2; len <= n; len <<= 1) {
        const double angle = (inverse ? 2.0 : -2.0) * M_PI / static_cast<double>(len);
        const std::complex<double> wlen(std::cos(angle), std::sin(angle));
        for (int i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (int j = 0; j < len / 2; ++j) {
                if (exactTwiddles)
                    w = { std::cos(angle * j), std::sin(angle * j) };
                const auto u = a[static_cast<size_t>(i + j)];
                const auto v = a[static_cast<size_t>(i + j + len / 2)] * w;
                a[static_cast<size_t>(i + j)] = u + v;
                a[static_cast<size_t>(i + j + len / 2)] = u - v;
                if (!exactTwiddles)
                    w *= wlen;
            }
        }
    }

    if (inverse) {
        const double scale = 1.0 / static_cast<double>(n);
        for (auto& v : a)
            v *= scale;
    }
}

// The upstream minimum-phase transform asks FFTW to transform exactly n
// samples. Bluestein's algorithm preserves that DFT length while allowing us
// to keep the small, dependency-free radix-2 FFT used elsewhere in this port.
void fft(std::vector<std::complex<double>>& a, bool inverse, bool exactTwiddles = false)
{
    const int n = static_cast<int>(a.size());
    if (n <= 1)
        return;

    if (isPowerOfTwo(n)) {
        radix2Fft(a, inverse, exactTwiddles);
        return;
    }

    const int convolutionSize = ceilLog2Pow(2 * n - 1);
    std::vector<std::complex<double>> chirped(static_cast<size_t>(convolutionSize));
    std::vector<std::complex<double>> kernel(static_cast<size_t>(convolutionSize));
    const double direction = inverse ? 1.0 : -1.0;

    for (int i = 0; i < n; ++i) {
        const auto phaseIndex = static_cast<long long>(i) * static_cast<long long>(i)
            % static_cast<long long>(2 * n);
        const double angle = direction * M_PI * static_cast<double>(phaseIndex)
            / static_cast<double>(n);
        const std::complex<double> chirp(std::cos(angle), std::sin(angle));
        const std::complex<double> kernelValue(std::cos(-angle), std::sin(-angle));
        chirped[static_cast<size_t>(i)] = a[static_cast<size_t>(i)] * chirp;
        kernel[static_cast<size_t>(i)] = kernelValue;
        if (i != 0)
            kernel[static_cast<size_t>(convolutionSize - i)] = kernelValue;
    }

    radix2Fft(chirped, false, true);
    radix2Fft(kernel, false, true);
    for (int i = 0; i < convolutionSize; ++i)
        chirped[static_cast<size_t>(i)] *= kernel[static_cast<size_t>(i)];
    radix2Fft(chirped, true, true);

    const double scale = inverse ? 1.0 / static_cast<double>(n) : 1.0;
    for (int i = 0; i < n; ++i) {
        const auto phaseIndex = static_cast<long long>(i) * static_cast<long long>(i)
            % static_cast<long long>(2 * n);
        const double angle = direction * M_PI * static_cast<double>(phaseIndex)
            / static_cast<double>(n);
        const std::complex<double> chirp(std::cos(angle), std::sin(angle));
        a[static_cast<size_t>(i)] = chirped[static_cast<size_t>(i)] * chirp * scale;
    }
}

std::vector<std::complex<double>> rfft(const std::vector<double>& input,
                                      int fftSize,
                                      bool exactTwiddles = false)
{
    std::vector<std::complex<double>> data(static_cast<size_t>(fftSize));
    const int copyCount = std::min(static_cast<int>(input.size()), fftSize);
    for (int i = 0; i < copyCount; ++i)
        data[static_cast<size_t>(i)] = input[static_cast<size_t>(i)];
    fft(data, false, exactTwiddles);
    data.resize(static_cast<size_t>(fftSize / 2 + 1));
    return data;
}

std::vector<double> irfft(const std::vector<std::complex<double>>& halfSpectrum,
                          int fftSize,
                          bool exactTwiddles = false)
{
    std::vector<std::complex<double>> spectrum(static_cast<size_t>(fftSize));
    const int halfSize = static_cast<int>(halfSpectrum.size());
    for (int i = 0; i < halfSize; ++i)
        spectrum[static_cast<size_t>(i)] = halfSpectrum[static_cast<size_t>(i)];
    for (int i = 1; i <= (fftSize - 1) / 2; ++i)
        spectrum[static_cast<size_t>(fftSize - i)] = std::conj(spectrum[static_cast<size_t>(i)]);

    fft(spectrum, true, exactTwiddles);

    std::vector<double> out(static_cast<size_t>(fftSize), 0.0);
    for (int i = 0; i < fftSize; ++i)
        out[static_cast<size_t>(i)] = spectrum[static_cast<size_t>(i)].real();
    return out;
}

// ---------------------------------------------------------------------------
// Half-spectrum helpers for the fractional-ITD ladders. These mirror upstream
// dsp_rfft / dsp_spectrum_add_delayed / dsp_spectrum_mul / dsp_irfft
// (lib/dsp.c, 1.1.2) on top of the port's own FFT.
// ---------------------------------------------------------------------------
using HalfSpectrum = std::vector<std::complex<double>>;

void forceRealEnds(HalfSpectrum& spec)
{
    // DC and Nyquist of a real signal are real; a fractional shift breaks the
    // latter unless it is forced.
    if (spec.empty())
        return;
    spec.front() = { spec.front().real(), 0.0 };
    spec.back() = { spec.back().real(), 0.0 };
}

// The fractional frames are large (2^17 bins for a 4096-tap design), so these
// transforms use the recurrence twiddles rather than a sine per butterfly:
// the design has to finish within a slider's debounce, and the recurrence
// error (~1e-13 relative over these sizes) sits far below the ladder's own
// -55 dB residual. The pinned integer path keeps its exact twiddles.
HalfSpectrum spectrumOf(const std::vector<double>& time, int nfft)
{
    auto spec = rfft(time, nfft, false);
    forceRealEnds(spec);
    return spec;
}

void spectrumAddDelayed(HalfSpectrum& spec, int nfft, double gain, double delay)
{
    const int half = nfft / 2 + 1;
    const double n = static_cast<double>(nfft);
    // exp(-j*2*pi*k*delay/n) by rotation, re-anchored exactly every so many
    // bins so the recurrence error cannot accumulate across the frame. The
    // anchor reduces the phase modulo nfft before scaling: k*delay reaches
    // ~1e8 here, and handing that straight to cos() would spend a third of
    // the mantissa on argument reduction.
    constexpr int kResyncBins = 64;
    const double stepAngle = -2.0 * M_PI * std::fmod(delay, n) / n;
    const std::complex<double> step(std::cos(stepAngle), std::sin(stepAngle));
    std::complex<double> phase(1.0, 0.0);
    for (int k = 0; k < half; ++k) {
        if ((k % kResyncBins) == 0) {
            const double ang = -2.0 * M_PI
                * std::fmod(static_cast<double>(k) * delay, n) / n;
            phase = { std::cos(ang), std::sin(ang) };
        }
        spec[static_cast<size_t>(k)] += gain * phase;
        phase *= step;
    }
    forceRealEnds(spec);
}

void spectrumMultiply(HalfSpectrum& a, const HalfSpectrum& b)
{
    for (size_t k = 0; k < a.size(); ++k)
        a[k] *= b[k];
}

std::vector<double> spectrumToTime(HalfSpectrum spec, int nfft, int length)
{
    forceRealEnds(spec);
    auto time = irfft(spec, nfft, false);
    time.resize(static_cast<size_t>(std::max(0, length)), 0.0);
    return time;
}

int frameSizeFor(double span)
{
    if (!(span > 0.0) || span > static_cast<double>(kMaxTransformLen))
        return 0;
    return ceilLog2Pow(static_cast<int>(std::ceil(span)));
}

}

XtcDesignedFilters XtcFilterDesigner::design(const XtcStereoConfig& config, int sampleRate)
{
    XtcDesignedFilters result;
    result.sampleRate = sampleRate;

    const int filterLen = std::max(2, config.filter_len);

    // itd_us * sample_rate is formed in double, as upstream, and never allowed
    // below one sample.
    const double itdExact = std::max(1.0, static_cast<double>(config.itd_us) * 1.0e-6
                                               * static_cast<double>(sampleRate));
    result.itdSamples = std::max(1, static_cast<int>(std::llround(itdExact)));

    const double theta = degToRad(static_cast<double>(config.azimuth_deg));

    std::vector<double> hMin = designIldFilter(filterLen, sampleRate, theta,
                                               config.ild_alpha,
                                               config.ild_slope_start_hz,
                                               config.algorithm);

    std::vector<double> direct;
    std::vector<double> cross;
    std::vector<double> crossLeft;
    std::vector<double> crossRight;

    if (!usesFractionalPath(config)) {
        getXtc(filterLen, config.ild_db, result.itdSamples, hMin, direct, cross,
               config.algorithm);
        crossLeft = cross;
        crossRight = cross;
    } else {
        // Upstream rejects a model delay at or past the filter length; this
        // port bounds it so a short test filter still designs.
        const int modelDelay = std::clamp(modelDelaySamples(sampleRate), 0, filterLen / 2);
        result.modelDelaySamples = modelDelay;
        result.latencySamples = modelDelay;

        if (config.asymmetric) {
            const double itdRightExact = std::max(1.0,
                static_cast<double>(config.itd_us_right) * 1.0e-6
                    * static_cast<double>(sampleRate));
            result.itdSamplesRight = std::max(1, static_cast<int>(std::llround(itdRightExact)));

            // Azimuth, alpha and the bass rolloff are shared by both speakers in
            // this port, so the per-side and round-trip ILD filters coincide:
            // upstream's mean of the two log-magnitudes is the filter itself.
            getXtcAsymFrac(filterLen, config.ild_db, config.ild_db_right,
                           itdExact, itdRightExact,
                           hMin, hMin, hMin, modelDelay,
                           direct, crossLeft, crossRight);
            cross = crossLeft;
            result.asymmetric = true;
        } else {
            getXtcFrac(filterLen, config.ild_db, itdExact, hMin, modelDelay, direct, cross);
            crossLeft = cross;
            crossRight = cross;
        }
    }

    const int outputLength = static_cast<int>(direct.size());
    result.direct.resize(static_cast<size_t>(outputLength));
    result.cross.resize(static_cast<size_t>(outputLength));
    result.crossLeft.resize(static_cast<size_t>(outputLength));
    result.crossRight.resize(static_cast<size_t>(outputLength));
    for (int i = 0; i < outputLength; ++i) {
        const auto index = static_cast<size_t>(i);
        result.direct[index] = static_cast<float>(direct[index]);
        result.cross[index] = static_cast<float>(cross[index]);
        result.crossLeft[index] = static_cast<float>(crossLeft[index]);
        result.crossRight[index] = static_cast<float>(crossRight[index]);
    }
    return result;
}

int XtcFilterDesigner::modelDelaySamples(int sampleRate)
{
    if (sampleRate <= 0)
        return XTC_MODEL_DELAY_REF_SAMPLES;
    // Formed in double and rounded rather than integer-divided: at 44.1 kHz
    // the exact value is 58.8, and truncating would drift the compensation by
    // a sample for nothing.
    const double d = static_cast<double>(XTC_MODEL_DELAY_REF_SAMPLES)
        * static_cast<double>(sampleRate) / static_cast<double>(XTC_MODEL_DELAY_REF_RATE);
    if (d < 1.0)
        return 1;
    if (d > static_cast<double>(XTC_FILTER_LEN_MAX / 2))
        return XTC_FILTER_LEN_MAX / 2;
    return static_cast<int>(std::lround(d));
}

bool XtcFilterDesigner::usesFractionalPath(const XtcStereoConfig& config)
{
    // Asymmetric design exists only on the fractional path in this port.
    return config.asymmetric || config.algorithm == XtcAlgorithm::Fractional;
}

int XtcFilterDesigner::latencySamplesFor(const XtcStereoConfig& config, int sampleRate)
{
    if (!usesFractionalPath(config))
        return 0;
    const int filterLen = std::max(2, config.filter_len);
    return std::clamp(modelDelaySamples(sampleRate), 0, filterLen / 2);
}

double XtcFilterDesigner::degToRad(double degrees)
{
    return degrees * M_PI / 180.0;
}

double XtcFilterDesigner::evaluateIldDb(double frequencyHz,
                                        double azimuthDegrees,
                                        double alpha,
                                        double slopeStartHz)
{
    if (!std::isfinite(frequencyHz) || !std::isfinite(azimuthDegrees)
        || !std::isfinite(alpha) || !std::isfinite(slopeStartHz)
        || frequencyHz <= 0.0)
        return 0.0;
    return ildDbModel(frequencyHz, degToRad(azimuthDegrees), alpha, slopeStartHz);
}

double XtcFilterDesigner::ildLogEmpirical(double theta, double frequencyHz, double alpha,
                                          double slopeStartHz)
{
    const double f = std::max(frequencyHz, slopeStartHz);
    const double aF = alpha * 10.0 * std::log10(f / 1000.0 + 1.0);
    return aF * std::sin(theta);
}

double XtcFilterDesigner::ildDbModel(double frequencyHz, double theta, double alpha,
                                     double requestedSlopeStartHz)
{
    const double slopeStartHz = std::clamp(requestedSlopeStartHz, 60.0, 500.0);
    double db = 0.0;
    if (frequencyHz > slopeStartHz) {
        db = -ildLogEmpirical(theta, frequencyHz, alpha, slopeStartHz);
    } else {
        const double ildFLim = ildLogEmpirical(theta, slopeStartHz, alpha,
                                               slopeStartHz);
        db = -kDbOct * (std::log2(slopeStartHz) - std::log2(frequencyHz)) - ildFLim;
    }

    if (frequencyHz > kHighShelfHz)
        db += kHighShelfDbOct * std::log2(frequencyHz / kHighShelfHz);

    return db;
}

std::vector<double> XtcFilterDesigner::firwin2(int numTaps, int sampleRate, double theta,
                                               double alpha, double slopeStartHz)
{
    const int nfreqs = 1 + ceilLog2Pow(numTaps);
    const int realSize = 2 * (nfreqs - 1);
    const double nyquistHz = 0.5 * static_cast<double>(sampleRate);
    const double delay = 0.5 * static_cast<double>(numTaps - 1);

    std::vector<std::complex<double>> spectrum(static_cast<size_t>(nfreqs));
    for (int i = 0; i < nfreqs; ++i) {
        double gainLinear = 0.0;
        if (i != 0 && i != nfreqs - 1) {
            const double frequencyHz = (static_cast<double>(i) / static_cast<double>(nfreqs - 1)) * nyquistHz;
            gainLinear = std::pow(10.0,
                ildDbModel(frequencyHz, theta, alpha, slopeStartHz) / 20.0);
        }

        const double x = static_cast<double>(i) / static_cast<double>(nfreqs - 1);
        const double phase = -M_PI * x * delay;
        spectrum[static_cast<size_t>(i)] = gainLinear * std::complex<double>(std::cos(phase), std::sin(phase));
    }

    std::vector<double> time = irfft(spectrum, realSize);
    std::vector<double> out(static_cast<size_t>(numTaps), 0.0);
    for (int n = 0; n < numTaps; ++n) {
        const double window = 0.54 - 0.46 * std::cos(2.0 * M_PI * static_cast<double>(n)
                                                      / static_cast<double>(numTaps - 1));
        out[static_cast<size_t>(n)] = time[static_cast<size_t>(n)] * window;
    }
    return out;
}

std::vector<double> XtcFilterDesigner::designIldFilter(int numTaps, int sampleRate, double theta,
                                                       double alpha, double slopeStartHz,
                                                       XtcAlgorithm algorithm)
{
    std::vector<double> hLinear = firwin2(numTaps, sampleRate, theta, alpha, slopeStartHz);
    normalizeBy(hLinear, rms(hLinear));

    std::vector<double> hMin = minimumPhase(hLinear, algorithm);
    normalizeBy(hMin, rms(hMin));
    // L2 normalisation before entering the recursion: the filter must carry
    // spectral shape only, never level.
    normalizeBy(hMin, l2Norm(hMin));
    return hMin;
}

std::vector<double> XtcFilterDesigner::minimumPhase(
    const std::vector<double>& input,
    XtcAlgorithm algorithm)
{
    const int n = static_cast<int>(input.size());
    // Every algorithm after the legacy one oversamples the cepstral transform
    // (upstream 366a843).
    const bool corrected = algorithm != XtcAlgorithm::Legacy;
    const int fftSize = corrected ? ceilLog2Pow(n) * 8 : n;
    std::vector<std::complex<double>> xFreq = rfft(input, fftSize, corrected);

    std::vector<std::complex<double>> logMag(static_cast<size_t>(fftSize / 2 + 1));
    for (int i = 0; i <= fftSize / 2; ++i)
        logMag[static_cast<size_t>(i)] = std::log(std::abs(xFreq[static_cast<size_t>(i)]) + kLogEps);

    std::vector<double> ceps = irfft(logMag, fftSize, corrected);

    if ((fftSize % 2) == 0) {
        for (int i = 1; i < fftSize / 2; ++i)
            ceps[static_cast<size_t>(i)] *= 2.0;
        for (int i = fftSize / 2 + 1; i < fftSize; ++i)
            ceps[static_cast<size_t>(i)] = 0.0;
    } else {
        for (int i = 1; i <= (fftSize - 1) / 2; ++i)
            ceps[static_cast<size_t>(i)] *= 2.0;
        for (int i = (fftSize - 1) / 2 + 1; i < fftSize; ++i)
            ceps[static_cast<size_t>(i)] = 0.0;
    }

    std::vector<std::complex<double>> cepsFreq = rfft(ceps, fftSize, corrected);
    for (auto& v : cepsFreq)
        v = std::exp(v);

    auto minimum = irfft(cepsFreq, fftSize, corrected);
    minimum.resize(static_cast<size_t>(n));
    return minimum;
}

std::vector<double> XtcFilterDesigner::fftConvolveTruncate(const std::vector<double>& a,
                                                           const std::vector<double>& b,
                                                           int outputLength,
                                                           bool exactTwiddles)
{
    const int convLength = static_cast<int>(a.size() + b.size() - 1);
    const int fftSize = ceilLog2Pow(convLength);

    std::vector<std::complex<double>> af(static_cast<size_t>(fftSize));
    std::vector<std::complex<double>> bf(static_cast<size_t>(fftSize));

    for (size_t i = 0; i < a.size(); ++i)
        af[i] = a[i];
    for (size_t i = 0; i < b.size(); ++i)
        bf[i] = b[i];

    fft(af, false, exactTwiddles);
    fft(bf, false, exactTwiddles);
    for (int i = 0; i < fftSize; ++i)
        af[static_cast<size_t>(i)] *= bf[static_cast<size_t>(i)];
    fft(af, true, exactTwiddles);

    std::vector<double> out(static_cast<size_t>(outputLength), 0.0);
    const int copyCount = std::min(outputLength, convLength);
    for (int i = 0; i < copyCount; ++i)
        out[static_cast<size_t>(i)] = af[static_cast<size_t>(i)].real();
    return out;
}

void XtcFilterDesigner::getXtc(int length,
                               double attenuationDb,
                               int delaySamples,
                               const std::vector<double>& ildFilter,
                               std::vector<double>& direct,
                               std::vector<double>& cross,
                               XtcAlgorithm algorithm)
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

        const bool corrected = algorithm != XtcAlgorithm::Legacy;
        direct = fftConvolveTruncate(direct, ildFilter, length, corrected);
        cross = fftConvolveTruncate(cross, ildFilter, length, corrected);

        dirAtt += 2.0 * attenuationDb;
        crossAtt += 2.0 * attenuationDb;
        n -= 2 * delaySamples;
    }

    direct[0] = 1.0;
}

void XtcFilterDesigner::getXtcFrac(int length, double attenuationDb, double delaySamples,
                                   const std::vector<double>& ildFilter, int modelDelay,
                                   std::vector<double>& direct, std::vector<double>& cross)
{
    direct.assign(static_cast<size_t>(std::max(0, length)), 0.0);
    cross.assign(static_cast<size_t>(std::max(0, length)), 0.0);
    if (length < 2 || !std::isfinite(delaySamples) || delaySamples <= 0.0
        || !std::isfinite(attenuationDb) || attenuationDb <= 0.0
        || modelDelay < 0 || modelDelay >= length
        || static_cast<int>(ildFilter.size()) < length) {
        if (!direct.empty())
            direct[0] = 1.0;
        return;
    }

    // The frame has to hold the entire linear convolution, so that nothing
    // wraps back into the first `length` samples: the ladder reaches
    // NSTEPS*delay and the deepest term carries NSTEPS/2 chained ILD
    // convolutions. Truncating each pass (getXtc) and truncating once at the
    // end (here) keep the same first `length` taps, since every later
    // operation is a causal convolution.
    const double span = std::ceil(static_cast<double>(kNumSteps) * delaySamples)
        + static_cast<double>(kNumSteps / 2) * static_cast<double>(length - 1)
        + static_cast<double>(modelDelay) + static_cast<double>(length) + 1.0;
    const int nfft = frameSizeFor(span);
    if (nfft == 0) {
        direct[0] = 1.0;
        return;
    }
    const int half = nfft / 2 + 1;

    const HalfSpectrum ild = spectrumOf(ildFilter, nfft);
    HalfSpectrum directSpec(static_cast<size_t>(half), { 0.0, 0.0 });
    HalfSpectrum crossSpec(static_cast<size_t>(half), { 0.0, 0.0 });

    // Same ladder as getXtc(), same order: place the two taps of the rung,
    // then filter both accumulators. Only the placement differs: a
    // linear-phase factor at (k+1)*delay and k*delay instead of a write at a
    // rounded index.
    double crossAtt = -attenuationDb * static_cast<double>(kNumSteps - 1);
    double dirAtt = -attenuationDb * static_cast<double>(kNumSteps);

    for (int k = kNumSteps - 1; k > 0; k -= 2) {
        spectrumAddDelayed(directSpec, nfft, std::pow(10.0, dirAtt / 20.0),
                           static_cast<double>(k + 1) * delaySamples);
        spectrumAddDelayed(crossSpec, nfft, -std::pow(10.0, crossAtt / 20.0),
                           static_cast<double>(k) * delaySamples);

        spectrumMultiply(directSpec, ild);
        spectrumMultiply(crossSpec, ild);

        dirAtt += 2.0 * attenuationDb;
        crossAtt += 2.0 * attenuationDb;
    }

    // The leading delta: a delta at n = 0 is a flat 1 across the spectrum.
    // Index 0 is untouched by the ladder, so accumulating here and assigning
    // in getXtc() come to the same thing.
    for (auto& bin : directSpec)
        bin += 1.0;

    if (modelDelay > 0) {
        HalfSpectrum ramp(static_cast<size_t>(half), { 0.0, 0.0 });
        spectrumAddDelayed(ramp, nfft, 1.0, static_cast<double>(modelDelay));
        spectrumMultiply(directSpec, ramp);
        spectrumMultiply(crossSpec, ramp);
    }

    direct = spectrumToTime(std::move(directSpec), nfft, length);
    cross = spectrumToTime(std::move(crossSpec), nfft, length);
}

void XtcFilterDesigner::getXtcAsymFrac(int length,
                                       double attLeftDb, double attRightDb,
                                       double delayLeft, double delayRight,
                                       const std::vector<double>& ildMean,
                                       const std::vector<double>& ildLeft,
                                       const std::vector<double>& ildRight,
                                       int modelDelay,
                                       std::vector<double>& direct,
                                       std::vector<double>& crossLeft,
                                       std::vector<double>& crossRight)
{
    direct.assign(static_cast<size_t>(std::max(0, length)), 0.0);
    crossLeft.assign(static_cast<size_t>(std::max(0, length)), 0.0);
    crossRight.assign(static_cast<size_t>(std::max(0, length)), 0.0);
    if (length < 2
        || !std::isfinite(delayLeft) || delayLeft <= 0.0
        || !std::isfinite(delayRight) || delayRight <= 0.0
        || !std::isfinite(attLeftDb) || attLeftDb <= 0.0
        || !std::isfinite(attRightDb) || attRightDb <= 0.0
        || modelDelay < 0 || modelDelay >= length
        || static_cast<int>(ildMean.size()) < length
        || static_cast<int>(ildLeft.size()) < length
        || static_cast<int>(ildRight.size()) < length) {
        if (!direct.empty())
            direct[0] = 1.0;
        return;
    }

    const double T = delayLeft + delayRight;
    const double attStep = attLeftDb + attRightDb;

    // The direct filter reaches NRUNGS*T with NRUNGS chained round-trip
    // convolutions; a cross filter reaches (NRUNGS-1)*T + its own side delay
    // with NRUNGS convolutions in total. Bounding both with
    // NRUNGS*(T + length - 1) + max delay covers the pair.
    const double maxDelay = std::max(delayLeft, delayRight);
    const double span = std::ceil(static_cast<double>(kNumRungs) * T + maxDelay)
        + static_cast<double>(kNumRungs) * static_cast<double>(length - 1)
        + static_cast<double>(modelDelay) + static_cast<double>(length) + 1.0;
    const int nfft = frameSizeFor(span);
    if (nfft == 0) {
        direct[0] = 1.0;
        return;
    }
    const int half = nfft / 2 + 1;

    const HalfSpectrum mean = spectrumOf(ildMean, nfft);
    const HalfSpectrum sideLeft = spectrumOf(ildLeft, nfft);
    const HalfSpectrum sideRight = spectrumOf(ildRight, nfft);
    HalfSpectrum dir(static_cast<size_t>(half), { 0.0, 0.0 });
    HalfSpectrum cl(static_cast<size_t>(half), { 0.0, 0.0 });
    HalfSpectrum cr(static_cast<size_t>(half), { 0.0, 0.0 });

    // The ladder is built from the top rung down, exactly as in getXtc(): a
    // tap added at iteration k is convolved once per remaining iteration, so
    // it ends up carrying k applications of the round-trip ILD filter.
    //
    // Rung i of the direct filter sits at i*T with (a_l*a_r)^i, and rung i of
    // the cross filter feeding the left speaker sits at (i-1)*T + delay_r with
    // a_r*(a_l*a_r)^(i-1): it cancels the RIGHT speaker's crosstalk, hence the
    // right side's delay, level and (below) spectrum.
    for (int k = kNumRungs; k >= 1; --k) {
        spectrumAddDelayed(dir, nfft,
                           std::pow(10.0, -static_cast<double>(k) * attStep / 20.0),
                           static_cast<double>(k) * T);

        // Cross rung i = k+1: added one iteration after the direct rung of the
        // same index so that it accumulates i-1 round-trip convolutions, the
        // remaining one being the per-side filter applied after the loop.
        if (k < kNumRungs) {
            spectrumAddDelayed(cl, nfft,
                               -std::pow(10.0, -(attRightDb + static_cast<double>(k) * attStep) / 20.0),
                               static_cast<double>(k) * T + delayRight);
            spectrumAddDelayed(cr, nfft,
                               -std::pow(10.0, -(attLeftDb + static_cast<double>(k) * attStep) / 20.0),
                               static_cast<double>(k) * T + delayLeft);
        }

        spectrumMultiply(dir, mean);

        // Skipped on the first pass, where both cross accumulators are still
        // all zeros and the multiplication would be pure work.
        if (k < kNumRungs) {
            spectrumMultiply(cl, mean);
            spectrumMultiply(cr, mean);
        }
    }

    // Rung i = 1 of each cross filter: the first cancellation, which has not
    // made any round trip yet and therefore carries no round-trip filter.
    spectrumAddDelayed(cl, nfft, -std::pow(10.0, -attRightDb / 20.0), delayRight);
    spectrumAddDelayed(cr, nfft, -std::pow(10.0, -attLeftDb / 20.0), delayLeft);

    // The single per-side application: every cross rung crosses its own
    // side's head shadow exactly once, whatever its order. This is what keeps
    // the two cross filters spectrally distinct in an asymmetric layout.
    spectrumMultiply(cl, sideRight);
    spectrumMultiply(cr, sideLeft);

    // The leading delta at n = 0: flat 1 across the spectrum.
    for (auto& bin : dir)
        bin += 1.0;

    if (modelDelay > 0) {
        // One more linear-phase factor, common to the three filters.
        HalfSpectrum ramp(static_cast<size_t>(half), { 0.0, 0.0 });
        spectrumAddDelayed(ramp, nfft, 1.0, static_cast<double>(modelDelay));
        spectrumMultiply(dir, ramp);
        spectrumMultiply(cl, ramp);
        spectrumMultiply(cr, ramp);
    }

    direct = spectrumToTime(std::move(dir), nfft, length);
    crossLeft = spectrumToTime(std::move(cl), nfft, length);
    crossRight = spectrumToTime(std::move(cr), nfft, length);
}
