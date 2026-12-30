// The WideMelon camera's pure logic: picks which window of the wide frame is shown; not thread-safe.
#pragma once

#include <algorithm>
#include <limits>
#include <optional>

#include "layout/LayoutGeometry.h"
#include "renderer/LookAround.h"

namespace Frontend
{

// The shown part of the frame: columns [X, X+Width) and rows [Y, Y+Height) in DS pixels, letterboxed if narrow.
struct WideWindow
{
    int ShowWidth = 0;
    int FrameWidth = 0;
    float X = 0;
    float Width = 0;
    int FrameHeight = DS_SCREEN_HEIGHT;
    float Y = 0;
    float Height = (float)DS_SCREEN_HEIGHT;
    // the rows shown at 1x: a DS top screen's 192, more in a GBA game's tall view
    int ShowHeight = DS_SCREEN_HEIGHT;
    CameraScreen Screen;
    // how far the frame's middle is right of and below the middle of the game's own screen, for a frame drawn where the camera was
    int FrameOffsetX = 0;
    int FrameOffsetY = 0;

    // the window's offset from the middle of the game's screen in DS pixels, what melon.wide.camera() calls x
    float Offset() const { return X + Width / 2.f - FrameWidth / 2.f + FrameOffsetX; }
    // the same down the frame (down is positive), melon.wide.camera()'s y
    float OffsetY() const { return Y + Height / 2.f - FrameHeight / 2.f + FrameOffsetY; }
    // the frame's columns left of the game's own screen and its rows above it, negative where that is cut off
    float NativeLeft() const { return (FrameWidth - Screen.Width) / 2.f - FrameOffsetX; }
    float NativeTop() const { return (FrameHeight - Screen.Height) / 2.f - FrameOffsetY; }
    // 1 at the show width, more when zoomed out
    float Zoom() const { return Width / ShowWidth; }
    // the frame's rows above (and below) the game's own, so its line 0 is row Margin()
    int Margin() const { return (FrameHeight - Screen.Height) / 2; }

    // whether this is a window of a frame [shownFrameWidth] wide, not of one from before a width change
    bool Fits(int shownFrameWidth) const
    {
        bool isPartOfFrame = ShowWidth < shownFrameWidth || ShowHeight < FrameHeight || FrameOffsetX != 0 || FrameOffsetY != 0;
        return FrameWidth == shownFrameWidth && ShowWidth >= Screen.MinShowWidth && isPartOfFrame;
    }

    bool operator==(const WideWindow&) const = default;

    // the middle [showWidth] columns and [showHeight] rows, which looks exactly like a frame rendered at just those
    static WideWindow Centered(int showWidth, int frameWidth, int frameHeight = DS_SCREEN_HEIGHT, int showHeight = DS_SCREEN_HEIGHT,
        const CameraScreen& screen = {})
    {
        // a frame from before a taller view has fewer rows
        int rows = std::min(showHeight, frameHeight);
        return {showWidth, frameWidth, (frameWidth - showWidth) / 2.f, (float)showWidth, frameHeight, (frameHeight - rows) / 2.f, (float)rows,
            showHeight, screen};
    }
};

// What scripts ask of the camera: zoom and pan per axis, or a hold at 1x in the middle.
struct WideCameraRequest
{
    std::optional<float> Zoom;
    std::optional<float> Pan;
    bool HoldNative = false;
    std::optional<float> PanY;

    bool IsOff() const { return !Zoom && !Pan && !PanY && !HoldNative; }
    bool operator==(const WideCameraRequest&) const = default;
};

// What a known Pokemon game is doing; values follow PokeDaisy's SCENE_*.
namespace GameScene
{
// not a game the field read knows (or not read yet): the camera keeps its generic rules
constexpr int UNKNOWN = -1;
// the overworld with nothing over it
constexpr int FIELD = 0;
// the overworld with a text box up: a conversation, a sign, a yes/no prompt
constexpr int TEXT = 1;
constexpr int BATTLE = 3;
// off the field: the title, the intro, any screen that isn't the overworld
constexpr int OFF = 4;
// the top screen faded all the way to black or white, between two maps or screens; it decides nothing, so the zoom holds through a door
constexpr int FADE = 5;
// a menu screen over the field (the party, the bag), and Gen 5's X menu
constexpr int MENU = 6;
}

// What the camera sees of one presented frame (field docs: see names).
struct WideCameraFrame
{
    int ShowWidth = 0;
    int FrameWidth = 0;
    int TopWingLines = 0;
    bool AreScreensSwapped = false;
    int FrameMargin = 0;
    int GameScene = GameScene::UNKNOWN;
    int MaxWidth = 0;
    int FrameOffsetX = 0;
    int FrameOffsetY = 0;
};

// The player's camera input since the last frame; mutable so the controller can reuse it.
struct WideCameraInput
{
    float StickX = 0;
    int ZoomPresses = 0;
    float DragFraction = 0;
    float PinchScale = 1;
    bool IsTouching = false;
    bool IsPlayerMoving = false;
    float StickY = 0;
    float DragFractionY = 0;
};

// The camera: zoom range from MaxWidth; the core renders only as wide as the player's zoom needs.
class WideCamera
{
public:
    // zoom steps of the Camera Zoom hotkey, in zoom factor; the widest zoom is a step of its own when the range doesn't end on one
    static constexpr float ZOOM_STEP = 0.25f;
    // right stick: dead zone, and DS pixels per second at full tilt
    static constexpr float STICK_DEAD_ZONE = 0.2f;
    static constexpr float PAN_SPEED = 300.f;
    // easing time constants for the shown zoom and pan, and for the pan drifting back to the middle while the player moves
    static constexpr float ZOOM_SECONDS = 0.12f;
    static constexpr float PAN_SECONDS = 0.08f;
    static constexpr float RETURN_SECONDS = 0.5f;
    // how long a frame has to stay free of the things that hold 1x before the player's zoom comes back
    static constexpr float RESUME_SECONDS = 0.25f;
    // fewer top-screen lines with 3D wings than this holds 1x
    static constexpr int MIN_WING_LINES = 1;
    // Known-game tuning constants from PokeDaisy's WideCamera.kt (zoom tweens, look springs, keep distance).
    static constexpr float PULL_IN_SECONDS = 0.42f;
    static constexpr float ZOOM_OUT_SECONDS = 0.65f;
    static constexpr float LOOK_SECONDS = 0.12f;
    static constexpr float WALK_RETURN_SECONDS = 0.18f;
    static constexpr float PLAYER_KEEP = 28.f;
    static constexpr float CLOSE_RETURN_SECONDS = 0.5f;
    // ours: how long TEXT straight after a fade decides nothing (an HG/SS building exit reads as TEXT for about 0.8 s)
    static constexpr float AFTER_FADE_TEXT_SECONDS = 1.5f;
    // a longer gap (a pause, a stall) counts as this, so the camera doesn't jump
    static constexpr float MAX_DELTA_SECONDS = 0.1f;

    bool ReturnsToCenter = true;
    // known games: whether a text box (GameScene::TEXT) pulls in to 1x
    bool ZoomsInOnText = true;
    // the rows shown at 1x and the screen the frame widens
    int ShowHeight = DS_SCREEN_HEIGHT;
    CameraScreen Screen;
    // how far the core draws a DS game off center when asked (LookBand), so the view can leave the zoom step's frame; none if it doesn't
    std::optional<MelonDSAndroid::LookLimits> Look;

    std::optional<WideWindow> Update(const WideCameraFrame& frame, WideCameraInput& input, const WideCameraRequest& request,
        float deltaSeconds);

    // Moves the camera by [deltaSeconds] and returns the window to show, or nothing if the frame is not wider.
    std::optional<WideWindow> Update(int showWidth, int frameWidth, int frameMargin, int topWingLines, bool areScreensSwapped,
        WideCameraInput& input, const WideCameraRequest& request, float deltaSeconds, int gameScene = GameScene::UNKNOWN, int maxWidth = 0,
        int frameOffsetX = 0, int frameOffsetY = 0);

    // starts the player's zoom at [zoom] (the step remembered for the game), clamped to the frame once it's known
    void SetPlayerZoom(float zoom);

    // The player's zoom once nothing pulls it in; the core's render width follows it.
    float PlayerZoom() const { return TargetZoom; }
    // the zoom shown on the last frame (1 while pulled in or on a frame that gives no window), which eases toward the player's zoom
    float ShownZoom() const { return Zoom; }
    // the pan shown on the last frame, in DS pixels from the middle of the game's screen: where a frame drawn around the camera goes
    float ShownPan() const { return Pan; }
    float ShownPanY() const { return PanY; }
    // where the pan is on its way to, for a frame that has to be asked for ahead
    float HeadingPan() const { return SpringPan.value_or(TargetPan); }
    float HeadingPanY() const { return SpringPanY.value_or(TargetPanY); }
    // the zoom the last hotkey press picked, once, or nothing if there was none since the last call
    std::optional<float> TakePickedZoom();

    // back to 1x in the middle, for a camera that's off or a new session
    void Reset();

    // The zoom a Camera Zoom press goes to from [zoom]: the next step up, or 1x from the widest view.
    static float CycleZoom(float zoom, float maxZoom);
    // the widest zoom for a layout [showWidth] wide: the widest view [maxWidth], or the frame's [frameWidth] when that's 0
    static float GetMaxZoom(int showWidth, int frameWidth, int maxWidth);
    // The zoom the core renders for: the next hotkey step at or above [zoom], within 1 and [maxZoom].
    static float GetRenderZoom(float zoom, float maxZoom);
    // how far a window at [zoom] can sit off center in a [frameWidth]-wide frame
    static float GetMaxPan(int showWidth, int frameWidth, float zoom);
    // how far a window at [zoom] of [showHeight] rows can sit off center vertically in a [frameHeight]-tall frame (none without a margin)
    static float GetMaxPanY(int frameHeight, float zoom, int showHeight = DS_SCREEN_HEIGHT);
    // Rows a window at [zoom] of [showHeight] rows shows: keeps the game's pixel shape, at most the frame's height.
    static float GetWindowHeight(int frameHeight, float zoom, int showHeight = DS_SCREEN_HEIGHT);

private:
    WideWindow Move(int showWidth, int frameWidth, int frameMargin, int topWingLines, bool areScreensSwapped, WideCameraInput& input,
        const WideCameraRequest& request, float deltaSeconds, int gameScene, float maxZoom);
    WideWindow UpdateForScene(int showWidth, int frameWidth, int frameHeight, int gameScene, const WideCameraInput& input,
        const WideCameraRequest& request, float dt, float maxZoom, float frameZoom);
    void UpdateSceneZoom(bool isClose, const WideCameraInput& input, const WideCameraRequest& request, float dt, float maxZoom,
        float frameZoom);
    void ResetPan();
    // the widest zoom whose columns, and rows if the core draws them for the camera, the frame has
    float GetFrameZoom(int showWidth, int frameWidth, int frameHeight) const;
    // how far the view may go off center: within the frame, up to the [look]'s end, or by a whole view where the core draws the frame around the camera
    float GetPanLimit(int showWidth, int frameWidth, float zoom, std::optional<int> look) const;
    float GetPanLimitY(int frameHeight, float zoom) const;
    float ClampPan(float pan, int showWidth, int frameWidth, float zoom) const;
    // while the frame with the room for the pan is on its way it waits at this one's edge, so it eases on from there
    void HoldPanToFrame(int frameWidth, float width, int frameHeight, float height);
    bool IsFrameOffCenter() const { return FrameOffsetX != 0 || FrameOffsetY != 0; }
    // A frame no wider than the layout is drawn without a camera, but a GBA game's drawn off center has to say where its screen is.
    std::optional<WideWindow> GetWholeFrameWindow(int frameWidth, int frameMargin) const;
    // the show width and rows in the middle of the game's screen, or as near as the frame goes
    WideWindow GetCenteredWindow(int showWidth, int frameWidth, int frameHeight) const;

    // The player's zoom and pan; a script's request replaces them only while it lasts.
    float TargetZoom = 1;
    // the player's zoom before a narrower range clamped it, for CameraScreen::KeepsPlayerZoom
    float KeptZoom = 1;
    float TargetPan = 0;
    float TargetPanY = 0;
    // what's shown
    float Zoom = 1;
    float Pan = 0;
    float PanY = 0;
    // how long the frame has been free to leave 1x, so a frame or two of wings after a menu doesn't zoom back out
    float FreeSeconds = 0;
    // Known games: whether the scene wants the close-up at 1x, and since when.
    bool IsCloseWanted = true;
    float CloseFreeSeconds = 0;
    bool IsAfterFade = false;
    float AfterFadeTextSeconds = 0;
    // Known games: the zoom's eased move from TweenFrom to TweenTarget; a NaN target restarts from the current zoom.
    float TweenFrom = 1;
    float TweenTarget = std::numeric_limits<float>::quiet_NaN();
    float TweenElapsed = 0;
    float TweenSeconds = 0;
    // The last known scene, used while the read says UNKNOWN for a frame; Reset forgets it.
    int LastKnownScene = GameScene::UNKNOWN;
    // where the walking spring takes the view, or a player's drift back to the middle, none for the target
    std::optional<float> SpringPan;
    std::optional<float> SpringPanY;
    // where the core drew the frame being shown
    int FrameOffsetX = 0;
    int FrameOffsetY = 0;
    // The zoom last picked with the hotkey, for the caller to remember (TakePickedZoom).
    std::optional<float> PickedZoom;

};

}
