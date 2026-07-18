#include "DSP/Metering/OvrMeterState.h"

#include <cmath>
#include <cstdio>
#include <limits>

namespace
{
bool near(float actual, float expected, float epsilon = 0.05f) noexcept
{
    return std::abs(actual - expected) <= epsilon;
}

int fail(const char* message)
{
    std::fprintf(stderr, "%s\n", message);
    return 1;
}
}

int main()
{
    if (!near(OvrMeterState::meterNormForDb(-60.0f), 0.0f, 0.000001f))
        return fail("-60 dB should be the left edge of the OVR meter");

    if (!near(OvrMeterState::meterNormForDb(0.0f), 6.0f / 7.0f, 0.000001f))
        return fail("0 dB should sit inside the -60..+10 dB OVR meter range");

    if (!near(OvrMeterState::meterNormForDb(10.0f), 1.0f, 0.000001f))
        return fail("+10 dB should be the right edge of the OVR meter");

    OvrMeterState meter;

    auto snap = meter.update(0.5f, 1);
    if (!near(snap.peakDb, -6.02f))
        return fail("0.5 peak should read about -6 dBFS");

    snap = meter.update(0.0f, 1);
    if (!near(snap.peakDb, -6.02f))
        return fail("empty UI tick should hold the last peak instead of dropping to -90 dB");

    snap = meter.update(0.0f, 2);
    if (!near(snap.peakDb, -6.02f))
        return fail("single zero-peak block should not collapse the meter during UI interaction");

    for (int i = 0; i < OvrMeterState::holdTicks(); ++i)
        snap = meter.update(0.0f, static_cast<uint64_t>(3 + i));

    if (!near(snap.peakDb, OvrMeterState::silenceDb()))
        return fail("sustained zero-peak blocks should eventually release to silence");

    snap = meter.update(1.25f, 32);
    if (!snap.overLatched || snap.displayDb < 1.9f)
        return fail("over-threshold peak should latch the OVR display");

    if (!near(snap.markerNorm, OvrMeterState::meterNormForDb(snap.displayDb), 0.000001f)
        || snap.markerNorm >= 1.0f)
        return fail("latched OVR marker should sit at the measured over value, not the meter end stop");

    snap = meter.update(16.0f, 33);
    if (!near(snap.displayDb, OvrMeterState::displayMaxDb()))
        return fail("OVR display should clamp to the +10 dB meter ceiling");

    if (!near(snap.markerNorm, 1.0f, 0.000001f))
        return fail("+10 dB OVR should place the marker at the meter end stop");

    snap = meter.update(0.5f, 34);
    if (!snap.overLatched || snap.displayDb < 1.9f)
        return fail("latched OVR display should hold the highest over value");

    if (!near(snap.markerNorm, 1.0f, 0.000001f))
        return fail("latched OVR marker should hold the highest measured over value");

    meter.clearOverLatch();
    snap = meter.update(0.5f, 35);
    if (snap.overLatched || !near(snap.displayDb, -6.02f))
        return fail("clearing OVR should restore the current peak display");

    snap = meter.update(std::numeric_limits<float>::infinity(), 35);
    if (!near(snap.peakDb, -6.02f))
        return fail("invalid no-telemetry tick should not collapse the meter");

    std::puts("OVR meter state test passed");
    return 0;
}
