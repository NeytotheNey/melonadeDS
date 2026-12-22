// The shared AudioDriftController (app/src/main/cpp): the values the app's copy (OboeCallback) and the desktop's copy (Audio) gave
// before they became one class, for the app's starving fraction (half the target) and the desktop's (a quarter)
#include <algorithm>
#include <cmath>

#include "AudioDriftController.h"
#include "Test.h"

namespace Tests
{

namespace
{

struct DriftStep
{
    double Adjustment;
    double FilteredFill;
};

// The scenario's ten checkpoints: no frames, the first fill, over the target, 400 (starving only at half), dry, a new callback size,
// wound up at the limit, two drops after it, then a reset at 44.1 kHz
void RunScenario(AudioDriftController& drift, DriftStep* out)
{
    int n = 0;
    auto note = [&](double adjustment) { out[n++] = {adjustment, drift.getFilteredFill()}; };
    note(drift.update(1000, 0, 48000));
    note(drift.update(1200, 192, 48000));
    double adjustment = 0;
    for (int i = 0; i < 50; i++)
        adjustment = drift.update(1200, 192, 48000);
    note(adjustment);
    note(drift.update(400, 192, 48000));
    for (int i = 0; i < 10; i++)
        adjustment = drift.update(200, 192, 48000);
    note(adjustment);
    note(drift.update(900, 512, 48000));
    for (int i = 0; i < 3000; i++)
        adjustment = drift.update(2000, 256, 48000);
    note(adjustment);
    note(drift.update(500, 256, 48000));
    note(drift.update(100, 256, 48000));
    drift.reset();
    note(drift.update(700, 256, 44100));
}

// The old classes' values, printed with %.17g (perf_logs/2026-12-21-audit-step10/shared-small/drift-pin); the app's copy gave the half ones
constexpr DriftStep HALF[10] = {
    {0, 0},
    {0.0025005000000000001, 1200},
    {0.0025255, 1200},
    {-0.0050000000000000001, 400},
    {-0.0050000000000000001, 200},
    {-0.0050000000000000001, 214.77517114993785},
    {0.0050000000000000001, 1999.9999999999759},
    {0.0050000000000000001, 1984.0850307332655},
    {-0.0050000000000000001, 100},
    {-0.0027091194255479964, 700},
};
constexpr DriftStep QUARTER[10] = {
    {0, 0},
    {0.0025005000000000001, 1200},
    {0.0025255, 1200},
    {0.0024595860101669, 1193.6255318696485},
    {-0.0050000000000000001, 200},
    {-0.0050000000000000001, 214.77517114993785},
    {0.0050000000000000001, 1999.9999999999759},
    {0.0050000000000000001, 1984.0850307332655},
    {-0.0050000000000000001, 100},
    {-0.0027091194255479964, 700},
};

// Near enough for another libm's exp (MinGW's), far tighter than any change to the control would be
bool Near(double expected, double actual)
{
    return std::fabs(expected - actual) <= 1e-12 * std::max(1.0, std::fabs(expected));
}

}

TEST(AudioDriftController, halfStarvingFractionKeepsTheOldValues)
{
    AudioDriftController drift;
    drift.setTargetFill(AudioDriftController::TARGET_FILL_FRAMES);
    drift.setStarvingFraction(0.5);
    DriftStep steps[10];
    RunScenario(drift, steps);
    for (int i = 0; i < 10; i++)
    {
        CHECK(Near(HALF[i].Adjustment, steps[i].Adjustment));
        CHECK(Near(HALF[i].FilteredFill, steps[i].FilteredFill));
    }
}

TEST(AudioDriftController, quarterStarvingFractionKeepsTheOldValues)
{
    AudioDriftController drift;
    drift.setTargetFill(960);
    drift.setStarvingFraction(0.25);
    DriftStep steps[10];
    RunScenario(drift, steps);
    for (int i = 0; i < 10; i++)
    {
        CHECK(Near(QUARTER[i].Adjustment, steps[i].Adjustment));
        CHECK(Near(QUARTER[i].FilteredFill, steps[i].FilteredFill));
    }
}

TEST(AudioDriftController, startsAtTheAppTargetAndHalfFraction)
{
    // No setter called: the defaults are the app's target and fraction, so 400 of 960 is starving
    AudioDriftController drift;
    DriftStep steps[10];
    RunScenario(drift, steps);
    for (int i = 0; i < 10; i++)
        CHECK(Near(HALF[i].Adjustment, steps[i].Adjustment));
}

}
