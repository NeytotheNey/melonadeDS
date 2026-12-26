// One-screen frames (a GBA game's 240x160): ScreensDrawingTest.kt's one-screen cases on Presenter::Place, which places them here, then its fits
#include "Test.h"
#include "Presenter.h"
#include "render/FrameTextureLayout.h"

using namespace Frontend;

namespace
{

FrameView GbaFrame()
{
    FrameView frame;
    frame.TopWidth = 240;
    frame.OneScreenHeight = 160;
    return frame;
}

}

#define CHECK_RECT(x, y, w, h, rect) \
    do \
    { \
        const Rect rect_ = (rect); \
        CHECK_NEAR(x, rect_.X, 0.01f); \
        CHECK_NEAR(y, rect_.Y, 0.01f); \
        CHECK_NEAR(w, rect_.W, 0.01f); \
        CHECK_NEAR(h, rect_.H, 0.01f); \
    } while (0)

// the top screen's rect in a window at each fit, and no bottom screen
#define CHECK_PLACE(x, y, w, h, windowW, windowH, fit) \
    do \
    { \
        const ScreenRects rects_ = Presenter::Place(GbaFrame(), windowW, windowH, Layout::TopOnly, fit); \
        CHECK_RECT(x, y, w, h, rects_.Top); \
        CHECK_EQ(0.f, rects_.Bottom.W); \
    } while (0)

TEST(OneScreen, aOneScreenFrameFillsA3By2TopScreenWithAllOfItsTexture)
{
    CHECK_PLACE(0.f, 0.f, 480.f, 320.f, 480, 320, Fit::Aspect);

    FrameTextureLayout layout(0, 160);
    CHECK_EQ(0.f, layout.TopScreenV(0.f));
    CHECK_EQ(1.f, layout.TopScreenV(160.f));
}

TEST(OneScreen, aOneScreenFrameKeeps3By2InA4By3TopScreen)
{
    // 640 wide makes 426.7 rows, centered in the 480
    CHECK_PLACE(0.f, 26.67f, 640.f, 426.67f, 640, 480, Fit::Aspect);
}

TEST(OneScreen, aOneScreenFrameIsNotShownWithoutATopScreen)
{
    CHECK_EQ(0.f, Presenter::Place(GbaFrame(), 640, 480, Layout::BottomOnly).Top.W);
}

TEST(OneScreen, aWideWindowHasBarsAtTheSides)
{
    CHECK_PLACE(200.f, 0.f, 600.f, 400.f, 1000, 400, Fit::Aspect);
    CHECK_PLACE(260.f, 40.f, 480.f, 320.f, 1000, 400, Fit::Integer);
    CHECK_PLACE(0.f, 0.f, 1000.f, 400.f, 1000, 400, Fit::Stretch);
}

TEST(OneScreen, aTallWindowHasBarsAboveAndBelow)
{
    CHECK_PLACE(0.f, 366.67f, 400.f, 266.67f, 400, 1000, Fit::Aspect);
    CHECK_PLACE(80.f, 420.f, 240.f, 160.f, 400, 1000, Fit::Integer);
    CHECK_PLACE(0.f, 0.f, 400.f, 1000.f, 400, 1000, Fit::Stretch);
}

TEST(OneScreen, aWindowSmallerThanTheFrameShrinksIt)
{
    CHECK_PLACE(0.f, 5.f, 120.f, 80.f, 120, 90, Fit::Aspect);
    // no whole step fits, so it's the aspect fit
    CHECK_PLACE(0.f, 5.f, 120.f, 80.f, 120, 90, Fit::Integer);
    CHECK_PLACE(0.f, 0.f, 120.f, 90.f, 120, 90, Fit::Stretch);
}

TEST(OneScreen, theFramesRowsAreThePicturesWithNoGapOrSecondScreen)
{
    FrameView frame = GbaFrame();
    CHECK_EQ(160, frame.TopScreenHeight());
    CHECK_EQ(160, frame.FrameHeight());

    FrameTextureLayout layout(0, 160);
    CHECK_EQ(160.f, layout.FrameRows);
    CHECK_EQ(0.25f, layout.TopScreenV(40.f));
    CHECK_EQ(1.f, layout.BottomScreenV(0.f));
}

TEST(OneScreen, aDsFramesRowsStayAsTheyWere)
{
    FrameView frame;
    CHECK_EQ(192, frame.TopScreenHeight());
    CHECK_EQ(386, frame.FrameHeight());

    FrameTextureLayout layout(0);
    CHECK_EQ(386.f, layout.FrameRows);
    CHECK_NEAR(192.f / 386.f, layout.TopScreenV(192.f), 0.00001f);
    CHECK_NEAR(194.f / 386.f, layout.BottomScreenV(0.f), 0.00001f);
    CHECK_EQ(1.f, layout.BottomScreenV(192.f));
}
