// EXPAND's pure logic: the view a window's shape gives, the margins for a zoom, and the camera and the placement on a 240x160 screen
#include <cmath>
#include <deque>

#include "GbaWideView.h"
#include "Presenter.h"
#include "Test.h"
#include "camera/GbaExpand.h"
#include "camera/WideCameraController.h"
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

// A core that draws 60 frames a second and shows each [delay] of its frames after the camera asked for it.
class LateCore
{
public:
    explicit LateCore(const GbaExpandView& view, float startZoom = 1.f, int delay = 4, int presentsPerFrame = 1) : Camera(WideCameraCallbacks {
        .OnZoomPicked = {}, .OnCameraChanged = {}, .GameScene = [this] { return Scene; }, .OnRenderZoomNeeded = {},
        .OnGbaAreaNeeded = [this](const GbaExpandArea& area) { Asked = area; }}), PresentsPerFrame(presentsPerFrame)
    {
        ShowView(view, startZoom);
        Asked = view.GetCameraArea(startZoom);
        Queue.assign(delay, Asked);
    }

    void ShowView(const GbaExpandView& view, float startZoom)
    {
        Camera.SetSettings(WideCameraSettings {.ShowWidth = view.ShowWidth, .MaxWidth = view.GetMaxWidth(), .ShowHeight = view.ShowHeight,
            .Screen = GBA_CAMERA_SCREEN}, startZoom);
    }

    std::optional<WideWindow> Present()
    {
        bool isNewFrame = Presents++ % PresentsPerFrame == 0;
        if (isNewFrame)
        {
            Shown = Queue.front();
            Queue.pop_front();
        }
        Now += 16666667 / PresentsPerFrame;
        std::optional<WideWindow> window = Camera.OnFrame(Now, 240 + 2 * Shown.Side, Shown.Rows, 0, {}, Shown.OffsetX, Shown.OffsetY);
        if (isNewFrame)
            Queue.push_back(Asked);
        return window;
    }
    std::optional<WideWindow> Present(float seconds)
    {
        std::optional<WideWindow> window;
        for (int i = 0; i < (int)(seconds * 60.f); i++)
            window = Present();
        return window;
    }

    int Scene = GameScene::FIELD;
    GbaExpandArea Asked, Shown;
    WideCameraController Camera;

private:
    std::deque<GbaExpandArea> Queue;
    int PresentsPerFrame, Presents = 0;
    int64_t Now = 1;
};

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
    // nearly 3:2, or 3:2 to the pixel
    CHECK_VIEW(240, 162, 900, 602);
    CHECK_VIEW(242, 160, 902, 600);
    CHECK_VIEW(240, 160, 901, 600);
}

TEST(GbaExpand, theViewStopsAtWhatTheCoreDraws)
{
    CHECK_EQ(MelonDSAndroid::GbaWideView::MAX_WIDTH, MAX_EXPAND_WIDTH);
    CHECK_EQ(MelonDSAndroid::GbaWideView::MAX_HEIGHT, MAX_EXPAND_HEIGHT);
    CHECK_EQ(MelonDSAndroid::GbaWideView::MAX_BORDER, EXPAND_BORDER);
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

TEST(GbaExpandCamera, theViewMovesByAWholeViewEachWayAtEachZoom)
{
    for (float zoom : {1.f, 1.25f, 2.f})
    {
        LateCore core(View(284, 160), zoom);
        core.Present(2.f);
        core.Camera.OnSticks(1.f, -1.f, false);
        WideWindow window = SOME(core.Present(4.f));
        CHECK_NEAR(284.f * zoom, window.Offset(), 0.01f);
        CHECK_NEAR(-160.f * zoom, window.OffsetY(), 0.01f);
        core.Camera.OnSticks(-1.f, 1.f, false);
        window = SOME(core.Present(8.f));
        CHECK_NEAR(-284.f * zoom, window.Offset(), 0.01f);
        CHECK_NEAR(160.f * zoom, window.OffsetY(), 0.01f);
    }
}

TEST(GbaExpandCamera, aTallViewMovesByAWholeViewToo)
{
    LateCore core(View(240, 426), 1.f);
    core.Present(2.f);
    core.Camera.OnSticks(1.f, 1.f, false);
    WideWindow window = SOME(core.Present(4.f));
    CHECK_NEAR(240.f, window.Offset(), 0.01f);
    CHECK_NEAR(426.f, window.OffsetY(), 0.01f);
}

TEST(GbaExpandCamera, aViewWithNoRoomToZoomOutStillMoves)
{
    LateCore core(View(768, 160), 1.f);
    CHECK_NEAR(0.f, SOME(core.Present(2.f)).Offset(), 0.01f);
    core.Camera.OnSticks(1.f, 0.f, false);
    CHECK_NEAR(768.f, SOME(core.Present(4.f)).Offset(), 0.01f);
}

TEST(GbaExpandCamera, theBorderKeepsUpWithTheStickAtFullSpeed)
{
    for (float zoom : {1.f, 2.f})
    {
        LateCore core(View(284, 160), zoom);
        core.Present(2.f);
        core.Camera.OnSticks(1.f, 0.f, false);
        core.Present(0.5f);
        float last = SOME(core.Present()).Offset();
        CHECK_EQ(View(284, 160).GetSideMargin(zoom) + EXPAND_BORDER, core.Shown.Side);
        for (int i = 0; i < 20; i++)
        {
            WideWindow window = SOME(core.Present());
            // 5 pixels each frame, never held back by the drawn frame's edge
            CHECK_NEAR(WideCamera::PAN_SPEED / 60.f, window.Offset() - last, 0.02f);
            CHECK(window.X + window.Width < window.FrameWidth);
            last = window.Offset();
        }
    }
}

TEST(GbaExpandCamera, aPanAtFullSpeedStartsAtOnceAndNeverJumps)
{
    for (float zoom : {1.f, 2.f})
    {
        for (int delay : {3, 4})
        {
            for (int presentsPerFrame : {1, 2})
            {
                LateCore core(View(284, 160), zoom, delay, presentsPerFrame);
                core.Present(4.f);
                core.Camera.OnSticks(1.f, 1.f, false);
                float last = 0.f;
                for (int i = 0; i < 30 * presentsPerFrame; i++)
                {
                    WideWindow window = SOME(core.Present());
                    float step = window.Offset() - last;
                    CHECK(step > 0.f && step <= WideCamera::PAN_SPEED / (60 * presentsPerFrame) + 1.f);
                    CHECK_NEAR(window.Offset(), window.OffsetY(), 0.01f);
                    last = window.Offset();
                }
            }
        }
    }
}

TEST(GbaExpandCamera, aTurnToAWiderViewKeepsLookingThere)
{
    LateCore core(View(240, 394));
    core.Present(2.f);
    core.Camera.OnSticks(1.f, 0.f, false);
    core.Present(0.8f);
    core.Camera.OnSticks(0.f, 0.f, false);
    float offset = SOME(core.Present(1.f)).Offset();
    CHECK(offset > 150.f);
    // the last frames of the tall view are narrower than the new one
    core.ShowView(View(336, 160), 1.f);
    CHECK_NEAR(offset, SOME(core.Present(1.f)).Offset(), 0.01f);
    CHECK_EQ(48 + EXPAND_BORDER, core.Shown.Side);
}

TEST(GbaExpandCamera, aMoveFasterThanTheBorderStopsAtTheDrawnEdge)
{
    LateCore core(View(284, 160), 1.f);
    core.Present(2.f);
    core.Camera.SetTouching(true);
    float last = 0.f;
    for (int i = 0; i < 20; i++)
    {
        core.Camera.OnTouchMove(-0.1f, 1.f, -0.05f);
        WideWindow window = SOME(core.Present());
        CHECK(window.X >= 0.f && window.X + window.Width <= window.FrameWidth);
        CHECK(window.Y >= 0.f && window.Y + window.Height <= window.FrameHeight);
        CHECK_NEAR(284.f, window.Width, 0.01f);
        CHECK_NEAR(160.f, window.Height, 0.01f);
        CHECK(window.Offset() >= last);
        last = window.Offset();
    }
    // the fingers rest: the view catches up
    WideWindow window = SOME(core.Present(0.2f));
    CHECK_NEAR(284.f, window.Offset(), 0.01f);
    CHECK_NEAR(160.f, window.OffsetY(), 0.01f);
}

TEST(GbaExpandCamera, theWindowFollowsTheFrameItIsCutFrom)
{
    GbaExpandView view = View(284, 160);
    WideCamera camera = CameraFor(view);
    WideCameraFrame frame = FrameFor(view, 1.f, GameScene::FIELD);
    frame.FrameWidth += 40;
    frame.FrameMargin += 20;
    Play(camera, frame, 1.f);
    WideCameraInput drag {.DragFraction = -10.f / 284.f, .IsTouching = true};
    CHECK_NEAR(30.f, SOME(camera.Update(frame, drag, {}, FRAME_SECONDS)).X, 0.01f);
    // the same view cut from a frame the core drew 7 pixels right and 3 up of the middle
    WideCameraInput rest {.IsTouching = true};
    frame.FrameOffsetX = 7;
    frame.FrameOffsetY = -3;
    WideWindow window = SOME(camera.Update(frame, rest, {}, FRAME_SECONDS));
    CHECK_NEAR(23.f, window.X, 0.01f);
    CHECK_NEAR(23.f, window.Y, 0.01f);
    CHECK_NEAR(10.f, window.Offset(), 0.01f);
    CHECK_NEAR(0.f, window.OffsetY(), 0.01f);
    // the game's own screen is where it is in that frame: 42 - 7 columns in, less the window's 23
    ScreenDrawing drawing = GetWindowedScreenDrawing({0, 0, 1136, 640}, window);
    CHECK_EQ(IntRect({48, 0, 960, 640}), drawing.NativeRect);
}

TEST(GbaExpandCamera, aCloseUpSpringsBackToTheMiddle)
{
    for (int scene : {GameScene::TEXT, GameScene::BATTLE, GameScene::MENU, GameScene::OFF})
    {
        LateCore core(View(284, 160), 1.f);
        core.Present(2.f);
        core.Camera.OnSticks(-1.f, 1.f, false);
        core.Present(3.f);
        core.Scene = scene;
        core.Present(2.f);
        CHECK_EQ(GbaExpandArea({22 + EXPAND_BORDER, EXPAND_BORDER, 0, 0}), core.Shown);
        CHECK_NEAR(0.f, SOME(core.Present()).Offset(), 0.01f);
        // and the stick has no say until it's over
        core.Scene = GameScene::FIELD;
        CHECK(SOME(core.Present(2.f)).Offset() < -100.f);
    }
}

TEST(GbaExpandCamera, walkingEasesBackAndTheStickKeepsThePlayerInView)
{
    LateCore core(View(284, 160), 1.f);
    core.Present(2.f);
    core.Camera.OnSticks(1.f, 0.f, false);
    core.Present(3.f);
    core.Camera.OnKey(WideCameraDirection::Left, true);
    CHECK_NEAR(284.f / 2.f - WideCamera::PLAYER_KEEP, SOME(core.Present(2.f)).Offset(), 0.01f);
    core.Camera.OnSticks(0.f, 0.f, false);
    CHECK_NEAR(0.f, SOME(core.Present(3.f)).Offset(), 0.01f);
}

TEST(GbaExpandArea, theBorderIsTheSameAtRestAndOnTheMove)
{
    GbaExpandView view = View(284, 160);
    GbaExpandAreaPlanner planner;
    CHECK_EQ(GbaExpandArea({22 + 28, 28, 0, 0}), SOME(planner.Update(view, 1.f, 0.f, 0.f)));
    CHECK_NONE(planner.Update(view, 1.f, 0.f, 0.f));
    CHECK_EQ(GbaExpandArea({22 + 28, 28, 3, -1}), SOME(planner.Update(view, 1.f, 2.6f, -1.2f)));
    CHECK_NONE(planner.Update(view, 1.f, 2.6f, -1.2f));
    CHECK_EQ(GbaExpandArea({164 + 28, 80 + 28, 3, -1}), SOME(planner.Update(view, 2.f, 2.6f, -1.2f)));
    // another session asks again
    planner.Reset();
    CHECK_EQ(GbaExpandArea({164 + 28, 80 + 28, 3, -1}), SOME(planner.Update(view, 2.f, 2.6f, -1.2f)));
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

TEST(GbaExpandPlace, theViewFillsAWindowOfAnyShape)
{
    for (int width = 300; width < 2700; width += 7)
    {
        for (int height = 200; height < 2700; height += 11)
        {
            // past these shapes the core's largest view leaves bars
            if (width * 160 > height * 768 || height * 240 > width * 640)
                continue;
            GbaExpandArea area = GbaExpandView::ForBox(width, height).GetArea(1.f);
            ScreenRects rects = Presenter::Place(ExpandedFrame(area.Side, area.Rows), width, height, Layout::TopOnly, Fit::Aspect);
            // a 3:2 window to the pixel has the plain picture, as without EXPAND
            float missing = area == GbaExpandArea() ? 1.5f : 0.01f;
            CHECK_NEAR((float)width, rects.Top.W, missing);
            CHECK_NEAR((float)height, rects.Top.H, missing);
        }
    }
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

TEST(GbaExpandPlace, theGamesOwnScreenIsCutOffWhereTheViewLeavesIt)
{
    // 142 columns right and 80 rows down: the right 98 columns' left part and the lower half of the screen are left
    WideWindow window {284, 286, 1.f, 284.f, 162, 1.f, 160.f, 160, GBA_CAMERA_SCREEN, 142, 80};
    ScreenDrawing drawing = GetWindowedScreenDrawing({0, 0, 1136, 640}, window);
    CHECK_EQ(IntRect({-480, -320, 960, 640}), drawing.NativeRect);
    CHECK_EQ(IntRect({88, 0, 960, 640}), drawing.NativeRectAt1x);
    CHECK_EQ(OverlayDrawing({0.f, 0.f, 480.f, 320.f, 0.5f, 1.f, 0.5f, 1.f}), drawing.Overlay);
    // a whole view away nothing of it shows
    window.FrameOffsetX = 284;
    drawing = GetWindowedScreenDrawing({0, 0, 1136, 640}, window);
    CHECK_EQ(drawing.Overlay.Left, drawing.Overlay.Right);
}

TEST(GbaExpandPlace, aFrameOfAnotherShapeDrawnOffCenterStillKnowsWhereTheScreenIs)
{
    // the layout got wider than the frame: all of the frame shows, with the screen where it was drawn
    WideCamera camera = CameraFor(View(400, 160));
    WideCameraFrame frame = FrameFor(View(284, 160), 1.f, GameScene::FIELD);
    frame.ShowWidth = 400;
    frame.FrameOffsetX = 50;
    WideWindow window = SOME(Play(camera, frame, 0.1f));
    CHECK(window.Fits(284));
    CHECK_EQ(284, window.ShowWidth);
    CHECK_NEAR(50.f, window.Offset(), 0.01f);
    CHECK_EQ(IntRect({-112, 0, 960, 640}), GetWindowedScreenDrawing({0, 0, 1136, 640}, window).NativeRect);
}

TEST(GbaExpandPlace, theFrameHasItsMarginRowsAndTheScreenInTheMiddle)
{
    FrameView frame = ExpandedFrame(22, 20);
    CHECK_EQ(200, frame.FrameHeight());
    CHECK_EQ(200, frame.TopScreenHeight());
    CHECK_EQ(22, frame.NativeLeft());
    CHECK_EQ(20, frame.NativeTop());
    frame.ViewOffsetX = 30;
    frame.ViewOffsetY = -5;
    CHECK_EQ(-8, frame.NativeLeft());
    CHECK_EQ(25, frame.NativeTop());
    FrameTextureLayout layout(20, 160);
    CHECK_EQ(200.f, layout.FrameRows);
    CHECK_EQ(1.f, layout.TopScreenV(200.f));
}
