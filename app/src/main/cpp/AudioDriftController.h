#ifndef AUDIODRIFTCONTROLLER_H
#define AUDIODRIFTCONTROLLER_H

#include <cstdint>

/** Steers the SPU ring fill toward a target by nudging the output skew, from the output callback only (OboeCallback, the desktop's Audio). */
class AudioDriftController {
public:
    // 20 ms at the 48 kHz output rate; plain mode streams (large bursts) may use another (OboeCallback::setBurstFrames())
    static constexpr double TARGET_FILL_FRAMES = 960.0;
    // Time constant of the fill's low-pass filter, which keeps the per-frame saw-tooth of the fill from wobbling the pitch.
    static constexpr double FILL_FILTER_SECONDS = 0.5;
    // Adjustment at a fill error equal to the target; the loop is critically damped.
    static constexpr double PROPORTIONAL_GAIN = 0.01;
    // After this long at a constant error the integral term catches up with the proportional one.
    static constexpr double INTEGRAL_SECONDS = 20.0;
    // The adjustment stays within ±0.5% (about 9 cents)
    static constexpr double MAX_ADJUSTMENT = 0.005;

    void reset();
    void setTargetFill(double frames) { targetFill = frames; }
    // Below this part of the target the fill counts as starving: the skew stays at base and the integral holds.
    void setStarvingFraction(double fraction) { starvingFraction = fraction; }
    /** [fill] is the ring fill after this callback read [numFrames]; returns the new adjustment. */
    double update(int fill, int32_t numFrames, int32_t sampleRate);
    double getFilteredFill() const { return filteredFill; }

private:
    double targetFill = TARGET_FILL_FRAMES;
    double starvingFraction = 0.5;
    bool hasFill = false;
    double filteredFill = 0;
    double integral = 0;
    // The filter coefficient for callbacks of filterFrames frames at filterSampleRate
    int32_t filterFrames = 0;
    int32_t filterSampleRate = 0;
    double filterCoefficient = 0;
};

#endif //AUDIODRIFTCONTROLLER_H
