// EXPAND's pure logic: the view a window's shape gives, the margins for a zoom, and the camera and the placement on a 240x160 screen
#include "GbaWideView.h"
#include "Presenter.h"
#include "Test.h"
#include "camera/GbaExpand.h"
#include "render/FrameTextureLayout.h"

using namespace Frontend;

namespace
{

constexpr float FRAME_SECONDS = 1.f / 60.f;

GbaExpandView View(int showWidth, int showHeight)
{
    return {showWidth, showHeight};
}

WideCamera CameraFor(const GbaExpandView& view)
{
    WideCamera camera;
    camera.Screen = GBA_CAMERA_SCREEN;
    camera.ShowHeight = view.ShowHeight;
    return camera;
}

// a frame of [view] as the core draws it for [zoom]
WideCameraFrame FrameFor(const GbaExpandView& view, float zoom, int scene)
{
    WideCameraFrame frame {view.ShowWidth, 240 + 2 * view.GetSideMargin(zoom), 192, false};
    frame.FrameMargin = view.GetRowMargin(zoom);
    frame.GameScene = scene;
    frame.MaxWidth = view.GetMaxWidth();
    return frame;
}

std::optional<WideWindow> Play(WideCamera& camera, const WideCameraFrame& frame, float seconds, WideCameraInput input = {})
{
    std::optional<WideWindow> window;
    for (int i = 0; i < (int)(seconds / FRAME_SECONDS); i++)
        window = camera.Update(frame, input, {}, FRAME_SECONDS);
    return window;
}

FrameView ExpandedFrame(int sideMargin, int rowMargin)
{
    FrameView frame;
    frame.TopWidth = 240 + 2 * sideMargin;
    frame.TopMargin = rowMargin;
    frame.OneScreenHeight = 160;
    return frame;
}

}

#define CHECK_VIEW(showWidth, showHeight, boxWidth, boxHeight) \
    do \
    { \
        const GbaExpandView view_ = GbaExpandView::ForBox(boxWidth, boxHeight); \
        CHECK_EQ(showWidth, view_.ShowWidth); \
        CHECK_EQ(showHeight, view_.ShowHeight); \
    } while (0)

TEST(GbaExpand, aWiderBoxAddsColumnsAndATallerOneRows)
{
    CHECK_VIEW(240, 160, 960, 640);
    CHECK_VIEW(284, 160, 1920, 1080);
    CHECK_VIEW(344, 160, 3440, 1600);
    CHECK_VIEW(568, 160, 1136, 320);
    CHECK_VIEW(240, 180, 1600, 1200);
    CHECK_VIEW(240, 426, 1080, 1920);
}

TEST(GbaExpand, theViewStopsAtWhatTheCoreDraws)
{
    CHECK_EQ(MelonDSAndroid::GbaWideView::MAX_WIDTH, MAX_EXPAND_WIDTH);
    CHECK_EQ(MelonDSAndroid::GbaWideView::MAX_HEIGHT, MAX_EXPAND_HEIGHT);
    CHECK_VIEW(768, 160, 10000, 100);
    CHECK_VIEW(240, 640, 100, 10000);
    // a window with no size yet
    CHECK_VIEW(240, 160, 0, 0);
}

TEST(GbaExpand, theWidestViewIsTwiceTheShownOneOrTheCoresLimit)
{
    CHECK_EQ(568, View(284, 160).GetMaxWidth());
    CHECK_EQ(480, View(240, 160).GetMaxWidth());
    CHECK_EQ(768, View(568, 160).GetMaxWidth());
    // 640 rows are 1.5 times the 426
    CHECK_EQ(360, View(240, 426).GetMaxWidth());
    // no room left, so no camera
    CHECK_EQ(768, View(768, 160).GetMaxWidth());
}

TEST(GbaExpand, theMarginsHoldTheViewAtEachZoom)
{
    CHECK_EQ(22, View(284, 160).GetSideMargin(1.f));
    CHECK_EQ(0, View(284, 160).GetRowMargin(1.f));
    CHECK_EQ(58, View(284, 160).GetSideMargin(1.25f));
    CHECK_EQ(20, View(284, 160).GetRowMargin(1.25f));
    CHECK_EQ(164, View(284, 160).GetSideMargin(2.f));
    CHECK_EQ(80, View(284, 160).GetRowMargin(2.f));
    CHECK_EQ(0, View(240, 426).GetSideMargin(1.f));
    CHECK_EQ(133, View(240, 426).GetRowMargin(1.f));
    // never past the core's largest view
    CHECK_EQ(264, View(568, 160).GetSideMargin(3.f));
    CHECK_EQ(240, View(240, 426).GetRowMargin(3.f));
}

TEST(GbaExpand, aPictureOverTheFieldHoldsTheZoomLikeAFade)
{
    using MelonDSAndroid::GameState;
    CHECK_EQ((int)GameState::Field, MelonDSAndroid::GbaWideView::toGameScene(0));
    CHECK_EQ((int)GameState::Text, MelonDSAndroid::GbaWideView::toGameScene(1));
    CHECK_EQ((int)GameState::Fade, MelonDSAndroid::GbaWideView::toGameScene(2));
    CHECK_EQ((int)GameState::Battle, MelonDSAndroid::GbaWideView::toGameScene(3));
    CHECK_EQ((int)GameState::Off, MelonDSAndroid::GbaWideView::toGameScene(4));
    CHECK_EQ((int)GameState::Fade, MelonDSAndroid::GbaWideView::toGameScene(5));
    CHECK_EQ((int)GameState::Menu, MelonDSAndroid::GbaWideView::toGameScene(6));
}

TEST(GbaExpandCamera, theFieldShowsThePlayersZoomAndATextBoxPullsIn)
{
    GbaExpandView view = View(284, 160);
    WideCamera camera = CameraFor(view);
    camera.SetPlayerZoom(1.5f);
    WideWindow field = SOME(Play(camera, FrameFor(view, 2.f, GameScene::FIELD), 2.f));
    CHECK_NEAR(426.f, field.Width, 0.01f);
    CHECK_NEAR(240.f, field.Height, 0.01f);
    CHECK_NEAR(0.f, field.Offset(), 0.01f);
    CHECK_NEAR(0.f, field.OffsetY(), 0.01f);
    CHECK_EQ(80, field.Margin());

    WideWindow text = SOME(Play(camera, FrameFor(view, 2.f, GameScene::TEXT), 2.f));
    CHECK_NEAR(284.f, text.Width, 0.01f);
    CHECK_NEAR(160.f, text.Height, 0.01f);
}

TEST(GbaExpandCamera, aTallViewShowsItsOwnRowsAt1xAndMoreZoomedOut)
{
    GbaExpandView view = View(240, 426);
    WideCamera camera = CameraFor(view);
    WideWindow window = SOME(Play(camera, FrameFor(view, 1.5f, GameScene::FIELD), 2.f));
    CHECK_NEAR(240.f, window.Width, 0.01f);
    CHECK_NEAR(426.f, window.Height, 0.01f);

    camera.SetPlayerZoom(1.25f);
    window = SOME(Play(camera, FrameFor(view, 1.5f, GameScene::FIELD), 2.f));
    CHECK_NEAR(300.f, window.Width, 0.01f);
    CHECK_NEAR(532.5f, window.Height, 0.01f);
}

TEST(GbaExpandCamera, thePlayersZoomComesBackAfterAWindowWithLessRoom)
{
    GbaExpandView view = GbaExpandView::ForBox(1920, 1080), flat = GbaExpandView::ForBox(1920, 440), flattest = GbaExpandView::ForBox(1920, 200);
    WideCamera camera = CameraFor(view);
    camera.SetPlayerZoom(2.f);
    CHECK_NEAR(2.f, SOME(Play(camera, FrameFor(view, 2.f, GameScene::FIELD), 2.f)).Zoom(), 0.001f);
    CHECK_NEAR(1.1f, SOME(Play(camera, FrameFor(flat, 2.f, GameScene::FIELD), 2.f)).Zoom(), 0.01f);
    CHECK_NONE(Play(camera, FrameFor(flattest, 2.f, GameScene::FIELD), 1.f));
    CHECK_NEAR(2.f, SOME(Play(camera, FrameFor(view, 2.f, GameScene::FIELD), 2.f)).Zoom(), 0.001f);

    // a zoom picked in the flat window is the player's from then on
    Play(camera, FrameFor(flat, 2.f, GameScene::FIELD), 2.f);
    WideCameraInput press {.ZoomPresses = 1};
    camera.Update(FrameFor(flat, 2.f, GameScene::FIELD), press, {}, FRAME_SECONDS);
    CHECK_NEAR(1.f, SOME(Play(camera, FrameFor(view, 2.f, GameScene::FIELD), 2.f)).Zoom(), 0.001f);
}

TEST(GbaExpandCamera, theStickStopsAtTheFramesEdges)
{
    GbaExpandView view = View(284, 160);
    WideCamera camera = CameraFor(view);
    WideWindow window = SOME(Play(camera, FrameFor(view, 2.f, GameScene::FIELD), 5.f, {.StickX = 1.f, .StickY = 1.f}));
    CHECK(window.Offset() > 0.f && window.X + window.Width <= window.FrameWidth);
    CHECK(window.OffsetY() > 0.f && window.Y + window.Height <= window.FrameHeight);
}

TEST(GbaExpandCamera, aFrameNoWiderThanTheViewHasNoWindow)
{
    WideWindow window = WideWindow::Centered(240, 240, 160, 160, GBA_CAMERA_SCREEN);
    CHECK(!UsableWideWindow(&window, 240));
    window = WideWindow::Centered(240, 300, 200, 160, GBA_CAMERA_SCREEN);
    CHECK(UsableWideWindow(&window, 300) == &window);
    // a frame from before the view
    CHECK(!UsableWideWindow(&window, 240));
}

TEST(GbaExpandPlace, theWholeFrameFillsAWindowOfItsShape)
{
    // 284x160 in 1920x1080: 1.775 against 1.778
    ScreenRects rects = Presenter::Place(ExpandedFrame(22, 0), 1920, 1080, Layout::TopOnly, Fit::Aspect);
    CHECK_NEAR(0.f, rects.Top.X, 0.01f);
    CHECK_NEAR(1920.f, rects.Top.W, 0.01f);
    CHECK_NEAR(1080.f, rects.Top.H, 0.01f);
    rects = Presenter::Place(ExpandedFrame(0, 133), 1080, 1920, Layout::TopOnly, Fit::Aspect);
    CHECK_NEAR(1080.f, rects.Top.W, 0.01f);
    CHECK_NEAR(1920.f, rects.Top.H, 0.01f);
    // a frame from before a resize keeps its shape and has bars
    rects = Presenter::Place(ExpandedFrame(22, 0), 1080, 1920, Layout::TopOnly, Fit::Aspect);
    CHECK_NEAR(1080.f, rects.Top.W, 0.01f);
    CHECK_NEAR(608.45f, rects.Top.H, 0.01f);
}

TEST(GbaExpandPlace, aCameraWindowIsPlacedByWhatItShows)
{
    FrameView frame = ExpandedFrame(164, 80);
    frame.Window = WideWindow::Centered(284, 568, 320, 160, GBA_CAMERA_SCREEN);
    ScreenRects rects = Presenter::Place(frame, 1136, 640, Layout::TopOnly, Fit::Integer);
    CHECK_NEAR(1136.f, rects.Top.W, 0.01f);
    CHECK_NEAR(640.f, rects.Top.H, 0.01f);
}

TEST(GbaExpandPlace, theGamesOwnScreenStaysInTheMiddleOfAWindow)
{
    ScreenDrawing drawing = GetWindowedScreenDrawing({0, 0, 1136, 640}, WideWindow::Centered(284, 568, 320, 160, GBA_CAMERA_SCREEN));
    CHECK_EQ(IntRect({0, 0, 1136, 640}), drawing.DrawRect);
    CHECK_EQ(IntRect({88, 0, 960, 640}), drawing.NativeRect);
    CHECK_EQ(IntRect({88, 0, 960, 640}), drawing.NativeRectAt1x);
    CHECK_EQ(80.f, drawing.TopRow);
    CHECK_EQ(240.f, drawing.BottomRow);
    // 427 x 160 rows of a tall view: the screen's 160 rows in the middle
    drawing = GetWindowedScreenDrawing({0, 0, 480, 852}, WideWindow::Centered(240, 360, 640, 426, GBA_CAMERA_SCREEN));
    CHECK_EQ(IntRect({0, 266, 480, 320}), drawing.NativeRect);
    CHECK_EQ(IntRect({0, 266, 480, 320}), drawing.NativeRectAt1x);
}

TEST(GbaExpandPlace, theFrameHasItsMarginRowsAndTheScreenInTheMiddle)
{
    FrameView frame = ExpandedFrame(22, 20);
    CHECK_EQ(200, frame.FrameHeight());
    CHECK_EQ(200, frame.TopScreenHeight());
    CHECK_EQ(22, frame.NativeLeft());
    CHECK_EQ(20, frame.NativeTop());
    FrameTextureLayout layout(20, 160);
    CHECK_EQ(200.f, layout.FrameRows);
    CHECK_EQ(1.f, layout.TopScreenV(200.f));
}
