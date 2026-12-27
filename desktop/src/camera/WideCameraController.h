// Collects player and script camera input and moves the camera once per present; no SDL, GL or core.
#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>

#include "camera/GbaExpand.h"
#include "camera/WideCamera.h"
#include "renderer/SunGuard.h"

namespace Frontend
{

// Camera settings for the shown layout: ShowWidth, MaxWidth (0 means the frame's) and ZoomsInOnText.
struct WideCameraSettings
{
    int ShowWidth = 0;
    bool ReturnsToCenter = true;
    bool ZoomsInOnText = true;
    int MaxWidth = 0;
    // the rows shown at 1x and the screen the frame widens: a DS top screen unless a GBA game sets its own
    int ShowHeight = DS_SCREEN_HEIGHT;
    CameraScreen Screen;

    bool operator==(const WideCameraSettings&) const = default;
};

// Camera state: Session, Settings (none when off) and StartZoom, kept apart so a pick is not a settings change.
struct WideCameraState
{
    int Session = 0;
    std::optional<WideCameraSettings> Settings;
    float StartZoom = 1;
};

// the DS inputs that count as the player moving (the app's Input.UP, DOWN, LEFT and RIGHT)
enum class WideCameraDirection { Up, Down, Left, Right };

// Callbacks, called on the present thread outside the lock; any may be empty.
struct WideCameraCallbacks
{
    std::function<void(int session, float zoom)> OnZoomPicked;
    std::function<void(float x, float zoom, float y)> OnCameraChanged;
    std::function<int()> GameScene;
    std::function<void(int session, float zoom)> OnRenderZoomNeeded;
    std::function<void(const GbaExpandArea& area)> OnGbaAreaNeeded;
};

class WideCameraController
{
public:
    // frames a narrower render zoom has to be ready for before it's asked for
    static constexpr int SHRINK_FRAMES = 6;

    explicit WideCameraController(WideCameraCallbacks callbacks = {});

    // whether the camera is on for the shown layout, so the input that drives it is worth sending
    bool IsEnabled();

    // A new session starts over; settings of none switch the camera off; a settings change drops held input.
    void SetState(const WideCameraState& state);
    // SetState within the current session, keeping the start zoom or with a new one
    void SetSettings(const std::optional<WideCameraSettings>& settings);
    void SetSettings(const std::optional<WideCameraSettings>& settings, float startZoom);

    void SetScriptRequest(const WideCameraRequest& request);
    void SetScreensSwapped(bool swapped);
    // the right stick's X and Y (-1 to 1, right and down are positive) and whether the left stick is pushed
    void OnSticks(float rightX, float rightY, bool isLeftStickPushed);
    // a D-pad direction went down or up, which counts as the player moving
    void OnKey(WideCameraDirection direction, bool isPressed);
    // a Camera Zoom press: the next zoom step, or 1x after the widest
    void OnZoomPress();
    // A touch on the wide screen: drag as a fraction of picture width and height, and pinch scale.
    void OnTouchMove(float dragFraction, float pinchScale, float dragFractionY = 0);
    void SetTouching(bool touching);
    // forgets the sticks, the D-pad and a touch, for when their releases won't come (a menu opened over the game, the window lost focus)
    void ReleaseHeldInput();

    // Moves the camera for a presented frame and returns its window; the shown frame excludes the sun guard, and the offsets say how far
    // off center the core drew it.
    std::optional<WideWindow> OnFrame(int64_t nowNanos, int frameWidth, int frameMargin, int topWingLines,
        const MelonDSAndroid::FrameGuard& frameGuard = {}, int frameOffsetX = 0, int frameOffsetY = 0);

private:
    void ApplySettings(const std::optional<WideCameraSettings>& newSettings);
    void ClearHeldInput();
    std::optional<float> UpdateRenderZoom(const WideCameraSettings& currentSettings, int frameWidth);

    const WideCameraCallbacks Callbacks;

    // guards everything below down to Input; the UI, Lua and present threads all come through it
    std::mutex Lock;
    WideCamera Camera;
    int Session = 0;
    std::optional<WideCameraSettings> Settings;
    float StartZoom = 1;
    WideCameraRequest Request;
    bool AreScreensSwapped = false;
    float StickX = 0;
    float StickY = 0;
    bool LeftStickMoving = false;
    // one bit per WideCameraDirection held
    uint8_t HeldDirections = 0;
    int ZoomPresses = 0;
    float DragFraction = 0;
    float DragFractionY = 0;
    float PinchScale = 1;
    bool IsTouching = false;
    int64_t LastFrameNanos = 0;
    // the render zoom last asked for, NaN until the camera's first frame in this session and settings, so it's always asked for once
    float RenderZoom = std::numeric_limits<float>::quiet_NaN();
    // frames in a row a narrower render zoom has been ready to ask for
    int ShrinkFrames = 0;
    // what the core draws for a GBA game's camera
    GbaExpandAreaPlanner AreaPlanner;
    // reused for every frame
    WideCameraInput Input;

    // Present thread only; NaN until the first frame so scripts are always told where the camera is.
    float SentX = std::numeric_limits<float>::quiet_NaN();
    float SentZoom = std::numeric_limits<float>::quiet_NaN();
    float SentY = std::numeric_limits<float>::quiet_NaN();
};

}
