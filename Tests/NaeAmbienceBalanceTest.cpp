// Ambience balance is a NatAmbio VST3 extension applied to the extracted
// ambience pair only, before XTC. These checks pin its contract:
//   * 0 dB is bit-identical to the untouched upstream mix.
//   * A positive value attenuates only the LEFT ambience; the right output and
//     the main (front) component are untouched.
//   * A negative value mirrors that onto the right.
//   * The per-sample ramp path and the scalar config path agree.

#include "DSP/NatAmbio/NaeProcessor.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <vector>

namespace
{
constexpr int kBlockSize = 256;
constexpr int kBlocks = 12;
constexpr double kPi = 3.14159265358979323846;

struct Render
{
    std::vector<float> left;
    std::vector<float> right;
};

// Dominant mono (mid) source plus a weaker uncorrelated side component so the
// PCA main axis is mid and the ambience axis is side.
void makeInput(std::vector<float>& left, std::vector<float>& right)
{
    left.resize(static_cast<size_t>(kBlockSize * kBlocks));
    right.resize(static_cast<size_t>(kBlockSize * kBlocks));
    for (int i = 0; i < kBlockSize * kBlocks; ++i)
    {
        const double t = static_cast<double>(i);
        const double mid = 0.5 * std::sin(2.0 * kPi * 11.0 * t / kBlockSize);
        const double side = 0.1 * std::sin(2.0 * kPi * 29.0 * t / kBlockSize + 0.7);
        left[static_cast<size_t>(i)] = static_cast<float>(mid + side);
        right[static_cast<size_t>(i)] = static_cast<float>(mid - side);
    }
}

Render render(double gainAmbDb, double balanceDb, bool useRamps, double mainBalanceDb = 0.0)
{
    NaeProcessor processor(48000, kBlockSize);
    NaeStereoConfig config;
    config.steps_length = kBlockSize * 4;
    config.gain_main = 0.0;
    config.gain_amb = gainAmbDb;
    config.amb_balance_db = balanceDb;
    config.main_balance_db = mainBalanceDb;

    std::vector<float> inLeft, inRight;
    makeInput(inLeft, inRight);

    Render out;
    out.left.assign(inLeft.size(), 0.0f);
    out.right.assign(inRight.size(), 0.0f);

    std::vector<double> mainRamp(static_cast<size_t>(kBlockSize), 0.0);
    std::vector<double> ambRamp(static_cast<size_t>(kBlockSize), gainAmbDb);
    std::vector<double> balanceRamp(static_cast<size_t>(kBlockSize), balanceDb);

    for (int block = 0; block < kBlocks; ++block)
    {
        const size_t offset = static_cast<size_t>(block * kBlockSize);
        if (useRamps)
            processor.processWithGainRamps(inLeft.data() + offset, inRight.data() + offset,
                                           out.left.data() + offset, out.right.data() + offset,
                                           kBlockSize, config,
                                           mainRamp.data(), ambRamp.data(), balanceRamp.data());
        else
            processor.process(inLeft.data() + offset, inRight.data() + offset,
                              out.left.data() + offset, out.right.data() + offset,
                              kBlockSize, config);
    }
    return out;
}

bool identical(const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size()
        && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

double maxAbsDiff(const std::vector<float>& a, const std::vector<float>& b)
{
    double worst = 0.0;
    for (size_t i = 0; i < a.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(a[i]) - static_cast<double>(b[i])));
    return worst;
}

double rms(const std::vector<float>& a)
{
    double sum = 0.0;
    for (const float v : a)
        sum += static_cast<double>(v) * static_cast<double>(v);
    return std::sqrt(sum / static_cast<double>(std::max<size_t>(1, a.size())));
}

int fail(const char* message)
{
    std::cerr << message << '\n';
    return 1;
}
}

int main()
{
    const auto neutral = render(0.0, 0.0, false);
    const auto neutralDefault = [] {
        // Same as neutral but without touching amb_balance_db at all.
        NaeProcessor processor(48000, kBlockSize);
        NaeStereoConfig config;
        config.steps_length = kBlockSize * 4;
        config.gain_main = 0.0;
        config.gain_amb = 0.0;
        std::vector<float> inLeft, inRight;
        makeInput(inLeft, inRight);
        Render out;
        out.left.assign(inLeft.size(), 0.0f);
        out.right.assign(inRight.size(), 0.0f);
        for (int block = 0; block < kBlocks; ++block)
        {
            const size_t offset = static_cast<size_t>(block * kBlockSize);
            processor.process(inLeft.data() + offset, inRight.data() + offset,
                              out.left.data() + offset, out.right.data() + offset,
                              kBlockSize, config);
        }
        return out;
    }();
    if (!identical(neutral.left, neutralDefault.left) || !identical(neutral.right, neutralDefault.right))
        return fail("0 dB ambience balance must be bit-identical to the untouched mix");

    // Main-only render isolates the ambience contribution of the neutral mix.
    const auto mainOnly = render(-200.0, 0.0, false);
    std::vector<float> ambLeft(neutral.left.size()), ambRight(neutral.right.size());
    for (size_t i = 0; i < ambLeft.size(); ++i)
    {
        ambLeft[i] = neutral.left[i] - mainOnly.left[i];
        ambRight[i] = neutral.right[i] - mainOnly.right[i];
    }
    if (rms(ambLeft) < 1.0e-3 || rms(ambRight) < 1.0e-3)
        return fail("test signal must contain a measurable ambience component");

    constexpr double kBalanceDb = 6.0;
    const double attenuation = std::pow(10.0, -kBalanceDb / 20.0);
    const double tolerance = 1.0e-5;

    // Positive: only the left ambience is attenuated.
    const auto towardRight = render(0.0, kBalanceDb, false);
    if (!identical(towardRight.right, neutral.right))
        return fail("positive balance must leave the right channel untouched");
    {
        std::vector<float> expected(neutral.left.size());
        for (size_t i = 0; i < expected.size(); ++i)
            expected[i] = static_cast<float>(mainOnly.left[i] + attenuation * ambLeft[i]);
        if (maxAbsDiff(towardRight.left, expected) > tolerance)
            return fail("positive balance must attenuate only the left ambience");
    }

    // Negative: only the right ambience is attenuated.
    const auto towardLeft = render(0.0, -kBalanceDb, false);
    if (!identical(towardLeft.left, neutral.left))
        return fail("negative balance must leave the left channel untouched");
    {
        std::vector<float> expected(neutral.right.size());
        for (size_t i = 0; i < expected.size(); ++i)
            expected[i] = static_cast<float>(mainOnly.right[i] + attenuation * ambRight[i]);
        if (maxAbsDiff(towardLeft.right, expected) > tolerance)
            return fail("negative balance must attenuate only the right ambience");
    }

    // Per-sample ramp path agrees with the scalar config path.
    const auto ramped = render(0.0, kBalanceDb, true);
    if (maxAbsDiff(ramped.left, towardRight.left) > tolerance
        || maxAbsDiff(ramped.right, towardRight.right) > tolerance)
        return fail("ramped ambience balance must match the scalar path");

    // Balance composes with ambience gain.
    const auto gained = render(-3.0, kBalanceDb, false);
    const auto gainedNeutral = render(-3.0, 0.0, false);
    if (!identical(gained.right, gainedNeutral.right))
        return fail("balance must not disturb the right channel when ambience gain is applied");
    if (maxAbsDiff(gained.left, gainedNeutral.left) < 1.0e-4)
        return fail("balance must still act on the left ambience when ambience gain is applied");

    // Front balance: only the principal component's left channel is attenuated.
    {
        const auto frontTilted = render(-200.0, 0.0, false, kBalanceDb);   // main only
        if (!identical(frontTilted.right, mainOnly.right))
            return fail("front balance must leave the right channel untouched");
        std::vector<float> expected(mainOnly.left.size());
        for (size_t i = 0; i < expected.size(); ++i)
            expected[i] = static_cast<float>(attenuation * mainOnly.left[i]);
        if (maxAbsDiff(frontTilted.left, expected) > tolerance)
            return fail("front balance must attenuate only the left front component");

        // With ambience present and untouched, the ambience part is preserved.
        const auto both = render(0.0, 0.0, false, kBalanceDb);
        std::vector<float> expectedBoth(neutral.left.size());
        for (size_t i = 0; i < expectedBoth.size(); ++i)
            expectedBoth[i] = static_cast<float>(attenuation * mainOnly.left[i] + ambLeft[i]);
        if (maxAbsDiff(both.left, expectedBoth) > tolerance || !identical(both.right, neutral.right))
            return fail("front balance must not disturb the ambience component");
    }

    std::cout << "NAE front and ambience balance contracts verified\n";
    return 0;
}
