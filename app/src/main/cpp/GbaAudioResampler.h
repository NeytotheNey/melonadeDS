#ifndef GBAAUDIORESAMPLER_H
#define GBAAUDIORESAMPLER_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace MelonDSAndroid
{

/** Stereo resampler with mGBA's windowed sinc (interpolator.c, 8 frames each side); gives the same samples as mAudioResampler for less CPU time. */
class GbaAudioResampler
{
public:
    GbaAudioResampler();

    /** Takes [frameCount] stereo frames at [sourceRate] and appends to [output] the frames at [outputRate] they complete. */
    void process(const int16_t* frames, size_t frameCount, double sourceRate, double outputRate, std::vector<int16_t>& output);

private:
    // Source frames read on each side of an output frame
    static constexpr int WIDTH = 8;
    // Steps of the filter table between two source frames
    static constexpr int PHASES = 8192;

    // The filter by phase, then by whole frames, so one output frame reads two rows; the extra row is for a time right on a source frame
    std::vector<double> filterRows;
    // The source frames not yet used up, as doubles, after WIDTH - 1 silent frames for the reads before the first one
    std::vector<double> history;
    // Time of the next output frame, in source frames after the silent ones
    double timestamp = 0;
};

}

#endif //GBAAUDIORESAMPLER_H
