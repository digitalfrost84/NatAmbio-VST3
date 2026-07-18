#include "DSP/Metering/LiveStereoMeter.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace
{
using natambio::metering::LiveStereoMeter;
using natambio::metering::LiveStereoSnapshot;

int fail(const char* message)
{
    std::cerr << message << '\n';
    return 1;
}

bool finiteAndBounded(const LiveStereoSnapshot& value)
{
    const auto amplitudeOk = [] (float sample) {
        return std::isfinite(sample) && sample >= 0.0f
            && sample <= LiveStereoMeter::maximumDisplayGain();
    };
    return amplitudeOk(value.rmsLeft) && amplitudeOk(value.rmsRight)
        && amplitudeOk(value.peakLeft) && amplitudeOk(value.peakRight)
        && std::isfinite(value.correlation)
        && value.correlation >= -1.0f && value.correlation <= 1.0f;
}

LiveStereoSnapshot renderConstant(float leftValue, float rightValue, int blockSize)
{
    LiveStereoMeter meter;
    meter.prepare(48000.0);
    std::vector<float> left(static_cast<size_t>(blockSize), leftValue);
    std::vector<float> right(static_cast<size_t>(blockSize), rightValue);
    LiveStereoSnapshot snapshot;
    int remaining = 48000;
    while (remaining > 0)
    {
        const int count = std::min(blockSize, remaining);
        snapshot = meter.process(left.data(), right.data(), count);
        remaining -= count;
    }
    return snapshot;
}
}

int main()
{
    LiveStereoMeter meter;
    meter.prepare(48000.0);

    std::array<float, 32> silence {};
    auto value = meter.process(silence.data(), silence.data(), static_cast<int>(silence.size()));
    if (! finiteAndBounded(value) || value.signalPresent || value.correlation != 0.0f)
        return fail("silence snapshot is invalid");

    const auto mono = renderConstant(0.25f, 0.25f, 257);
    if (! finiteAndBounded(mono) || ! mono.signalPresent || mono.correlation < 0.999f)
        return fail("equal mono must approach +1 correlation");

    const auto inverted = renderConstant(0.25f, -0.25f, 31);
    if (! finiteAndBounded(inverted) || inverted.correlation > -0.999f)
        return fail("inverted mono must approach -1 correlation");

    const auto leftOnly = renderConstant(0.25f, 0.0f, 7);
    if (! finiteAndBounded(leftOnly) || leftOnly.rmsLeft <= 0.0f
        || leftOnly.rmsRight != 0.0f || leftOnly.correlation != 0.0f)
        return fail("left-only telemetry is incorrect");

    const auto block1 = renderConstant(0.2f, -0.1f, 1);
    const auto block257 = renderConstant(0.2f, -0.1f, 257);
    if (std::abs(block1.rmsLeft - block257.rmsLeft) > 1.0e-6f
        || std::abs(block1.rmsRight - block257.rmsRight) > 1.0e-6f
        || std::abs(block1.correlation - block257.correlation) > 1.0e-6f)
        return fail("meter result depends on callback partitioning");

    std::array<float, 8> hostileLeft {
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::max(),
        -std::numeric_limits<float>::max(), 0.0f, 1.0e-30f, -1.0e-30f
    };
    std::array<float, 8> hostileRight { 0.0f, 1.0f, -1.0f, 2.0f, -2.0f, 0.0f, 0.0f, 0.0f };
    value = meter.process(hostileLeft.data(), hostileRight.data(), static_cast<int>(hostileLeft.size()));
    if (! finiteAndBounded(value) || ! value.telemetryClipped || ! value.sanitizedNonFinite)
        return fail("hostile values were not sanitized and bounded");

    std::cout << "PASS: live stereo metering is finite, bounded, and block invariant\n";
    return 0;
}
