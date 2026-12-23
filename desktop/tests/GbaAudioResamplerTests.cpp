// The GBA sound resampler (GbaAudioResampler) against mGBA's own steps (audio-resampler.c, interpolator.c), written out the slow way
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <numbers>
#include <vector>

#include "GbaAudioResampler.h"
#include "Test.h"

using namespace MelonDSAndroid;

namespace Tests
{

static constexpr int WIDTH = 8;
static constexpr int RESOLUTION = 8192;

// mGBA's filter table lookup, with its cut to a whole step
static double Weight(double x)
{
    x = std::fabs(x);
    if (x >= WIDTH)
        return 0.0;
    double t = (double) (size_t) (x * RESOLUTION) * (std::numbers::pi / RESOLUTION);
    double y = t / WIDTH;
    double window = 0.21557895 + 0.41663158 * std::cos(y) + 0.27723158 * std::cos(y * 2) + 0.083578947 * std::cos(y * 3) + 0.006947368 * std::cos(y * 4);
    return window * (t == 0 ? 1.0 : std::sin(t) / t);
}

struct Reference
{
    std::vector<int16_t> source;
    double timestamp = 0;

    void process(const std::vector<int16_t>& frames, double sourceRate, double outputRate, std::vector<int16_t>& output)
    {
        source.insert(source.end(), frames.begin(), frames.end());
        while (timestamp + WIDTH < (double) (source.size() / 2))
        {
            int frame = (int) timestamp;
            for (int channel = 0; channel < 2; channel++)
            {
                double sum = 0;
                for (int i = 1 - WIDTH; i <= WIDTH; i++)
                    sum += frame + i < 0 ? 0.0 : source[(frame + i) * 2 + channel] * Weight(i - (timestamp - frame));
                output.push_back((int16_t) std::fmin(std::fmax(sum, INT16_MIN), INT16_MAX));
            }
            timestamp += sourceRate / outputRate;
        }
        if (timestamp > WIDTH)
        {
            size_t used = std::min((size_t) (timestamp - WIDTH), source.size() / 2);
            source.erase(source.begin(), source.begin() + (ptrdiff_t) (used * 2));
            timestamp -= (double) used;
        }
    }
};

// Loud noise with full-scale jumps, different on each channel, so clipping and swapped channels show
static std::vector<int16_t> Noise(size_t frames, uint32_t& seed)
{
    std::vector<int16_t> samples(frames * 2);
    for (int16_t& sample : samples)
    {
        seed = seed * 1664525 + 1013904223;
        sample = (int16_t) (seed >> 16);
    }
    return samples;
}

// The largest difference over 40 game frames whose sound rate changes; the compiler may round the reference's sum differently, so 1 is allowed
static int LargestDifference(const std::vector<double>& sourceRates, double outputRate)
{
    GbaAudioResampler resampler;
    Reference reference;
    std::vector<int16_t> actual;
    std::vector<int16_t> expected;
    uint32_t seed = 1;
    for (int i = 0; i < 40; i++)
    {
        double sourceRate = sourceRates[i % sourceRates.size()];
        std::vector<int16_t> frames = Noise((size_t) (sourceRate / 59.7275), seed);
        resampler.process(frames.data(), frames.size() / 2, sourceRate, outputRate, actual);
        reference.process(frames, sourceRate, outputRate, expected);
    }
    if (actual.size() != expected.size() || actual.empty())
        return INT32_MAX;
    int largest = 0;
    for (size_t i = 0; i < actual.size(); i++)
        largest = std::max(largest, std::abs(actual[i] - expected[i]));
    return largest;
}

TEST(GbaAudioResampler, matchesMgbaAtEachRate)
{
    for (double rate : { 32768.0, 65536.0, 131072.0, 262144.0 })
        CHECK(LargestDifference({ rate }, 48000 / 1.0013) <= 1);
}

TEST(GbaAudioResampler, matchesMgbaWhenTheRateChanges)
{
    CHECK(LargestDifference({ 32768.0, 65536.0, 262144.0 }, 48000 / 0.9971) <= 1);
}

// 8x fast-forward with its sound on: a step of 44 source frames, so the last one passes the end of the source
TEST(GbaAudioResampler, matchesMgbaInFastForward)
{
    CHECK(LargestDifference({ 262144.0 }, 48000.0 / 8) <= 1);
}

// Every output time falls on a source frame or right between two, where the table position needs no cut
TEST(GbaAudioResampler, matchesMgbaOnWholeSteps)
{
    CHECK(LargestDifference({ 48000.0 }, 48000) <= 1);
    CHECK(LargestDifference({ 24000.0 }, 48000) <= 1);
}

TEST(GbaAudioResampler, noFramesGiveNoOutput)
{
    GbaAudioResampler resampler;
    std::vector<int16_t> output;
    resampler.process(nullptr, 0, 32768, 48000, output);
    CHECK_EQ(0, (int) output.size());
}

}
