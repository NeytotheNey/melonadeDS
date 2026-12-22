// The core's AdaptiveSharedWhy (GPU3D_Adaptive.h), the skip guards both GPU renderers share, against the term-by-term checks they replaced
#include <cstdint>

#include "GPU3D_Adaptive.h"
#include "Test.h"

namespace Tests
{

using melonDS::AdaptiveSharedWhy;

static constexpr uint32_t CAPTURE_ON = 1u << 31;
// DISPCAPCNT source bits 29-30: 0 is A, 1 is B alone, 2 and 3 blend A and B
static constexpr uint32_t CAPTURE_COUNTS[] = {0, CAPTURE_ON, CAPTURE_ON | (1u << 29), CAPTURE_ON | (2u << 29), CAPTURE_ON | (3u << 29),
    3u << 29};
static constexpr int64_t AGES_NS[] = {0, 499'999'999, 500'000'000, 2'000'000'000};

// the masks as int, which the test harness shows
static int Bit(int why)
{
    return 1 << why;
}

static int Why(int vcount, bool redraw, bool keep, bool captured, uint32_t captureCnt, bool halfCamIdle, int64_t renderAgeNs)
{
    return (int)AdaptiveSharedWhy(vcount, redraw, keep, captured, captureCnt, halfCamIdle, renderAgeNs);
}

TEST(AdaptiveSharedWhy, aLine215RenderWithNoGuardCanBeLeftOut)
{
    CHECK_EQ(0, Why(215, false, false, false, 0, true, 0));
}

TEST(AdaptiveSharedWhy, eachGuardSetsOnlyItsOwnBit)
{
    CHECK_EQ(Bit(melonDS::AdaptiveWhy_Line), Why(214, false, false, false, 0, true, 0));
    CHECK_EQ(Bit(melonDS::AdaptiveWhy_Line), Why(215, true, false, false, 0, true, 0));
    CHECK_EQ(Bit(melonDS::AdaptiveWhy_Keep), Why(215, false, true, false, 0, true, 0));
    CHECK_EQ(Bit(melonDS::AdaptiveWhy_Captured), Why(215, false, false, true, 0, true, 0));
    CHECK_EQ(Bit(melonDS::AdaptiveWhy_CaptureArmed), Why(215, false, false, false, CAPTURE_ON, true, 0));
    CHECK_EQ(Bit(melonDS::AdaptiveWhy_HalfCam), Why(215, false, false, false, 0, false, 0));
    CHECK_EQ(Bit(melonDS::AdaptiveWhy_Old), Why(215, false, false, false, 0, true, 500'000'000));
}

TEST(AdaptiveSharedWhy, aCaptureOfSourceBAloneOrOffDoesNotGuard)
{
    CHECK_EQ(0, Why(215, false, false, false, CAPTURE_ON | (1u << 29), true, 0));
    CHECK_EQ(0, Why(215, false, false, false, 3u << 29, true, 0));
}

// Every combination: the mask is 0 exactly when ComputeRenderer::CanSkipForPace's old chain (without ForceRender) allowed the skip, and
// each bit is the old AdaptiveSkipWhy and GLRenderer::AdaptiveSkipGuards term
TEST(AdaptiveSharedWhy, matchesTheOldChecksForEveryCombination)
{
    int cases = 0;
    for (int vcount : {214, 215, 216})
    for (bool redraw : {false, true})
    for (bool keep : {false, true})
    for (bool captured : {false, true})
    for (uint32_t captureCnt : CAPTURE_COUNTS)
    for (bool halfCamIdle : {false, true})
    for (int64_t ageNs : AGES_NS)
    {
        bool captureArmed = (captureCnt & (1u << 31)) && ((captureCnt >> 29) & 0x3) != 1;
        bool oldCanSkip = vcount == 215 && !redraw && !keep && !captured && !captureArmed && halfCamIdle && ageNs < 500'000'000;
        int oldWhy = ((vcount != 215 || redraw) ? Bit(melonDS::AdaptiveWhy_Line) : 0) | (keep ? Bit(melonDS::AdaptiveWhy_Keep) : 0)
            | (captured ? Bit(melonDS::AdaptiveWhy_Captured) : 0) | (captureArmed ? Bit(melonDS::AdaptiveWhy_CaptureArmed) : 0)
            | (!halfCamIdle ? Bit(melonDS::AdaptiveWhy_HalfCam) : 0) | (ageNs >= 500'000'000 ? Bit(melonDS::AdaptiveWhy_Old) : 0);

        int mask = Why(vcount, redraw, keep, captured, captureCnt, halfCamIdle, ageNs);
        CHECK_EQ(oldWhy, mask);
        CHECK_EQ(oldCanSkip, mask == 0);
        cases++;
    }
    CHECK_EQ(3 * 2 * 2 * 2 * 6 * 2 * 4, cases);
}

}
