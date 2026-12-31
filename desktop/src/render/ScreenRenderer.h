// Port of DSRenderer.kt's screen drawing, one per window; UI thread only, GL context current.
#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <string>

#include "layout/LayoutGeometry.h"
#include "render/Backgrounds.h"
#include "render/PresentFrame.h"
#include "render/ShaderLibrary.h"
#include "render/VideoFilterPipeline.h"

namespace Frontend
{

// where Draw put a screen, in the window's drawable pixels (W 0 for a screen it didn't draw)
struct Rect
{
    float X = 0, Y = 0, W = 0, H = 0;

    bool operator==(const Rect&) const = default;

    static Rect Of(const IntRect& r) { return {(float)r.X, (float)r.Y, (float)r.W, (float)r.H}; }
};

// a DS screen's place in a layout: its rect in the surface's pixels, its opacity and whether the layout puts it on top
struct ScreenPlace
{
    IntRect Rect;
    float Alpha = 1;
    bool OnTop = false;

    bool operator==(const ScreenPlace&) const = default;
};

// What DSRenderer.updateScreenAreas gets: screen rects, whether the layout is wide, whether swapped.
struct SurfaceScreens
{
    std::optional<ScreenPlace> Top, Bottom;
    bool IsWideLayout = false;
    bool AreScreensSwapped = false;
    // Desktop placements: drawn on fractional pixels, shaped for the shown frame; top shows its whole half minus the guard.
    bool AsPlaced = false;
    Rect PlacedTop, PlacedBottom;
    // the background drawn while there's no frame too (the layout editor with no game running)
    bool ShowBackgroundWithoutFrame = false;

    bool operator==(const SurfaceScreens&) const = default;
};

// the background a surface shows: Backgrounds' key (an id, a file; empty for none) and how it's placed
struct SurfaceBackground
{
    std::string Key;
    BackgroundMode Mode = BackgroundMode::FitCenter;

    bool operator==(const SurfaceBackground&) const = default;
};

class Shader;

// Where a layout's [screens] are drawn for the frame size, margin, guard and camera window.
ScreensDrawing DrawingFor(const SurfaceScreens& screens, int frameTopWidth, int frameMargin, const MelonDSAndroid::FrameGuard& frameGuard,
    float surfaceWidth, const WideWindow* wideWindow = nullptr);

// Where the screens end up in surface pixels: the top picture and the bottom's middle 256 columns.
struct ScreenRects
{
    Rect Top, Bottom;
};
ScreenRects RectsFor(const SurfaceScreens& screens, int frameTopWidth, int frameMargin, const MelonDSAndroid::FrameGuard& frameGuard,
    float surfaceWidth, const WideWindow* wideWindow = nullptr);
// a desktop placement's [rect] on whole pixels (its edges rounded), for GetWindowedScreenDrawing
IntRect RoundedRect(const Rect& rect);

// RuntimeRendererConfiguration.kt without internal resolution: filter, deband, DS and GBA colors, screen shadow.
struct RendererConfig
{
    VideoFiltering Filtering = VideoFiltering::None;
    bool Deband = false;
    bool DsScreenColors = false, GbaScreenColors = false;
    bool ScreenShadow = false;

    bool operator==(const RendererConfig&) const = default;
};

// DebandFold.kt's shouldFoldDeband: deband in the screen shader when the filter and effects allow it.
bool ShouldFoldDeband(bool isSwitchOn, bool canFilterFold, bool isLuaEffectActive, long long drawnPixels, long long frameTexels);

class ScreenRenderer
{
public:
    ScreenRenderer() = default;
    // a background decode still running is told to stop; nothing waits for it
    ~ScreenRenderer();
    ScreenRenderer(const ScreenRenderer&) = delete;
    ScreenRenderer& operator=(const ScreenRenderer&) = delete;

    // the GL objects deleted (the filter too), for before the context goes; made again on the next draw
    void Release();

    void UpdateRendererConfiguration(const RendererConfig& config);
    // where the screens go in a [surfaceW] x [surfaceH] drawable; the quads are built again only when it changes
    void UpdateScreenAreas(const SurfaceScreens& screens, int surfaceW, int surfaceH);
    // the Lua effects' programs, which all surfaces share, set before the first draw
    void SetEffectPrograms(EffectPrograms* programs) { Programs = programs; }
    // whether the last draw left out an effect whose programs are still built
    bool IsEffectPending() const { return HasPendingEffect; }
    // the background drawn while there's no frame (SurfaceScreens::ShowBackgroundWithoutFrame), set for each draw
    void SetBackgroundWithoutFrame(bool on) { BackgroundWithoutFrame = on; }
    // the backgrounds to read from, and the one to show (loaded on the next frame that needs it, as DSRenderer.setBackground)
    void SetBackgroundStore(Backgrounds* store) { Store = store; }
    void SetBackground(const SurfaceBackground& background);
    // true once per decode that ended on its worker, so a draw can upload it; a draw that never comes keeps nothing awake
    bool TakeBackgroundDecoded();
    // Runs pre-passes, clears the framebuffer, draws background and screens; [isWindowShot] waits for all that's still loaded or built.
    void DrawFrame(const FrameView& frame, const std::optional<TiltShift>& tiltShift, const std::optional<Bloom>& bloom,
        const std::optional<DepthOfField>& depthOfField, const std::optional<Shade>& shade, const std::optional<Sun>& sun,
        bool isWindowShot = false);

    // Whether a frame with a screen at 1x can use the no-filter shader (no deband or Lua blur effects).
    bool CanDrawHalvesAt1x(bool isLuaEffectOn) const;
    // GPU::OutputCap: how many times their native size the screens are shown at, at most (0 before any were placed)
    int OutputScaleNeed() const { return ScreensOutputScaleNeed; }
    // whether the filter debands, as the output cap's any-ratio rule asks (GPU::OutputCapDeband)
    bool DebandsOutput() const { return Config.Deband; }

private:
    void ApplyRendererConfiguration();
    // [isWindowOnly]: only the camera's window moved, so the shadows are filled again only if a screen's drawn rect changed
    void UpdateScreenCoordinates(bool isWindowOnly = false);
    void UpdateShadowCoordinates(const Rect* top, const Rect* bottom, float topAlpha, float bottomAlpha);
    void UpdateShader();
    void EnsureGlObjects();
    void PutQuad(const Rect& rect, float leftU, float rightU, float topV, float bottomV, float alpha);
    void PutOverlayQuad(const OverlayDrawing& overlay, float topV, float bottomV, float alpha);
    const Shader* GetOverlayShader();
    int PutShadow(int offset, const Rect& rect, float alpha);
    void UseScreenQuadShader(const Shader& shader, GLuint textureId);
    void UseScreenShader(const Shader& shader, GLuint textureId, int textureWidth, int textureHeight, const FrameView& frame);
    void SetScreenVertexAttributes(const Shader& shader);
    void RenderScreenShadows();
    void LoadBackgroundIfNeeded(bool wait);
    void StartBackgroundLoad();
    void FinishBackgroundLoad();
    void RenderBackground();
    // the setting for the frame's system
    ScreenColors WantedColors() const;
    void UpdateBackgroundPosition();

    RendererConfig Config;
    bool MustUpdateConfiguration = true;
    bool MustRebuildScreenFilter = true;

    EffectPrograms* Programs = nullptr;
    bool HasPendingEffect = false;
    std::unique_ptr<VideoFilterPipeline> ScreenFilter;
    // what ScreenFilter was built with, so it's only built again when one changes
    VideoFiltering ScreenFilterFiltering = VideoFiltering::None;
    ScreenColors ScreenFilterColors = ScreenColors::None;
    bool ScreenFilterDeband = false;
    std::unique_ptr<Shader> ShadowShader;
    bool IsShadowShaderTried = false;
    std::unique_ptr<Shader> OverlayShader;
    bool IsOverlayShaderTried = false;

    GLuint ScreensVbo = 0, ScreensVao = 0;
    GLuint ShadowsVbo = 0, ShadowsVao = 0;
    int ScreenIndices = 0;
    int ShadowIndices = 0;
    // The DS screen bit mask of each quad in draw order, followed by the Lua drawing quads.
    std::array<int, 2> ScreenQuadScreens {};
    int ScreenQuadCount = 0;
    // the screen quads: both screens and their Lua drawings (DSRenderer's MAX_SCREEN_VERTEX_FLOATS), and the shadows' 8 cells a screen
    std::array<float, 4 * 6 * 5> ScreenVertices {};
    int ScreenVertexFloats = 0;
    std::array<float, 2 * 8 * 6 * 5> ShadowVertices {};
    bool IsScreensVboAllocated = false;

    int ScreensOutputScaleNeed = 0;
    long long ScreensDrawnPixels = 0;
    // debug.melonade.debandfold, the app's default (1); the desktop has no switch for it yet
    bool IsDebandFoldOn = true;
    bool WasDebandFolded = false;

    // the frame shape the quads were built for (the last valid frame's), and the screens' places
    int FrameTopScreenWidth = 256;
    int FrameTopScreenMargin = 0;
    int FrameOneScreenHeight = 0;
    MelonDSAndroid::FrameGuard FrameTopScreenGuard {};
    // the camera's window the quads were built for (none without the camera), and the drawn rects the shadows were built for
    std::optional<WideWindow> FrameWideWindow;
    std::optional<Rect> ShadowTopRect, ShadowBottomRect;
    SurfaceScreens Screens;
    float Width = 0, Height = 0;
    // AreScreensSwapped when the quads were built, so filters keep the same screen's sides.
    bool IsBottomScreenWideInQuads = false;

    // the background: what's asked, what the texture holds (and for what surface size and mode), and whether loading it failed for that
    Backgrounds* Store = nullptr;
    SurfaceBackground Background;
    bool MustLoadBackground = false;
    bool IsBackgroundLoaded = false;
    bool IsBackgroundPositionDirty = true;
    bool IsLoadedSvg = false;
    int LoadedForWidth = 0, LoadedForHeight = 0;
    int BackgroundWidth = 0, BackgroundHeight = 0;
    GLuint BackgroundTexture = 0, BackgroundVbo = 0, BackgroundVao = 0;
    // A background decode on a worker; dropping it sets Cancel and never waits; UI thread.
    struct BackgroundLoad
    {
        SurfaceBackground For;
        int Width = 0, Height = 0;
        std::shared_ptr<BackgroundJob> Job;
        bool Taken = false;
    };
    std::optional<BackgroundLoad> Loading;
    void DropBackgroundLoad();
    // the background asked for couldn't be shown: not tried again for a new size, only when it's asked for again
    bool BackgroundFailed = false;
    bool BackgroundWithoutFrame = false;
    std::unique_ptr<Shader> BackgroundShader;
    bool IsBackgroundShaderTried = false;
    GLint MaxTextureSize = 0;
};

}
