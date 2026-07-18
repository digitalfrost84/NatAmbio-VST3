#include "DSP/Metering/LiveStereoSpectrum.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace
{
constexpr double pi = 3.1415926535897932384626433832795;

int strongestBand(const std::array<float, natambio::metering::LiveStereoSpectrum::bandCount>& bands)
{
    return static_cast<int>(std::distance(bands.begin(),
        std::max_element(bands.begin(), bands.end())));
}

bool valid(const std::array<float, natambio::metering::LiveStereoSpectrum::bandCount>& bands)
{
    return std::all_of(bands.begin(), bands.end(), [] (float value) {
        return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
    });
}
}

int main()
{
    constexpr double sampleRate = 48000.0;
    natambio::metering::LiveStereoSpectrum meter;
    meter.prepare(sampleRate);

    std::vector<float> left(16384);
    std::vector<float> right(left.size());
    for (size_t i = 0; i < left.size(); ++i)
    {
        const float mid = 0.25f * static_cast<float>(
            std::sin(2.0 * pi * 125.0 * i / sampleRate));
        const float side = 0.25f * static_cast<float>(
            std::sin(2.0 * pi * 4000.0 * i / sampleRate));
        left[i] = mid + side;
        right[i] = mid - side;
    }

    const int pattern[] { 1, 17, 64, 255, 511, 7, 1024, 31 };
    size_t offset = 0;
    int patternIndex = 0;
    while (offset < left.size())
    {
        const int count = std::min<int>(pattern[patternIndex++ % std::size(pattern)],
                                        static_cast<int>(left.size() - offset));
        meter.process(left.data() + offset, right.data() + offset, count);
        offset += static_cast<size_t>(count);
    }

    const auto spectrum = meter.currentSnapshot();
    const int midBand = strongestBand(spectrum.mid);
    const int sideBand = strongestBand(spectrum.side);
    if (spectrum.generation == 0 || !valid(spectrum.mid) || !valid(spectrum.side)
        || midBand >= sideBand - 7
        || spectrum.mid[static_cast<size_t>(midBand)] < 0.45f
        || spectrum.side[static_cast<size_t>(sideBand)] < 0.45f)
    {
        std::cerr << "tone separation failed: mid=" << midBand
                  << " side=" << sideBand << '\n';
        return 1;
    }

    std::array<float, 4096> hostileLeft {};
    std::array<float, 4096> hostileRight {};
    for (size_t i = 0; i < hostileLeft.size(); ++i)
    {
        hostileLeft[i] = i % 3 == 0 ? std::numeric_limits<float>::quiet_NaN()
                       : i % 3 == 1 ? std::numeric_limits<float>::infinity() : 1.0e30f;
        hostileRight[i] = -hostileLeft[i];
    }
    const auto hostile = meter.process(hostileLeft.data(), hostileRight.data(),
                                       static_cast<int>(hostileLeft.size()));
    if (!valid(hostile.mid) || !valid(hostile.side))
    {
        std::cerr << "hostile input escaped spectrum bounds\n";
        return 1;
    }

    meter.reset();
    const auto reset = meter.currentSnapshot();
    if (reset.generation != 0
        || strongestBand(reset.mid) != 0 || strongestBand(reset.side) != 0
        || reset.mid[0] != 0.0f || reset.side[0] != 0.0f)
    {
        std::cerr << "reset did not clear spectrum state\n";
        return 1;
    }

    std::cout << "Live stereo spectrum tests passed\n";
    return 0;
}
