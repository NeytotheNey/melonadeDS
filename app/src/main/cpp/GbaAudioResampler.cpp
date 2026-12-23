#include "GbaAudioResampler.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace MelonDSAndroid
{

// Left and right, so both channels take one multiply-add per filter step
typedef double StereoFrame __attribute__((vector_size(16)));

// mGBA's filter (interpolator.c): a sinc under a flat-top window
static double windowedSinc(double width, double t)
{
    double sinc = t == 0 ? 1.0 : std::sin(t) / t;
    double y = t / width;
    double window = 0.21557895 + 0.41663158 * std::cos(y) + 0.27723158 * std::cos(y * 2) + 0.083578947 * std::cos(y * 3) + 0.006947368 * std::cos(y * 4);
    return window * sinc;
}

GbaAudioResampler::GbaAudioResampler() :
    filterRows((PHASES + 1) * WIDTH),
    history((WIDTH - 1) * 2)
{
    double step = std::numbers::pi / PHASES;
    for (int phase = 0; phase <= PHASES; phase++)
    {
        for (int i = 0; i < WIDTH; i++)
        {
            int position = i * PHASES + phase;
            // The filter ends at WIDTH, which only the extra row reaches
            filterRows[phase * WIDTH + i] = position < WIDTH * PHASES ? windowedSinc(WIDTH, position * step) : 0.0;
        }
    }
}

static int16_t toSample(double value)
{
    return (int16_t) std::clamp(value, (double) INT16_MIN, (double) INT16_MAX);
}

void GbaAudioResampler::process(const int16_t* frames, size_t frameCount, double sourceRate, double outputRate, std::vector<int16_t>& output)
{
    history.insert(history.end(), frames, frames + frameCount * 2);
    size_t available = history.size() / 2 - (WIDTH - 1);
    double timestep = sourceRate / outputRate;

    while (timestamp + WIDTH < (double) available)
    {
        size_t frame = (size_t) timestamp;
        double phase = (timestamp - (double) frame) * PHASES;
        // The table position is cut to a whole step by its distance from the output frame: down before it, up after it
        const double* before = &filterRows[(size_t) phase * WIDTH];
        const double* after = &filterRows[(PHASES - (size_t) std::ceil(phase)) * WIDTH];
        // The first of the 2 * WIDTH source frames, which the silent frames put at [frame]
        const double* source = &history[frame * 2];

        // One frame at a time in mGBA's order, so the rounding is the same too
        StereoFrame sum = {};
        for (int i = 0; i < WIDTH; i++, source += 2)
            sum += StereoFrame { source[0], source[1] } * before[WIDTH - 1 - i];
        for (int i = 0; i < WIDTH; i++, source += 2)
            sum += StereoFrame { source[0], source[1] } * after[i];

        output.push_back(toSample(sum[0]));
        output.push_back(toSample(sum[1]));
        timestamp += timestep;
    }

    // Leaves the time at WIDTH or more as mGBA does, since its size decides how the next times round
    if (timestamp > WIDTH)
    {
        // The last step can pass the end of the source, by a lot at the highest rate in fast-forward
        size_t used = std::min((size_t) (timestamp - WIDTH), available);
        history.erase(history.begin(), history.begin() + (ptrdiff_t) (used * 2));
        timestamp -= (double) used;
    }
}

}
