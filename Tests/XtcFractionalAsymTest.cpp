// Self-checks for the fractional-ITD and asymmetric XTC designs ported from
// upstream natambio 1.1.2 (lib/xtc.c get_xtc_frac, lib/xtc_asym.c). They are
// the same invariants upstream's lib/test_xtc_asym.c pins:
//   * at a whole-sample ITD the frequency-domain ladder collapses onto the
//     time-domain one, shifted by the model delay;
//   * at a fractional ITD it does NOT (or it would be quietly rounding);
//   * the asymmetric design with identical sides reproduces the symmetric one,
//     with cross_left == cross_right;
//   * in a genuinely asymmetric layout each cross filter's leading tap sits at
//     the OTHER speaker's ITD, and the two differ;
//   * the model delay is a duration scaled to the rate;
//   * the asymmetric runtime path agrees with the mid/side path when both
//     cross filters coincide.

#include "DSP/NatAmbio/XtcFilterDesigner.h"
#include "DSP/NatAmbio/XtcProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

constexpr int kSampleRate = 48000;
constexpr int kLength = 4096;
constexpr double kPi = 3.14159265358979323846;

XtcStereoConfig baseConfig(int itdUs, double ildDb)
{
    XtcStereoConfig config;
    config.itd_us = itdUs;
    config.ild_db = ildDb;
    config.ild_alpha = 1.8;
    config.azimuth_deg = 20;
    config.ild_slope_start_hz = 200.0;
    config.filter_len = kLength;
    config.amount = 1.0f;
    config.algorithm = XtcAlgorithm::Corrected;
    return config;
}

double maxAbs(const std::vector<float>& x)
{
    double m = 0.0;
    for (const float v : x)
        m = std::max(m, std::abs(static_cast<double>(v)));
    return m;
}

// Relative max difference between a[n + shiftA] and b[n], over the overlap.
double relDiffShifted(const std::vector<float>& a, int shiftA, const std::vector<float>& b)
{
    const int n = static_cast<int>(std::min(a.size(), b.size())) - shiftA;
    double d = 0.0;
    for (int i = 0; i < n; ++i)
        d = std::max(d, std::abs(static_cast<double>(a[static_cast<size_t>(i + shiftA)])
                                 - static_cast<double>(b[static_cast<size_t>(i)])));
    const double ref = maxAbs(b);
    return ref > 0.0 ? d / ref : d;
}

int peakIndex(const std::vector<float>& x)
{
    int p = 0;
    for (int i = 0; i < static_cast<int>(x.size()); ++i)
        if (std::abs(x[static_cast<size_t>(i)]) > std::abs(x[static_cast<size_t>(p)]))
            p = i;
    return p;
}

bool allFinite(const std::vector<float>& x)
{
    for (const float v : x)
        if (!std::isfinite(v))
            return false;
    return true;
}

int fail(const char* message)
{
    std::fprintf(stderr, "%s\n", message);
    return 1;
}

}

int main()
{
    // ---- model delay is a duration, not a tap count ----------------------
    if (XtcFilterDesigner::modelDelaySamples(44100) != 59
        || XtcFilterDesigner::modelDelaySamples(48000) != 64
        || XtcFilterDesigner::modelDelaySamples(96000) != 128)
        return fail("model delay must scale 1.33 ms to the sample rate");

    const int md = XtcFilterDesigner::modelDelaySamples(kSampleRate);

    // ---- whole-sample ITD: fractional == integer, shifted by model delay ---
    {
        auto integer = baseConfig(250, 10.0);           // 12.0 samples at 48 kHz
        auto fractional = integer;
        fractional.algorithm = XtcAlgorithm::Fractional;

        if (XtcFilterDesigner::latencySamplesFor(integer, kSampleRate) != 0
            || XtcFilterDesigner::latencySamplesFor(fractional, kSampleRate) != md)
            return fail("only the fractional path may report the model delay as latency");

        const auto a = XtcFilterDesigner::design(integer, kSampleRate);
        const auto b = XtcFilterDesigner::design(fractional, kSampleRate);
        if (a.latencySamples != 0 || b.latencySamples != md || b.modelDelaySamples != md)
            return fail("designed latency must match latencySamplesFor()");
        if (b.asymmetric)
            return fail("symmetric configuration must not design asymmetric filters");

        const double dDirect = relDiffShifted(b.direct, md, a.direct);
        const double dCross = relDiffShifted(b.cross, md, a.cross);
        std::printf("whole-sample ITD: direct rel %.3e, cross rel %.3e\n", dDirect, dCross);
        if (dDirect > 1.0e-8 || dCross > 1.0e-8)
            return fail("fractional ladder must collapse onto the integer one at a whole-sample ITD");
    }

    // ---- fractional ITD: the two designs must differ ----------------------
    {
        auto integer = baseConfig(180, 10.0);           // 8.64 samples at 48 kHz
        auto fractional = integer;
        fractional.algorithm = XtcAlgorithm::Fractional;
        const auto a = XtcFilterDesigner::design(integer, kSampleRate);
        const auto b = XtcFilterDesigner::design(fractional, kSampleRate);
        const double moved = relDiffShifted(b.cross, md, a.cross);
        std::printf("fractional ITD: cross frac vs integer rel %.3e\n", moved);
        if (moved <= 1.0e-3)
            return fail("fractional ladder must not round the ITD");
    }

    // ---- asymmetric with identical sides == symmetric fractional ----------
    {
        auto sym = baseConfig(180, 10.0);
        sym.algorithm = XtcAlgorithm::Fractional;
        auto asym = sym;
        asym.asymmetric = true;
        asym.itd_us_right = 180;
        asym.ild_db_right = 10.0;

        const auto s = XtcFilterDesigner::design(sym, kSampleRate);
        const auto t = XtcFilterDesigner::design(asym, kSampleRate);
        if (!t.asymmetric || t.latencySamples != md)
            return fail("asymmetric design must flag itself and carry the model delay");

        const double dDirect = relDiffShifted(t.direct, 0, s.direct);
        const double dLeft = relDiffShifted(t.crossLeft, 0, s.cross);
        const double dRight = relDiffShifted(t.crossRight, 0, s.cross);
        const double dSides = relDiffShifted(t.crossLeft, 0, t.crossRight);
        std::printf("asym identical sides: direct %.3e, cross_l %.3e, cross_r %.3e, l-vs-r %.3e\n",
                    dDirect, dLeft, dRight, dSides);
        if (dDirect > 1.0e-6 || dLeft > 1.0e-6 || dRight > 1.0e-6)
            return fail("asymmetric design with identical sides must reproduce the symmetric one");
        if (dSides > 1.0e-7)
            return fail("identical sides must give identical cross filters");
    }

    // ---- a genuinely asymmetric layout -------------------------------------
    {
        auto asym = baseConfig(180, 10.0);
        asym.algorithm = XtcAlgorithm::Fractional;
        asym.asymmetric = true;
        asym.itd_us_right = 140;
        asym.ild_db_right = 8.0;

        const auto t = XtcFilterDesigner::design(asym, kSampleRate);
        if (!allFinite(t.direct) || !allFinite(t.crossLeft) || !allFinite(t.crossRight))
            return fail("asymmetric design produced a non-finite tap");

        const int sL = static_cast<int>(std::lround(180.0e-6 * kSampleRate));
        const int sR = static_cast<int>(std::lround(140.0e-6 * kSampleRate));
        const int pL = peakIndex(t.crossLeft);
        const int pR = peakIndex(t.crossRight);
        std::printf("asym layout: cross_l peak %d (ITD right %d + %d), cross_r peak %d (ITD left %d + %d)\n",
                    pL, sR, md, pR, sL, md);
        if (std::abs(pL - (sR + md)) > 1 || std::abs(pR - (sL + md)) > 1)
            return fail("each cross filter must lead at the OTHER speaker's ITD");
        if (relDiffShifted(t.crossLeft, 0, t.crossRight) <= 0.0)
            return fail("asymmetric sides must give different cross filters");
        // The leading delta sits at the model delay. Unlike the integer path,
        // the band-limited tails of the fractional ladder taps reach that
        // index, so it is unity to within a percent rather than exactly.
        if (peakIndex(t.direct) != md
            || std::abs(static_cast<double>(t.direct[static_cast<size_t>(md)]) - 1.0) > 0.02)
            return fail("direct filter must carry the unit delta at the model delay");
    }

    // ---- runtime: asymmetric path agrees with mid/side when sides coincide --
    {
        constexpr int kBlock = 256;
        constexpr int kBlocks = 24;
        auto sym = baseConfig(180, 10.0);
        sym.algorithm = XtcAlgorithm::Fractional;
        auto asym = sym;
        asym.asymmetric = true;
        asym.itd_us_right = 180;
        asym.ild_db_right = 10.0;
        auto skewed = asym;
        skewed.itd_us_right = 140;
        skewed.ild_db_right = 8.0;

        XtcProcessor symmetric(kSampleRate, kBlock);
        XtcProcessor identical(kSampleRate, kBlock);
        XtcProcessor different(kSampleRate, kBlock);
        symmetric.configure(sym);
        identical.configure(asym);
        different.configure(skewed);
        if (symmetric.isAsymmetric() || !identical.isAsymmetric() || !different.isAsymmetric())
            return fail("runtime must take the asymmetric path only for asymmetric designs");
        if (symmetric.getLatencySamples() != md || identical.getLatencySamples() != md)
            return fail("runtime must report the model delay as latency");

        std::vector<float> l(kBlock), r(kBlock);
        std::vector<float> sL(kBlock), sR(kBlock), iL(kBlock), iR(kBlock), dL(kBlock), dR(kBlock);
        double worstSame = 0.0, worstDiff = 0.0, level = 0.0;
        for (int block = 0; block < kBlocks; ++block) {
            for (int i = 0; i < kBlock; ++i) {
                const double t = static_cast<double>(block * kBlock + i) / kSampleRate;
                l[static_cast<size_t>(i)] = static_cast<float>(0.17 * std::sin(2.0 * kPi * 317.0 * t)
                    + 0.09 * std::sin(2.0 * kPi * 1601.0 * t + 0.2));
                r[static_cast<size_t>(i)] = static_cast<float>(0.13 * std::sin(2.0 * kPi * 503.0 * t + 0.7)
                    - 0.06 * std::sin(2.0 * kPi * 1217.0 * t));
            }
            symmetric.process(l.data(), r.data(), sL.data(), sR.data(), kBlock, sym);
            identical.process(l.data(), r.data(), iL.data(), iR.data(), kBlock, asym);
            different.process(l.data(), r.data(), dL.data(), dR.data(), kBlock, skewed);
            for (int i = 0; i < kBlock; ++i) {
                const auto k = static_cast<size_t>(i);
                worstSame = std::max({ worstSame,
                                       std::abs(static_cast<double>(sL[k]) - iL[k]),
                                       std::abs(static_cast<double>(sR[k]) - iR[k]) });
                worstDiff = std::max({ worstDiff,
                                       std::abs(static_cast<double>(sL[k]) - dL[k]),
                                       std::abs(static_cast<double>(sR[k]) - dR[k]) });
                level = std::max({ level, std::abs(static_cast<double>(sL[k])),
                                   std::abs(static_cast<double>(sR[k])) });
            }
        }
        std::printf("runtime: identical sides max |diff| %.3e, skewed sides max |diff| %.3e, level %.3f\n",
                    worstSame, worstDiff, level);
        if (level <= 0.01)
            return fail("runtime produced no signal");
        if (worstSame > 2.0e-5)
            return fail("asymmetric runtime must agree with the mid/side path when the sides coincide");
        if (worstDiff < 1.0e-4)
            return fail("skewed sides must change the rendered output");
    }

    std::printf("XTC fractional and asymmetric contracts verified\n");
    return 0;
}
