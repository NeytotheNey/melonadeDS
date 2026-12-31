// Draws a frame's screens from FrameQueue into the current framebuffer and reads frames back.
#pragma once

#include <optional>
#include <vector>

#include "PlatformOGL.h"
#include "render/EffectPrograms.h"
#include "render/PresentFrame.h"
#include "render/ScreenRenderer.h"
#include "types.h"

namespace Frontend
{

// The desktop's own screen arrangements: both (vertical or horizontal) or one screen.
enum class Layout { Vertical, Horizontal, TopOnly, BottomOnly, Count };

// Fit modes: aspect fit, whole-multiple fit (aspect fit if 1x does not fit), or stretch.
enum class Fit { Aspect, Integer, Stretch, Count };


class EffectBuildThread;

class Presenter
{
public:
    // [effectBuilds] builds the Lua effects' programs
    explicit Presenter(EffectBuildThread& effectBuilds);

    // the windows that draw (the main one, and the second one when detached)
    static constexpr int SURFACE_COUNT = 2;

    bool Init(bool desktopGL);
    void Free();

    // Filter settings every window draws with, from the next Draw on.
    void SetRendererConfig(const RendererConfig& config)
    {
        Config = config;
        for (ScreenRenderer& surface : Surfaces)
            surface.UpdateRendererConfiguration(config);
    }
    const RendererConfig& GetRendererConfig() const { return Config; }
    // the Lua tilt-shift over the top screen (none by default; --tilt-shift for tests until the scripts drive it)
    void SetTiltShift(const std::optional<TiltShift>& tiltShift) { CurrentTiltShift = tiltShift; }
    // the Lua bloom and vignette over the top screen (none by default; --bloom for tests until the scripts drive them)
    void SetBloom(const std::optional<Bloom>& bloom) { CurrentBloom = bloom; }
    // the Lua depth of field over the top screen (none by default; --dof for tests), drawn on frames that have depth
    void SetDepthOfField(const std::optional<DepthOfField>& depthOfField) { CurrentDepthOfField = depthOfField; }
    // the Lua shading over the top screen (none by default; --shade for tests), drawn on frames that have depth
    void SetShade(const std::optional<Shade>& shade) { CurrentShade = shade; }
    // the Lua sun shadows over the top screen (none by default; --sun for tests), drawn on frames that have depth and a depth camera
    void SetSun(const std::optional<Sun>& sun) { CurrentSun = sun; }

    // Screen rects for [layout] in a windowW x windowH drawable; [swap] trades the screens' places.
    static ScreenRects Place(const FrameView& frame, int windowW, int windowH, Layout layout, Fit fit = Fit::Aspect, bool swap = false);

    // the backgrounds the surfaces read their layouts' from
    void SetBackgrounds(Backgrounds* backgrounds)
    {
        for (ScreenRenderer& surface : Surfaces)
            surface.SetBackgroundStore(backgrounds);
    }

    // true once per window background decode that ended, so the next Draw can upload it
    bool TakeBackgroundDecoded()
    {
        bool taken = false;
        for (ScreenRenderer& surface : Surfaces)
            taken |= surface.TakeBackgroundDecoded();
        return taken;
    }

    // Clears the window to black and draws [frame] through [surface]'s ScreenRenderer.
    ScreenRects Draw(const FrameView& frame, int windowW, int windowH, const SurfaceScreens& screens, const SurfaceBackground& background,
        int surface = 0, bool isWindowShot = false);

    // whether the last draw of one of the first [surfaces] windows left out an effect whose programs are still built
    bool IsEffectPending(int surfaces) const;
    // Asks the first [surfaces] windows whether 1x draws as is, how big screens show and whether debanded.
    bool CanDrawHalvesAt1x(int surfaces) const;
    int OutputScaleNeed(int surfaces) const;
    bool DebandsOutput() const { return Config.Deband; }

    // Reads a frame back as top-first RGBA at the internal size; [withDrawings] blends Lua drawings.
    bool ReadFrame(const FrameView& frame, std::vector<melonDS::u8>& pixels, int& width, int& height, bool withDrawings = false);

    // Both screens' native 256 x 192, the top one first, as top-first RGBA 256 x 384 times at most [maxScale], scaled down on the GPU;
    // not for a one-screen frame, whose core has the picture (GbaCore::copyScreen).
    bool ReadScreens(const FrameView& frame, int maxScale, std::vector<melonDS::u8>& pixels, int& width, int& height, bool withDrawings = false);

    // the touch cursor at x,y (the current window's drawable pixels, y down), [radius] pixels, filled while [pressed]
    void DrawCursor(float x, float y, float radius, bool pressed, int windowW, int windowH);

private:
    RendererConfig Config;
    std::optional<TiltShift> CurrentTiltShift;
    std::optional<Bloom> CurrentBloom;
    std::optional<DepthOfField> CurrentDepthOfField;
    std::optional<Shade> CurrentShade;
    std::optional<Sun> CurrentSun;
    EffectPrograms Programs;
    ScreenRenderer Surfaces[SURFACE_COUNT];

    GLuint CursorProgram = 0;
    GLint CursorRectLoc = -1, CursorStateLoc = -1;
    bool CursorFailed = false;
    // the cursor's vertex array (no attributes: its quad comes from gl_VertexID)
    GLuint VertexArray = 0;
    // null in an ES context, which has neither
    PFNGLCLIPCONTROLEXTPROC ClipControl = nullptr;
    PFNGLPOLYGONMODENVPROC PolygonMode = nullptr;
    GLuint ReadFB = 0;
};

// writes RGBA rows (top row first) as a 24-bit BMP
bool WriteBMP(const char* path, const std::vector<melonDS::u8>& pixels, int width, int height);

}
