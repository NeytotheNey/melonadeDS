// Widescreen and camera launch values: render width and margin, ported from WidescreenLaunch.kt.
#pragma once

#include <optional>
#include <string>

namespace Frontend
{

// The even 3D widths the core takes and its margin cap; must match the core's range.
constexpr int MIN_WIDE_VIEW_WIDTH = 256;
constexpr int MAX_WIDE_VIEW_WIDTH = 768;
constexpr int MAX_WIDE_VIEW_MARGIN = 128;
// RomModsConfig.kt: the camera's widest view when the game's config has none (or one the core doesn't take)
constexpr int DEFAULT_WIDE_CAMERA_MAX_WIDTH = 512;

// RomModsConfig.validWideViewWidth: [wideViewWidth] if the core takes it (even, 256 to 768), otherwise none
std::optional<int> ValidWideViewWidth(std::optional<int> wideViewWidth);
// WidescreenAspect.viewWidth: the even 3D view width of a ratio's key (WidescreenAspectKeys), 0 for "off" and keys it doesn't know
int WidescreenViewWidth(const std::string& aspectKey);
// RomModsConfig.getEffectiveWideViewWidth: none when off for the game, else its own width, else the widescreen_default setting's ratio
std::optional<int> EffectiveWideViewWidth(bool isOffForGame, std::optional<int> wideViewWidth, const std::string& defaultAspectKey);
// RomModsConfig.validWideCameraMaxWidth: [wideCameraMaxWidth] if the core takes it, otherwise DEFAULT_WIDE_CAMERA_MAX_WIDTH
int ValidWideCameraMaxWidth(std::optional<int> wideCameraMaxWidth);

// A session's widescreen: automatic width, shown width and the camera's widest view.
struct WidescreenLaunch
{
    int AutomaticViewWidth = 0;
    int ViewWidth = 0;
    int CameraMaxWidth = 0;
    bool CameraReturnsToCenter = true;
    bool CameraZoomsInOnText = true;

    bool IsWideSession() const { return AutomaticViewWidth > 0; }
    bool IsCameraOn() const { return IsWideSession() && CameraMaxWidth > 0; }

    // The widest the core renders at for a layout shown at [showWidth]; more than that means room to zoom out.
    int GetMaxRenderWidth(int showWidth) const;
    // Whether a layout shown at [showWidth] has a camera: with room to zoom out, or a wide one, which looks around without it too.
    bool HasCamera(int showWidth) const;
    // The width the core renders at for player zoom [zoom], rounded up to the next hotkey step.
    int GetRenderWidth(int showWidth, float zoom) const;
    // The 3D margin rows: ceil(96 * (Wr / Wd - 1)), at most MAX_WIDE_VIEW_MARGIN; 0 without a camera.
    int GetRenderMargin(int showWidth, float zoom) const;
};

// WidescreenLaunch.resolve without a picked wide layout.
WidescreenLaunch ResolveWidescreenLaunch(std::optional<int> wideViewWidth, bool wideCamera, std::optional<int> wideCameraMaxWidth,
    bool returnsToCenter, bool zoomsInOnText, bool isWideRenderer);

}
