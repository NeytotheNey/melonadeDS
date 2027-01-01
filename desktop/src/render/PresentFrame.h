// What the presentation reads of a frame, plus the Lua screen effects.
#pragma once

#include <algorithm>
#include <array>
#include <optional>

#include "PlatformOGL.h"
#include "camera/WideCamera.h"
#include "renderer/SunGuard.h"
#include "types.h"

struct Frame;

namespace Frontend
{

// PresentFrameWrapper.kt's OVERLAY_SCREEN_TOP and OVERLAY_SCREEN_BOTTOM (FrameView::OverlayScreens' and FilterOutput::ScreensToDeband's bits)
constexpr int OVERLAY_SCREEN_TOP = 1;
constexpr int OVERLAY_SCREEN_BOTTOM = 2;

// a Frame (renderer/FrameQueue.h) as the presenter draws it; Texture 0 is no frame (the app's isValidFrame false)
struct FrameView
{
    GLuint Texture = 0;
    // the texture's size in texels
    int Width = 0, Height = 0;
    // the top screen's width in game pixels (wider than its own with WideMelon or EXPAND), and its margin rows above and below
    int TopWidth = 256, TopMargin = 0;
    // A one-screen frame's own rows (a GBA game's: one TopWidth x OneScreenHeight screen and its margin rows fill the texture), 0 for the DS's two
    int OneScreenHeight = 0;
    // how far the frame's middle without the guard band is right of and below the game's own screen's, in game pixels (Frame::viewOffsetX)
    int ViewOffsetX = 0, ViewOffsetY = 0;
    // The sun guard band: rendered and filtered but not shown.
    MelonDSAndroid::FrameGuard TopGuard {};
    // GPU::Comp1x: the halves the compositor drew at 1x (bit 0 the top one), the frame's scale and the scale they were drawn at
    int HalvesAt1x = 0, Scale = 1, HalfScale = 1;
    // the frame queue's sequence, so a frame presented again isn't filtered again (0: none)
    melonDS::u64 Sequence = 0;
    // the top screen half's depth (Frame::depthTexture, GL_RGBA8), 0 when the frame has none
    GLuint DepthTexture = 0;
    // Frame::isDepthPending: the frame has none, but later ones get it
    bool DepthPending = false;
    std::array<float, 16> DepthProjection {};
    std::array<float, 4> DepthViewport {};
    bool DepthCameraValid = false;
    // Depth of field focus: 0 to 1 as DepthTexture holds it, negative for none.
    float DepthFocus = -1.f;
    // the DS top screen's lines with 3D wings (Frame::topWingLines), for the WideMelon camera
    int TopWingLines = 0;
    // The camera window for this present, set once per frame so every window shows the same; none without it.
    std::optional<WideWindow> Window;
    // The frame's Lua drawings texture and a bit mask of screens that have some (bit 0 top, bit 1 bottom).
    GLuint OverlayTexture = 0;
    int OverlayScreens = 0;

    bool IsValid() const { return Texture != 0; }
    // the game's own columns and rows of the top screen
    CameraScreen NativeScreen() const { return OneScreenHeight > 0 ? GBA_CAMERA_SCREEN : CameraScreen(); }
    // the top screen's half of the frame in game pixels (its own rows plus the margin on both sides), and the whole frame's; the same in a one-screen frame
    int TopScreenHeight() const { return (OneScreenHeight > 0 ? OneScreenHeight : 192) + 2 * TopMargin; }
    int FrameHeight() const { return OneScreenHeight > 0 ? TopScreenHeight() : TopScreenHeight() + 2 + 192; }
    // TopGuard and what is off center for a camera that looks around, so its middle is the native screens' (FrameGuard.centering)
    MelonDSAndroid::FrameGuard NativeGuard() const
    {
        // a GBA game has no second screen or effect that goes by its middle
        if (OneScreenHeight > 0)
            return TopGuard;
        return {TopGuard.left + std::max(0, -2 * ViewOffsetX), TopGuard.right + std::max(0, 2 * ViewOffsetX),
            TopGuard.top + std::max(0, -2 * ViewOffsetY), TopGuard.bottom + std::max(0, 2 * ViewOffsetY)};
    }
    // what isn't shown: without a camera's window a frame drawn off center shows its centered part
    MelonDSAndroid::FrameGuard ShownGuard() const { return Window ? TopGuard : NativeGuard(); }
    // the top screen's shown width and margin rows
    int ShownTopWidth() const { return TopWidth - ShownGuard().left - ShownGuard().right; }
    int ShownTopMargin() const { return TopMargin - (ShownGuard().top + ShownGuard().bottom) / 2; }
    // what the screens show of the top half, in its columns and rows: the camera's window, or without one the game's own rows in all shown columns
    float ShownLeft() const { return ShownGuard().left + (Window ? Window->X : 0.f); }
    float ShownRight() const { return ShownLeft() + (Window ? Window->Width : (float)ShownTopWidth()); }
    float ShownTop() const { return ShownGuard().top + (Window ? Window->Y : (float)ShownTopMargin()); }
    float ShownBottom() const { return ShownTop() + (Window ? Window->Height : (float)NativeScreen().Height); }
    // the width and margin rows a camera's window is of: the guard band left out
    int UnguardedWidth() const { return TopWidth - TopGuard.left - TopGuard.right; }
    int UnguardedMargin() const { return TopMargin - (TopGuard.top + TopGuard.bottom) / 2; }
    // the frame's columns left of the native screens and the top half's rows above DS line 0; negative where EXPAND's camera cuts the screen off
    int NativeLeft() const { return TopGuard.left + (UnguardedWidth() - NativeScreen().Width) / 2 - ViewOffsetX; }
    int NativeTop() const { return TopGuard.top + UnguardedMargin() - ViewOffsetY; }

    static FrameView Of(const Frame& frame);
};

// TiltShift.kt: blur outside a sharp band, with a saturation and contrast boost.
struct TiltShift
{
    float Top = 0, Bottom = 0, Center = 0.5f, Width = 0, Radius = 0;
    float Saturation = 1, Contrast = 1;
    std::optional<float> Color;

    bool operator==(const TiltShift&) const = default;

    // where the sharp band starts and ends, as fractions of the screen's height from its top
    float BandTop() const { return std::max(Center - Width / 2.f, 0.f); }
    float BandBottom() const { return std::min(Center + Width / 2.f, 1.f); }
    // the blur's radius at the screen's top and bottom edges in DS pixels, 0 when the band leaves no room for it
    float TopRadius() const { return BandTop() > 0.f ? Radius * Top : 0.f; }
    float BottomRadius() const { return BandBottom() < 1.f ? Radius * Bottom : 0.f; }
    bool HasBlur() const { return TopRadius() > 0.f || BottomRadius() > 0.f; }
    float AppliedSaturation() const { return 1.f + (Saturation - 1.f) * Color.value_or(std::max(Top, Bottom)); }
    float AppliedContrast() const { return 1.f + (Contrast - 1.f) * Color.value_or(std::max(Top, Bottom)); }
    bool HasColorBoost() const { return AppliedSaturation() != 1.f || AppliedContrast() != 1.f; }
};

// Bloom.kt: glow, vignette and haze over the top screen (parameter ranges are in the code).
struct Bloom
{
    float Strength = 0, Threshold = 0.7f, Radius = 3;
    bool OnlyThreeD = true;
    float Vignette = 0, VignetteSize = 0.6f;
    float Haze = 0;
    melonDS::u32 HazeColor = 0xDCE6F0;
    float HazeStart = 0.9968f, HazeFalloff = 0.0008f;
    bool Lights = false;
    float LightThreshold = 0.65f, LightStrength = 1;

    bool operator==(const Bloom&) const = default;

    bool HasBloom() const { return Strength > 0.f && Radius > 0.f; }
    bool HasVignette() const { return Vignette > 0.f; }
    bool HasHaze() const { return Haze > 0.f; }
    bool HasLights() const { return Lights && HasBloom(); }
    // the glow waits for the frame's depth, as it would light up the 2D until then
    bool IsGlowHeld(bool isDepthPending) const { return OnlyThreeD && isDepthPending; }
    bool IsOff() const { return !HasBloom() && !HasVignette() && !HasHaze(); }
};

// DepthOfField.kt: depth-based blur of the top screen's 3D around a focus.
struct DepthOfField
{
    float Strength = 0, Radius = 4, FocusX = 128, FocusY = 96, FocusDepth = -1, Range = 0.045f, Falloff = 0.33f;

    bool operator==(const DepthOfField&) const = default;

    bool IsOff() const { return Strength <= 0.f || Radius <= 0.f; }
    float AppliedRadius() const { return Strength * Radius; }
};

// Shade.kt: contact shadows on the top screen's 3D from unsharp masking its depth.
struct Shade
{
    float Strength = 0, Radius = 8, Range = 0.0008f;
    melonDS::u32 Color = 0x33384F;

    bool operator==(const Shade&) const = default;

    bool IsOff() const { return Strength <= 0.f || Radius <= 0.f; }
};

// Sun.kt: screen-space sun shadows from depth and camera; [Up] is kept for later character shadows.
struct Sun
{
    float Strength = 0;
    std::array<float, 3> Direction {0.50f, 0.83f, 0.26f};
    std::array<float, 3> Up {0.0006f, 0.607f, 0.794f};
    float Length = 96;
    int Steps = 64;
    float Bias = 1, Softness = 1.5f;
    melonDS::u32 Color = 0x33384F;
    float Near = 0;

    bool operator==(const Sun&) const = default;

    bool IsOff() const { return Strength <= 0.f || Steps <= 0 || Length <= 0.f; }
};

}
