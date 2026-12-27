// Ported layout geometry: screen rects, default layouts and variant choice; pure functions, any thread.
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "layout/LayoutModel.h"
#include "renderer/SunGuard.h"

namespace Frontend
{

// NDS.kt
constexpr int DS_SCREEN_WIDTH = 256;
constexpr int DS_SCREEN_HEIGHT = 192;
constexpr float CONSOLE_ASPECT_RATIO = (float)DS_SCREEN_WIDTH / DS_SCREEN_HEIGHT;

// The screen a camera widens: the game's own columns and rows, and the narrowest show width that has a camera (a DS one only when wide).
struct CameraScreen
{
    int Width = DS_SCREEN_WIDTH;
    int Height = DS_SCREEN_HEIGHT;
    int MinShowWidth = DS_SCREEN_WIDTH + 1;
    // the widest zoom follows the window's shape, so the player's zoom comes back once there is room for it again
    bool KeepsPlayerZoom = false;
    // the core draws the frame around the camera, so the view can leave the game's own screen, at 1x too
    bool IsDrawnAroundCamera = false;

    bool operator==(const CameraScreen&) const = default;
};
constexpr CameraScreen GBA_CAMERA_SCREEN {240, 160, 240, true, true};

// Kotlin's roundToInt (halves up)
int RoundToInt(float value);

// WideTopScreen.kt: a rect centered on [centerX] with its edges rounded (not its size), so it stays centered
IntRect BuildCenteredRect(float centerX, float top, float width, float height);
// Where a top screen at [aspectRatio] goes in [rect]: centered if wide, else grown sideways, else shortened.
IntRect GetWideTopScreenRect(const IntRect& rect, const IntRect* bottomRect, float aspectRatio, float surfaceWidth);
// the biggest [aspectRatio] rect centered in [rect], or [rect] itself when it's that shape within the tolerance
IntRect GetLetterboxedRect(const IntRect& rect, float aspectRatio);

// camera/WideCamera.h
struct WideWindow;

// Where a screen's Lua drawings go in surface pixels, and the visible part of their 256x192 area.
struct OverlayDrawing
{
    float Left = 0, Top = 0, Right = 0, Bottom = 0;
    float LeftU = 0, RightU = 1, TopV = 0, BottomV = 1;

    static OverlayDrawing Of(const IntRect& rect) { return {(float)rect.X, (float)rect.Y, (float)rect.Right(), (float)rect.Bottom()}; }
    bool operator==(const OverlayDrawing&) const = default;
};

// Where a screen's picture goes, its touch area, the drawn columns and rows, and the Lua overlay rect.
struct ScreenDrawing
{
    IntRect DrawRect, NativeRect;
    float LeftU = 0, RightU = 1;
    float TopRow = 0, BottomRow = DS_SCREEN_HEIGHT;
    OverlayDrawing Overlay;
    IntRect NativeRectAt1x;

    bool operator==(const ScreenDrawing&) const = default;
};
struct ScreensDrawing
{
    std::optional<ScreenDrawing> Top, Bottom;

    bool operator==(const ScreensDrawing&) const = default;
};

// Both screens from a [frameWidth]-wide frame; the guard band and camera window are never shown.
ScreensDrawing GetScreensDrawing(const IntRect* topScreenRect, const IntRect* bottomScreenRect, int frameWidth, bool isWideLayout,
    bool areScreensSwapped, float surfaceWidth, int frameMargin, const MelonDSAndroid::FrameGuard& frameGuard = {},
    const WideWindow* wideWindow = nullptr);

// [window] if it fits the shown frame width; null otherwise.
const WideWindow* UsableWideWindow(const WideWindow* window, int shownFrameWidth);
// How a screen at [rect] shows the camera [window]: full width, DS pixel shape, centered if short.
ScreenDrawing GetWindowedScreenDrawing(const IntRect& rect, const WideWindow& window);

// Clamps [guard] to the frame so a bad value cannot turn the shown frame inside out.
MelonDSAndroid::FrameGuard CoercedFrameGuard(const MelonDSAndroid::FrameGuard& guard, int frameWidth, int frameMargin);

// DefaultLayoutBuilder's screens for a surface with no insets; no on-screen buttons are built.
std::vector<LayoutComponent> BuildDefaultPortraitScreens(int width, int height);
std::vector<LayoutComponent> BuildDefaultLandscapeScreens(int width, int height);
LayoutComponent BuildSingleScreen(int width, int height, const char* component);
// DefaultLayoutProvider.buildDefaultLayout for a window: no folds, no second display, portrait unless it's wider than tall
UILayout BuildDefaultLayout(int width, int height);

// the variant a window gets, and how
struct PickedLayout
{
    enum class From { Exact, Scaled, Default };
    UILayout Layout;
    From Source = From::Default;
    // the variant used (an index into the list), -1 for the default layout
    int Variant = -1;
};

// Picks the variant for a window size; the rules are in desktop/README.md, Layouts.
PickedLayout PickVariant(const std::vector<LayoutEntry>& variants, int width, int height,
    const std::function<UILayout(int width, int height)>& defaults);

}
