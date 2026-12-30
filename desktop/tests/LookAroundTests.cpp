// LookAroundTest.kt, case for case, with the core's own view for the asked band (LookView) drawn a few frames later, and LookView's own cases
#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>

#include "Test.h"
#include "camera/LookBand.h"
#include "camera/WideCameraController.h"
#include "render/PresentFrame.h"

using namespace Frontend;
using MelonDSAndroid::FrameGuard;
using MelonDSAndroid::LookBand;
using MelonDSAndroid::LookLimits;
using MelonDSAndroid::LookView;
using MelonDSAndroid::SunGuardView;

namespace
{

constexpr int SHOW_WIDTH = 342;
constexpr int ALL_LIMITS = 248 | (248 << 8) | (96 << 16) | (1 << 24);
// a layout as wide as the widest view, which leaves the zoom no room
constexpr int FULL_WIDTH = 426;

// a top screen as the core draws it
struct View
{
    int Width, Margin, OffsetX, OffsetY;
    bool operator==(const View&) const = default;
};

struct CoreSetup
{
    float StartZoom = 1.f;
    int Delay = 4;
    int Limits = ALL_LIMITS;
    int MaxWidth = 768;
    int ShowWidth = SHOW_WIDTH;
};

// draws 60 frames a second and shows each Delay of its frames after the camera asked for it
struct LateCore
{
    explicit LateCore(const CoreSetup& setup = {})
        : Limits(setup.Limits), ShowWidth(setup.ShowWidth), MaxWidth(setup.MaxWidth), RenderZoom(setup.StartZoom)
    {
        Shown = Draw();
        Queue.assign(setup.Delay, Shown);
        Camera.SetSettings(Settings(), setup.StartZoom);
    }

    int Scene = GameScene::FIELD;
    int SceneAsks = 0;
    int Limits;
    int ShowWidth;
    int MaxWidth;
    float RenderZoom;
    int WingLines = 192;
    LookBand Band;
    std::vector<LookBand> Asked;
    WideCameraController Camera {{
        .GameScene = [this] { SceneAsks++; return Scene; },
        .OnRenderZoomNeeded = [this](int, float zoom) { RenderZoom = zoom; },
        .LookLimits = [this] { return Limits; },
        .OnLookBandNeeded = [this](const LookBand& band) { Band = band; Asked.push_back(band); },
    }};
    LookView Look;
    View Shown {};
    std::deque<View> Queue;
    int64_t FrameNanos = 16'666'667;
    int64_t Now = 1;

    WideCameraSettings Settings() const { return {.ShowWidth = ShowWidth, .MaxWidth = MaxWidth}; }

    View Draw()
    {
        int steppedWidth = (int)std::ceil(ShowWidth * RenderZoom - 0.01f);
        int width = std::min(steppedWidth + steppedWidth % 2, MaxWidth);
        int margin = std::min((96 * (width - ShowWidth) + ShowWidth - 1) / ShowWidth, 128);
        LookLimits limits = UnpackLookLimits(Limits).value_or(LookLimits {});
        SunGuardView view = Look.update(width, margin, Limits ? Band : LookBand {}, limits);
        return {view.width, view.margin, -view.shiftX, -view.shiftY};
    }

    std::optional<WideWindow> Present()
    {
        Shown = Queue.front();
        Queue.pop_front();
        Now += FrameNanos;
        std::optional<WideWindow> window = Camera.OnFrame(Now, Shown.Width, Shown.Margin, WingLines, {}, Shown.OffsetX, Shown.OffsetY);
        Queue.push_back(Draw());
        bool isWithin = window ? window->X >= 0.f && window->X + window->Width <= window->FrameWidth + 0.01f && window->Y >= 0.f
                && window->Y + window->Height <= window->FrameHeight + 0.01f && window->Fits(Shown.Width)
            // drawn without a camera, which shows the frame's middle
            : Shown == View {ShowWidth, 0, 0, 0};
        if (!isWithin)
            Tests::Fail(__FILE__, __LINE__, Tests::Show(window) + " in a frame " + Tests::Show(Shown.Width) + " wide");
        return window;
    }

    std::optional<WideWindow> PresentFor(float seconds)
    {
        std::optional<WideWindow> window;
        for (int i = 0; i < (int)(seconds * 60); i++)
            window = Present();
        return window;
    }
};

#define CHECK_AT(x, y, window) \
    do \
    { \
        const std::optional<WideWindow> window_ = (window); \
        CHECK_NEAR((x), window_ ? window_->Offset() : 0.f, 0.01f); \
        CHECK_NEAR((y), window_ ? window_->OffsetY() : 0.f, 0.01f); \
    } while (0)

}

TEST(LookAround, theViewReachesTheEndOfTheMarginsAtEachZoom)
{
    for (float zoom : {1.f, 1.25f, 1.5f, 2.f})
    {
        LateCore core({.StartZoom = zoom});
        core.PresentFor(2.f);
        float x = std::max(376.f - SHOW_WIDTH * zoom / 2.f, 0.f), y = std::max(192.f - 96.f * zoom, 0.f);
        core.Camera.OnSticks(1.f, -1.f, false);
        CHECK_AT(x, -y, core.PresentFor(3.f));
        core.Camera.OnSticks(-1.f, 1.f, false);
        WideWindow window = SOME(core.PresentFor(4.f));
        CHECK_AT(-x, y, window);
        CHECK_NEAR(zoom, window.Zoom(), 0.001f);
        CHECK_NEAR(192.f * zoom, window.Height, 0.01f);
    }
    // 128 + 248 - 342 / 2 and 96 + 96 - 192 / 2
    LateCore core;
    core.PresentFor(2.f);
    core.Camera.OnSticks(1.f, 1.f, false);
    CHECK_AT(205.f, 96.f, core.PresentFor(3.f));
    CHECK((core.Shown == View {548, 48, 103, 48}));
}

TEST(LookAround, theWidestViewHasNoRoomToMove)
{
    LateCore core({.StartZoom = 768.f / SHOW_WIDTH});
    core.PresentFor(2.f);
    core.Camera.OnSticks(1.f, 1.f, false);
    CHECK_AT(0.f, 0.f, core.PresentFor(2.f));
    CHECK_EQ((std::vector<LookBand> {{}}), core.Asked);
}

TEST(LookAround, atRestItAsksForNoBandOnceAndShowsTheWholeFrame)
{
    LateCore core;
    CHECK_NONE(core.PresentFor(5.f));
    CHECK_EQ((std::vector<LookBand> {{}}), core.Asked);
    CHECK((core.Shown == View {SHOW_WIDTH, 0, 0, 0}));
}

TEST(LookAround, aRendererThatCantLookAroundKeepsTheFrame)
{
    LateCore core({.Limits = 0});
    core.PresentFor(2.f);
    core.Camera.OnSticks(1.f, 1.f, false);
    CHECK_NONE(core.PresentFor(2.f));
    CHECK_EQ((std::vector<LookBand> {{}}), core.Asked);
}

TEST(LookAround, aFullPanMovesEvenlyInOneSize)
{
    for (float zoom : {1.f, 1.25f, 1.5f})
    {
        for (int delay : {3, 4, 6})
        {
            LateCore core({.StartZoom = zoom, .Delay = delay});
            core.PresentFor(2.f);
            float end = 376.f - SHOW_WIDTH * zoom / 2.f;
            core.Camera.OnSticks(1.f, 0.f, false);
            // the first frames have no room yet, so the view waits for the first wider one
            for (int i = 0; i <= delay; i++)
                core.Present();
            std::optional<WideWindow> first = core.Present();
            float last = first ? first->Offset() : 0.f;
            CHECK(last >= 1.f && last <= 15.f);
            const int width = core.Shown.Width;
            while (last < end - 25.f)
            {
                float offset = SOME(core.Present()).Offset();
                CHECK(offset > last && offset - last <= 2.f * WideCamera::PAN_SPEED / 60.f);
                CHECK_EQ(width, core.Shown.Width);
                CHECK_EQ(0, core.Shown.OffsetY);
                last = offset;
            }
            // and back past the middle to the other end
            core.PresentFor(0.5f);
            core.Camera.OnSticks(-1.f, 0.f, false);
            while (last > 25.f - end)
            {
                last = SOME(core.Present()).Offset();
                CHECK_EQ(width, core.Shown.Width);
            }
        }
    }
}

TEST(LookAround, theBandIsTheShownPanAndTheWayAheadOfIt)
{
    LateCore core;
    core.PresentFor(2.f);
    core.Camera.OnSticks(1.f, 0.f, false);
    core.PresentFor(0.5f);
    float shown = SOME(core.Present()).Offset();
    CHECK_EQ((int)std::ceil(-shown), core.Band.left);
    CHECK(core.Band.right > shown + 10.f && core.Band.right <= shown + 49.f);
    CHECK_EQ(0, core.Band.top);
    CHECK_EQ(0, core.Band.bottom);

    // at rest all of it is the pan's
    core.Camera.SetScriptRequest({.Pan = 100.5f});
    core.PresentFor(1.f);
    CHECK_EQ((LookBand {-100, 101}), core.Band);

    // a far jump asks for a part of the way at a time
    core.Camera.SetScriptRequest({.Pan = -205.f});
    float jumping = SOME(core.Present()).Offset();
    CHECK_EQ((int)std::ceil(48.f - jumping), core.Band.left);
}

TEST(LookAround, walkingBringsItBackAndTheBandGoesAfterAHold)
{
    // the hold is as long at any frame rate
    for (int fps : {60, 20})
    {
        LateCore core;
        core.PresentFor(2.f);
        core.Camera.OnSticks(1.f, 1.f, false);
        core.PresentFor(3.f);
        core.FrameNanos = 1'000'000'000 / fps;
        core.Camera.OnSticks(0.f, 0.f, false);
        core.Camera.OnKey(WideCameraDirection::Left, true);
        int framesAtRest = 0;
        while (core.Band != LookBand {})
        {
            std::optional<WideWindow> window = core.Present();
            if (!window || (window->Offset() == 0.f && window->OffsetY() == 0.f))
                framesAtRest++;
        }

        const int holdFrames = (int)(LookBandPlanner::HOLD_SECONDS * fps);
        CHECK(framesAtRest >= holdFrames && framesAtRest <= holdFrames + 2);
        CHECK_NONE(core.PresentFor(0.2f));
    }
}

TEST(LookAround, eachAxisHasItsOwnHold)
{
    LateCore core;
    core.PresentFor(2.f);
    core.Camera.OnSticks(1.f, 0.f, false);
    core.PresentFor(1.f);
    CHECK_EQ(0, core.Band.bottom);
    core.Camera.SetScriptRequest({.Pan = 0.f, .PanY = 40.f});
    core.PresentFor(4.f);
    CHECK_EQ((LookBand {0, 0, -40, 40}), core.Band);
}

TEST(LookAround, walkingWithTheStickFollowsItWithThePlayerInView)
{
    LateCore core;
    core.PresentFor(2.f);
    core.Camera.OnKey(WideCameraDirection::Right, true);
    core.Camera.OnSticks(1.f, 0.f, false);
    CHECK_AT(SHOW_WIDTH / 2.f - WideCamera::PLAYER_KEEP, 0.f, core.PresentFor(2.f));
}

TEST(LookAround, aCloseUpSpringsBackToTheMiddle)
{
    for (int scene : {GameScene::TEXT, GameScene::BATTLE, GameScene::MENU, GameScene::OFF})
    {
        LateCore core({.StartZoom = 1.5f});
        core.PresentFor(2.f);
        core.Camera.OnSticks(-1.f, 1.f, false);
        core.PresentFor(3.f);
        core.Scene = scene;
        WideWindow window = SOME(core.PresentFor(4.f));

        CHECK_AT(0.f, 0.f, window);
        CHECK_NEAR(1.f, window.Zoom(), 0.001f);
        CHECK_EQ(LookBand {}, core.Band);
    }
}

TEST(LookAround, aHoldSwappedScreensAndTheCameraGoingOffLeaveTheBand)
{
    const std::vector<std::function<void(LateCore&)>> stops {
        [](LateCore& core) { core.Camera.SetScriptRequest({.HoldNative = true}); },
        [](LateCore& core) { core.Camera.SetScreensSwapped(true); },
        [](LateCore& core) { core.Camera.SetSettings(std::nullopt); },
        [](LateCore& core) { core.Limits = 0; },
    };
    for (size_t i = 0; i < stops.size(); i++)
    {
        LateCore core;
        core.PresentFor(2.f);
        core.Camera.OnSticks(1.f, 1.f, false);
        core.PresentFor(3.f);
        stops[i](core);
        if (i == 2)
            core.Camera.OnFrame(core.Now + 1, core.Shown.Width, core.Shown.Margin, 192, {}, core.Shown.OffsetX, core.Shown.OffsetY);
        else
            core.PresentFor(3.f);
        CHECK_EQ(LookBand {}, core.Band);
    }
}

TEST(LookAround, aStopAfterAFullLookIsInTheMiddleAtOnce)
{
    const std::vector<std::function<void(LateCore&)>> stops {
        [](LateCore& core) { core.Camera.SetScriptRequest({.HoldNative = true}); },
        [](LateCore& core) { core.Camera.SetScreensSwapped(true); },
        [](LateCore& core) { core.WingLines = 0; },
    };
    for (const std::function<void(LateCore&)>& stop : stops)
    {
        for (float zoom : {1.f, 1.25f, 1.5f})
        {
            for (float stick : {-1.f, 1.f})
            {
                LateCore core({.StartZoom = zoom});
                // a game the field read doesn't know, whose wing lines count
                core.Scene = GameScene::UNKNOWN;
                core.PresentFor(2.f);
                core.Camera.OnSticks(stick, stick, false);
                core.PresentFor(3.f);
                stop(core);
                for (int i = 0; i < 180; i++)
                {
                    std::optional<WideWindow> window = core.Present();
                    CHECK_AT(0.f, 0.f, window);
                    CHECK_NEAR((float)SHOW_WIDTH, window ? window->Width : SHOW_WIDTH, 0.01f);
                }
            }
        }
    }
}

TEST(LookAround, anotherSessionAsksAgain)
{
    LateCore core;
    core.PresentFor(2.f);
    core.Asked.clear();
    core.Camera.SetState({1, core.Settings(), 1.f});
    core.PresentFor(1.f);
    CHECK_EQ((std::vector<LookBand> {{}}), core.Asked);
}

TEST(LookAround, aScriptsPanWorksAt1xAndIsClampedToTheMargins)
{
    LateCore core;
    core.PresentFor(2.f);
    core.Camera.SetScriptRequest({.Pan = 100.f, .PanY = -20.f});
    CHECK_AT(100.f, -20.f, core.PresentFor(1.f));
    core.Camera.SetScriptRequest({.Pan = -1000.f, .PanY = 1000.f});
    CHECK_AT(-205.f, 96.f, core.PresentFor(1.f));
}

TEST(LookAround, aGameWhoseWingsEndHoldsTheViewThere)
{
    // near a level's start: 20 columns at the left, 112 at the right, no rows
    LateCore core({.Limits = 20 | (112 << 8) | (1 << 24)});
    core.PresentFor(2.f);
    core.Camera.OnSticks(1.f, 1.f, false);
    CHECK_AT(69.f, 0.f, core.PresentFor(2.f));
    core.Camera.OnSticks(-1.f, 1.f, false);
    CHECK_AT(0.f, 0.f, core.PresentFor(2.f));
}

TEST(LookAround, zoomingOutWhileLookingKeepsTheRowsFull)
{
    LateCore core;
    core.PresentFor(2.f);
    core.Camera.OnSticks(1.f, 0.f, false);
    core.PresentFor(2.f);
    core.Camera.OnSticks(0.f, 0.f, false);
    core.Camera.OnZoomPress();
    for (int i = 0; i < 120; i++)
    {
        WideWindow window = SOME(core.Present());
        CHECK_NEAR(192.f * window.Zoom(), window.Height, 0.1f);
    }
    WideWindow window = SOME(core.Present());
    CHECK_NEAR(1.25f, window.Zoom(), 0.001f);
    CHECK_AT(376.f - SHOW_WIDTH * 1.25f / 2.f, 0.f, window);
}

TEST(LookAround, aDragFollowsTheFingerOnceTheBandIsThere)
{
    LateCore core;
    core.PresentFor(2.f);
    core.Camera.SetTouching(true);
    for (int i = 0; i < 20; i++)
    {
        core.Camera.OnTouchMove(-3.f / SHOW_WIDTH, 1.f, -1.f / 192.f);
        core.Present();
    }
    WideWindow window = SOME(core.PresentFor(0.2f));
    CHECK(std::fabs(window.Offset() - 60.f) < 0.1f && std::fabs(window.OffsetY() - 20.f) < 0.1f);
}

TEST(LookAround, withoutRoomToZoomItLooksAroundAt1xAndDropsZoomPresses)
{
    LateCore core({.StartZoom = 1.5f, .MaxWidth = FULL_WIDTH, .ShowWidth = FULL_WIDTH});
    core.PresentFor(2.f);
    CHECK_NONE(core.Present());
    CHECK((core.Shown == View {FULL_WIDTH, 0, 0, 0}));
    CHECK_EQ((std::vector<LookBand> {{}}), core.Asked);

    CHECK(core.Camera.IsEnabled());
    core.Camera.OnZoomPress();
    core.Camera.OnSticks(1.f, 1.f, false);
    WideWindow window = SOME(core.PresentFor(3.f));
    // 128 + 248 - 426 / 2
    CHECK_AT(163.f, 96.f, window);
    CHECK_NEAR(1.f, window.Zoom(), 0.f);
    core.Camera.OnSticks(-1.f, -1.f, false);
    CHECK_AT(-163.f, -96.f, core.PresentFor(4.f));

    // room again: the remembered zoom, not a step past it from the press
    core.ShowWidth = SHOW_WIDTH;
    core.MaxWidth = 768;
    core.Camera.SetSettings(core.Settings());
    core.Queue.assign(core.Queue.size(), core.Draw());
    CHECK_NEAR(1.5f, SOME(core.PresentFor(2.f)).Zoom(), 0.001f);
}

TEST(LookAround, withoutRoomToZoomOrLookAroundTheCameraIsOff)
{
    LateCore core({.Limits = 0, .MaxWidth = FULL_WIDTH, .ShowWidth = FULL_WIDTH});
    core.Camera.OnSticks(1.f, 1.f, false);
    CHECK_NONE(core.PresentFor(2.f));
    CHECK(!core.Camera.IsEnabled());
    CHECK_EQ(0, core.SceneAsks);
    CHECK_EQ((std::vector<LookBand> {{}}), core.Asked);

    // another renderer, and back
    core.Limits = ALL_LIMITS;
    CHECK_AT(163.f, 96.f, core.PresentFor(3.f));
    CHECK(core.Camera.IsEnabled());
    core.Limits = 0;
    CHECK_NONE(core.Camera.OnFrame(core.Now + 1, core.Shown.Width, core.Shown.Margin, 192, {}, core.Shown.OffsetX, core.Shown.OffsetY));
    CHECK(!core.Camera.IsEnabled());
    CHECK_EQ(LookBand {}, core.Band);
}

// LookView itself (renderer/LookAround.h)

namespace
{

// columns left and right of the DS screen, rows above and below it
struct Sides
{
    int Left, Right, Top, Bottom;
    bool operator==(const Sides&) const = default;
};

Sides SidesOf(const SunGuardView& view)
{
    int wing = (view.width - 256) / 2;
    return {wing + view.shiftX, wing - view.shiftX, view.margin + view.shiftY, view.margin - view.shiftY};
}

}

TEST(LookView, withoutABandItsTheZoomStepsView)
{
    LookView look;
    CHECK((look.update(342, 0, {}, {}) == SunGuardView {342, 0, 0, 0, {}}));
    CHECK((look.update(768, 128, {}, {}) == SunGuardView {768, 128, 0, 0, {}}));
    look.update(342, 0, {-20, 20, -10, 10}, {});
    CHECK((look.update(342, 0, {}, {}) == SunGuardView {342, 0, 0, 0, {}}));
}

TEST(LookView, eachAxisHasOneSizeForEveryPanAndReachesBothLimits)
{
    LookView look;
    for (int pan = 0; pan <= 205; pan += 5)
    {
        SunGuardView view = look.update(342, 0, {-pan, pan + 1, 0, 0}, {});
        CHECK_EQ(548, view.width);
        CHECK_EQ(0, view.margin);
    }
    CHECK((SidesOf(look.update(342, 0, {-205, 205, 0, 0}, {})) == Sides {43, 249, 0, 0}));
    for (int pan = 0; pan <= 96; pan += 5)
        CHECK_EQ(48, look.update(342, 0, {-205, 205, -pan, pan + 1}, {}).margin);
    CHECK((SidesOf(look.update(342, 0, {-205, 205, -96, 96}, {})) == Sides {43, 249, 0, 96}));
    CHECK((SidesOf(look.update(342, 0, {205, -205, 96, -96}, {})) == Sides {249, 43, 96, 0}));
    CHECK((LookView::biggest(342, 0) == SunGuardView {548, 48, 0, 0, {}}));
}

TEST(LookView, eachAxisGetsItsRoomWithItsOwnBand)
{
    LookView look;
    SunGuardView view = look.update(342, 0, {-10, 34, 0, 0}, {});
    CHECK(view.width == 548 && view.margin == 0);
    view = look.update(342, 0, {0, 0, -10, 34}, {});
    CHECK(view.width == 342 && view.margin == 48 && view.shiftY < 0);
}

TEST(LookView, itAlwaysHoldsTheWindowAndMovesInFewSteps)
{
    for (int width : {342, 428, 512, 684})
    {
        const int wing = (width - 256) / 2;
        LookView look;
        SunGuardView last {};
        int moves = 0;
        for (int step = 0; step < 200; step++)
        {
            int pan = std::min(5 * step, std::max(248 - wing, 0));
            LookBand band {-pan, std::min(pan + 24, 248 - wing + 1), 0, 0};
            SunGuardView view = look.update(width, 0, band, {});
            Sides sides = SidesOf(view);
            CHECK(sides.Left >= wing && sides.Right >= std::min(wing + band.right, 248));
            CHECK(sides.Left <= 256 && sides.Right <= 256);
            CHECK_EQ(LookView::biggest(width, 0).width, view.width);
            moves += step > 0 && view != last;
            last = view;
        }
        CHECK(moves <= (width == 342 ? 2 : 24));
    }
}

TEST(LookView, aGameWhoseWingsEndHasNoColumnsForMore)
{
    LookView look;
    LookLimits limits {.left = 20, .right = 112, .rows = 0};
    Sides sides = SidesOf(look.update(342, 0, {-60, 69, 0, 0}, limits));
    CHECK(sides.Right >= 112 && sides.Left + sides.Right == 156);
    // limits that change on the way keep the size
    CHECK_EQ(256 + 156, look.update(342, 0, {-60, 69, 0, 0}, {.left = 0, .right = 90, .rows = 0}).width);
}

TEST(LookView, everyZoomStepFitsTheWidestView)
{
    for (int width = 256; width <= 768; width += 2)
    {
        SunGuardView view = LookView::biggest(width, (width - 256) / 4);
        CHECK(view.width >= width && view.width <= 768 && view.margin <= 128);
    }
}

TEST(LookView, anotherZoomStepHasItsOwnSize)
{
    LookView look;
    CHECK_EQ(548, look.update(342, 0, {-20, 20, 0, 0}, {}).width);
    CHECK_EQ(632, look.update(512, 48, {-20, 20, 0, 0}, {}).width);
    CHECK_EQ(548, look.update(342, 0, {-20, 20, 0, 0}, {}).width);
    // no side past half of the widest view
    CHECK((look.update(768, 128, {-20, 20, -20, 20}, {}) == SunGuardView {768, 128, 0, 0, {}}));
    CHECK((SidesOf(look.update(512, 48, {256, 256, 128, 128}, {})) == Sides {248, 248, 96, 96}));
}

// FrameGuardTest.kt, whose centering is FrameView::NativeGuard here

TEST(LookAround, aCenteredFrameKeepsItsGuard)
{
    FrameView frame {.TopGuard = {.left = 64, .top = 32}};
    CHECK_EQ(frame.TopGuard, frame.NativeGuard());
}

TEST(LookAround, anOffCenterFrameLosesItsFarSideSoTheDsScreenIsInTheMiddle)
{
    // 504 columns and 288 rows with all 248 wing columns at the right and all 96 margin rows below
    FrameView frame {.TopWidth = 504, .TopMargin = 48, .ViewOffsetX = 124, .ViewOffsetY = 48};
    CHECK_EQ((FrameGuard {.right = 248, .bottom = 96}), frame.NativeGuard());
    CHECK_EQ(256, frame.ShownTopWidth());
    CHECK_EQ(0, frame.ShownTopMargin());
    CHECK_EQ(0, frame.NativeLeft());
    CHECK_EQ(0, frame.NativeTop());
    // with the camera's window all but the guard band is there for it
    frame.Window = WideWindow {.ShowWidth = 342, .FrameWidth = 504};
    CHECK_EQ(504, frame.ShownTopWidth());
    CHECK_EQ(48, frame.ShownTopMargin());

    FrameView guarded {.ViewOffsetX = -32, .ViewOffsetY = -10, .TopGuard = {32, 32, 32, 32}};
    CHECK_EQ((FrameGuard {32 + 64, 32, 32 + 20, 32}), guarded.NativeGuard());
}
