#include "DSP/Metering/PeakLatch.h"

#include <cmath>
#include <cstdio>
#include <limits>

namespace
{
bool near(float actual, float expected) noexcept
{
    return std::abs(actual - expected) < 0.000001f;
}

int fail(const char* message)
{
    std::fprintf(stderr, "%s\n", message);
    return 1;
}
}

int main()
{
    RealtimePeakLatch latch;

    if (!near(latch.consume(), 0.0f))
        return fail("new latch should consume as silence");

    latch.registerPeak(0.25f);
    latch.registerPeak(1.25f);
    latch.registerPeak(0.10f);

    if (!near(latch.consume(), 1.25f))
        return fail("quiet block overwrote the registered peak");

    if (!near(latch.consume(), 0.0f))
        return fail("consume should reset the latch");

    latch.registerPeak(std::numeric_limits<float>::quiet_NaN());
    latch.registerPeak(std::numeric_limits<float>::infinity());
    latch.registerPeak(-1.0f);

    if (!near(latch.consume(), 0.0f))
        return fail("invalid peaks should not be registered");

    latch.registerPeak(std::numeric_limits<float>::max());

    if (!near(latch.consume(), RealtimePeakLatch::maximumMeterPeak()))
        return fail("absurd finite peaks should be clamped to the meter ceiling");

    latch.registerPeak(0.50f);
    latch.reset();

    if (!near(latch.consume(), 0.0f))
        return fail("reset should clear the latch");

    std::puts("Peak latch test passed");
    return 0;
}
