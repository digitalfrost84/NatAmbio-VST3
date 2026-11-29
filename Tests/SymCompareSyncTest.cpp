// SYM compare must switch balances and XTC filters as one unit. The core
// centres the NAE balances exactly while the active XTC filter set is the
// SYM-compare design, so:
//   * a SYM request whose filters are not installed yet changes nothing,
//   * once the SYM filters are active the balances are centred, bit-identical
//     to the same filters with 0 dB balances,
//   * switching back restores the balances only with the asymmetric filters.

#include "DSP/NatAmbio/NatAmbioCoreProcessor.h"
#include "DSP/NatAmbio/XtcProcessor.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

namespace
{
constexpr int kRate = 48000;
constexpr int kBlock = 256;
constexpr int kBlocks = 40;

struct Out { std::vector<float> l, r; };

NatAmbioStereoConfig baseConfig(double ambBal, double mainBal)
{
    NatAmbioStereoConfig c;
    c.nae_enabled = true;
    c.xtc_enabled = true;
    c.nae.steps_length = kBlock * 4;
    c.nae.amb_balance_db = ambBal;
    c.nae.main_balance_db = mainBal;
    c.xtc.algorithm = XtcAlgorithm::Fractional;
    c.xtc.asymmetric = true;
    c.xtc.ild_db_right = c.xtc.ild_db + 3.0;
    return c;
}

XtcStereoConfig symDesign(const XtcStereoConfig& asym)
{
    XtcStereoConfig s = asym;
    s.asymmetric = false;
    s.ild_db = asym.ild_db_right;
    s.itd_us = asym.itd_us_right;
    s.symmetric_compare = true;
    return s;
}

// filters: design installed at prepare; request: config passed per block.
Out render(const XtcStereoConfig& filters, NatAmbioStereoConfig request)
{
    NatAmbioCoreProcessor core(kRate, kBlock);
    core.prepare(kRate, kBlock);
    core.configureXtc(filters);
    request.xtc = filters.symmetric_compare ? filters : request.xtc;
    Out o;
    o.l.assign(kBlock * kBlocks, 0.0f);
    o.r.assign(kBlock * kBlocks, 0.0f);
    std::vector<float> inL(kBlock), inR(kBlock);
    unsigned seed = 1;
    for (int b = 0; b < kBlocks; ++b) {
        for (int i = 0; i < kBlock; ++i) {
            const double t = (b * kBlock + i) / double(kRate);
            seed = seed * 1664525u + 1013904223u;
            const float noise = float((seed >> 9) & 0x7fff) / 32768.0f - 0.5f;
            inL[i] = float(0.4 * std::sin(2 * M_PI * 440 * t)) + 0.15f * noise;
            inR[i] = float(0.4 * std::sin(2 * M_PI * 440 * t)) - 0.15f * noise;
        }
        core.process(inL.data(), inR.data(), o.l.data() + b * kBlock, o.r.data() + b * kBlock,
                     kBlock, request);
    }
    return o;
}

bool same(const Out& a, const Out& b)
{
    return a.l == b.l && a.r == b.r;
}

int fail(const char* m) { std::cerr << m << '\n'; return 1; }
}

int main()
{
    const auto tilted = baseConfig(4.0, 2.0);
    const auto asym = tilted.xtc;
    const auto sym = symDesign(asym);

    // SYM requested, asymmetric filters still active: nothing may change yet.
    auto pendingSym = tilted;
    pendingSym.xtc.symmetric_compare = true;
    if (!same(render(asym, tilted), render(asym, pendingSym)))
        return fail("SYM request must not centre balances before its filters are active");

    // SYM filters active: balances centred, identical to explicit 0 dB.
    const auto symActive = render(sym, tilted);
    if (!same(symActive, render(sym, baseConfig(0.0, 0.0))))
        return fail("active SYM filters must play with centred balances");
    if (!same(symActive, render(sym, tilted)))
        return fail("render must be deterministic");

    // The balances really act when the filters are not SYM.
    if (same(render(asym, tilted), render(asym, baseConfig(0.0, 0.0))))
        return fail("test signal must make the balances audible");

    std::cout << "SYM compare switches balances with its filter set\n";
    return 0;
}
