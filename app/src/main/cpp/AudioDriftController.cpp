#include "AudioDriftController.h"

#include <algorithm>
#include <cmath>

void AudioDriftController::reset()
{
    hasFill = false;
    filteredFill = 0;
    integral = 0;
}

double AudioDriftController::update(int fill, int32_t numFrames, int32_t sampleRate)
{
    if (numFrames <= 0 || sampleRate <= 0)
        return std::clamp(integral, -MAX_ADJUSTMENT, MAX_ADJUSTMENT);

    // The filter works on elapsed time rather than on the callback count, so it doesn't depend on the burst size
    if (numFrames != filterFrames || sampleRate != filterSampleRate)
    {
        filterFrames = numFrames;
        filterSampleRate = sampleRate;
        filterCoefficient = 1.0 - std::exp(-(double) numFrames / (FILL_FILTER_SECONDS * sampleRate));
    }

    if (hasFill)
    {
        filteredFill += filterCoefficient * (fill - filteredFill);
    }
    else
    {
        filteredFill = fill;
        hasFill = true;
    }

    // The filter lags, so a ring that's running dry could still look too full: recover from where the fill really is
    bool isStarving = fill < targetFill * starvingFraction;
    if (isStarving)
        filteredFill = std::min(filteredFill, (double) fill);

    double error = (filteredFill - targetFill) / targetFill;
    double proportional = PROPORTIONAL_GAIN * error;
    double integralStep = PROPORTIONAL_GAIN / INTEGRAL_SECONDS * error * numFrames / sampleRate;

    // Anti-windup: at a limit the integral only moves back to the middle, and it holds while starving (a stall, not a rate error).
    double unclamped = proportional + integral + integralStep;
    if (!isStarving && (unclamped < MAX_ADJUSTMENT || integralStep < 0) && (unclamped > -MAX_ADJUSTMENT || integralStep > 0))
        integral = std::clamp(integral + integralStep, -MAX_ADJUSTMENT, MAX_ADJUSTMENT);

    double adjustment = std::clamp(proportional + integral, -MAX_ADJUSTMENT, MAX_ADJUSTMENT);
    // A starving ring must never be drained faster
    if (isStarving)
        adjustment = std::min(adjustment, 0.0);
    return adjustment;
}
