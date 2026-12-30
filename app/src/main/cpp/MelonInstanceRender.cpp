#include <algorithm>
#include <cmath>
#include <memory>
#include "GPU3D_Compute.h"
#include "GPU3D_OpenGL.h"
#include "GPU3D_Vulkan.h"
#include "FrontendContext.h"
// Shadow2D::MaxSharpAffineScale for the "Sharper rotated 2D" setting, and Shadow2DRecorder::AffineDebug for debug.melonade.gpu2daffine
#include "GPU_Shadow2D.h"
#include "MelonInstance.h"
#include "MelonInstanceInternal.h"
#include "Platform.h"
#include "debug/DebugLog.h"

using namespace std;
using namespace melonDS;
using namespace melonDS::Platform;

namespace MelonDSAndroid
{

// Frames a lower sun guard band must hold before the render view shrinks (3 s of game time).
const int SUN_GUARD_HOLD_FRAMES = 180;
// debug.melonade.dynres 2: the paced frames between flips of the scale (MelonInstance::runDynamicRes), 5 s.
const int DYNRES_FLIP_FRAMES = 300;
// Depth focus easing: how far it moves per scene and how many frames it holds once none is drawn.
const float DEPTH_FOCUS_EASE = 0.35f;
const int DEPTH_FOCUS_HOLD_FRAMES = 8;
// View distance of a depth value (W-buffered or via the projection's depth rows); negative without a camera.
static double depthDistance(double value, bool wbuffer, const std::array<float, 16>& proj)
{
    if (wbuffer)
        return value / 4096.0;
    double ndc = (value - 0x7FFE00) / 8388608.0;
    double denominator = proj[10] - ndc * proj[11];
    if (std::abs(denominator) < 1e-9)
        return -1.0;
    double distance = (proj[14] - ndc * proj[15]) / denominator;
    return std::isfinite(distance) && distance > 0.0 ? distance : -1.0;
}

static double distanceDepth(double distance, bool wbuffer, const std::array<float, 16>& proj)
{
    if (wbuffer)
        return distance * 4096.0;
    double denominator = proj[15] - distance * proj[11];
    if (std::abs(denominator) < 1e-9)
        return -1.0;
    return (proj[14] - distance * proj[10]) / denominator * 8388608.0 + 0x7FFE00;
}

void MelonInstance::updateSunGuard()
{
    // Only OpenGL and Vulkan have a guard band, the other renderers' view drops it at once
    if (currentRenderer != Renderer::OpenGl && currentRenderer != Renderer::Vulkan)
    {
        sunGuard = {};
        pendingSunGuard = {};
        pendingSunGuardFrames = {};
        return;
    }
    // The newest script's sun request, else the frontend's, only while on; the script value lags one frame.
    std::optional<int> scriptGuard = luaEngine.sunGuard();
    int guard = scriptGuard ? *scriptGuard : (frontendSun.On ? frontendSunGuard : 0);
    // Shrunk above 4x by the renderer scale, so the band follows a settings change a frame later via the hold.
    Renderer3D& renderer = nds->GPU.GetRenderer3D();
    int scale;
#ifdef VKRENDERER_ENABLED
    if (currentRenderer == Renderer::Vulkan)
        scale = static_cast<VulkanRenderer&>(renderer).GetScaleFactor();
    else
#endif
        scale = static_cast<GLRenderer&>(renderer).GetScaleFactor();
    guard = sunGuardForScale(guard, scale);
    // The sides that sun's march can leave the shown screen through, all four until a scene had a camera
    SunGuardSides sides;
    if (guard > 0 && hasSunCamera && !isSunGuardOnAllSides)
    {
        SunShadows sun = luaEngine.sunShadows();
        sides = pickSunGuardSides(sun.On ? sun.Direction : frontendSun.Direction, sunCameraProjection, sunCameraViewport, shownView.width, shownView.margin,
                                  shownView.shiftX, shownView.shiftY);
    }
    const FrameGuard wanted { sides.left ? guard : 0, sides.right ? guard : 0, sides.top ? guard : 0, sides.bottom ? guard : 0 };

    // Each side on its own
    static constexpr int FrameGuard::* SIDES[] = { &FrameGuard::left, &FrameGuard::right, &FrameGuard::top, &FrameGuard::bottom };
    for (int i = 0; i < 4; i++)
    {
        int FrameGuard::* side = SIDES[i];
        if (wanted.*side >= sunGuard.*side)
        {
            sunGuard.*side = wanted.*side;
            pendingSunGuard.*side = wanted.*side;
            pendingSunGuardFrames[i] = 0;
            continue;
        }
        if (wanted.*side != pendingSunGuard.*side)
        {
            pendingSunGuard.*side = wanted.*side;
            pendingSunGuardFrames[i] = 0;
        }
        if (++pendingSunGuardFrames[i] >= SUN_GUARD_HOLD_FRAMES)
            sunGuard.*side = wanted.*side;
    }
}

void MelonInstance::updateLookView()
{
    const int width = WideMelon::SanitizeWidth(wideViewWidth);
    const int margin = WideMelon::SanitizeMargin(wideViewMargin, width);
    // Only for the GPU renderers, and a view that didn't fit the GPU would lose its size
    bool isAvailable = nds->GPU.WideY && width > WideMelon::NativeWidth;
    if (currentRenderer == Renderer::OpenGl)
    {
        // The widest, as the sun's guard band goes around it
        isAvailable = isAvailable && static_cast<GLRenderer&>(nds->GPU.GetRenderer3D()).FitsWidestView();
    }
    else if (currentRenderer == Renderer::Compute)
    {
        const SunGuardView biggest = LookView::biggest(width, margin);
        isAvailable = isAvailable && static_cast<ComputeRenderer&>(nds->GPU.GetRenderer3D()).FitsView(biggest.width, biggest.margin);
    }
#ifdef VKRENDERER_ENABLED
    else if (currentRenderer == Renderer::Vulkan)
    {
        // As OpenGL
        isAvailable = isAvailable && static_cast<VulkanRenderer&>(nds->GPU.GetRenderer3D()).FitsWidestView();
    }
#endif
    else
    {
        isAvailable = false;
    }
#ifdef MELONADE_DEBUG_OVERRIDES
    isAvailable = isAvailable && debugOverrides.wideLook != 0;
#endif
    const LookLimits limits = wideMapLimits.value_or(LookLimits {});
    lookLimits.store(isAvailable ? packLookLimits(limits) : 0, std::memory_order_relaxed);
    if (!isAvailable)
        lookView = {};
    const LookBand band = isAvailable ? unpackLookBand(requestedLookBand.load(std::memory_order_relaxed)) : LookBand {};
    const SunGuardView view = lookView.update(width, margin, band, limits);
    const bool wasLookViewShown = isLookViewShown;
    isLookViewShown = view != SunGuardView { width, margin, 0, 0, {} };
    // Debug: a line for each change of the view
    if (view != shownView && (isLookViewShown || wasLookViewShown))
        LOG_INFO(LOG_TAG_DEBUG, "WIDELOOK view %d margin %d shift %d,%d (centered %d margin %d)", view.width, view.margin, view.shiftX, view.shiftY, width, margin);
    shownView = view;
}

void MelonInstance::updateRenderView()
{
    int shownWidth = WideMelon::SanitizeWidth(wideViewWidth);
    int shownMargin = WideMelon::SanitizeMargin(wideViewMargin, shownWidth);
    const SunGuardView centered { shownWidth, shownMargin, 0, 0, {} };
    SunGuardView next = sunGuardView(shownView.width, shownView.margin, sunGuard, shownView.shiftX, shownView.shiftY);
    SunGuardView view = next;
    bool hasGuardBand = currentRenderer == Renderer::OpenGl || currentRenderer == Renderer::Vulkan;
    // A view that moves would grow with each step of this, and getFrameCrop cuts off what its frames don't have
    if (hasGuardBand && !isLookViewShown && (next.guard != FrameGuard {} || renderViewGuard != FrameGuard {}))
    {
        const GPU3D& gpu3d = nds->GPU.GPU3D;
        SunGuardView drawn { gpu3d.RenderViewWidth, gpu3d.RenderViewMargin, gpu3d.RenderViewShiftX - debugViewShiftX,
                             gpu3d.RenderViewShiftY - debugViewShiftY, {} };
        SunGuardView building { gpu3d.GetViewWidth(), gpu3d.GetViewMargin(), gpu3d.GetViewShiftX() - debugViewShiftX,
                                gpu3d.GetViewShiftY() - debugViewShiftY, {} };
        view = sunGuardStep(drawn, building, next);
    }
    int width = wideViewWidth;
    int margin = wideViewMargin;
    if (view != centered)
    {
        width = view.width;
        margin = view.margin;
    }
    // Debug: a line for each change of the band
    if (view.guard != renderViewGuard)
    {
        LOG_INFO(LOG_TAG_DEBUG, "SUNGUARD %d %d %d %d: view %d margin %d shift %d,%d (shown %d margin %d)", view.guard.left, view.guard.right,
                 view.guard.top, view.guard.bottom, width, margin, view.shiftX, view.shiftY, shownWidth, shownMargin);
    }
    bool isViewChanged = width != renderViewWidth || margin != renderViewMargin;
    renderViewWidth = width;
    renderViewMargin = margin;
    renderViewShiftX = view.shiftX;
    renderViewShiftY = view.shiftY;
    renderViewGuard = view.guard;
    // Only an existing GPU renderer needs telling, since updateRenderer() applies the view to a new one.
    if (isRenderConfigurationDirty)
        return;
    if (currentRenderer == Renderer::OpenGl)
    {
        auto& glRenderer = static_cast<GLRenderer&>(nds->GPU.GetRenderer3D());
        if (isViewChanged)
        {
            runGl(GLThread::Reason_Target, [&]()
            {
                glRenderer.SetViewWidth(renderViewWidth);
                glRenderer.SetViewMargin(renderViewMargin);
            });
        }
        // Every frame, as it only clamps
        glRenderer.SetViewShift(renderViewShiftX + debugViewShiftX, renderViewShiftY + debugViewShiftY);
        // Also when only the guard changed, as the same render then crops differently
        noteRenderView(renderViewGuard);
    }
    else if (currentRenderer == Renderer::Compute)
    {
        auto& computeRenderer = static_cast<ComputeRenderer&>(nds->GPU.GetRenderer3D());
        if (isViewChanged)
        {
            computeRenderer.SetViewWidth(renderViewWidth);
            computeRenderer.SetViewMargin(renderViewMargin);
        }
        computeRenderer.SetViewShift(renderViewShiftX + debugViewShiftX, renderViewShiftY + debugViewShiftY);
        noteRenderView(renderViewGuard);
    }
#ifdef VKRENDERER_ENABLED
    else if (currentRenderer == Renderer::Vulkan)
    {
        // As OpenGL
        auto& vulkanRenderer = static_cast<VulkanRenderer&>(nds->GPU.GetRenderer3D());
        if (isViewChanged)
        {
            vulkanRenderer.SetViewWidth(renderViewWidth);
            vulkanRenderer.SetViewMargin(renderViewMargin);
        }
        vulkanRenderer.SetViewShift(renderViewShiftX + debugViewShiftX, renderViewShiftY + debugViewShiftY);
        noteRenderView(renderViewGuard);
    }
#endif
}

void MelonInstance::noteRenderView(const FrameGuard& guard)
{
    const Renderer3D& renderer = nds->GPU.GetRenderer3D();
    RenderViewNote note { renderer.GetViewWidth(), renderer.GetViewMargin(), renderer.GetViewShiftX(), renderer.GetViewShiftY(), guard };
    int size = (int) renderViewNotes.size();
    if (renderViewNoteCount > 0)
    {
        const RenderViewNote& newest = renderViewNotes[(renderViewNoteNext + size - 1) % size];
        if (newest.width == note.width && newest.margin == note.margin && newest.shiftX == note.shiftX && newest.shiftY == note.shiftY
            && newest.guard == note.guard)
            return;
    }
    renderViewNotes[renderViewNoteNext] = note;
    renderViewNoteNext = (renderViewNoteNext + 1) % size;
    renderViewNoteCount = std::min(renderViewNoteCount + 1, size);
}

const FrameGuard* MelonInstance::findNotedGuard(int width, int margin, int shiftX, int shiftY) const
{
    int size = (int) renderViewNotes.size();
    for (int i = 1; i <= renderViewNoteCount; i++)
    {
        const RenderViewNote& note = renderViewNotes[(renderViewNoteNext + size - i) % size];
        if (note.width == width && note.margin == margin && note.shiftX == shiftX && note.shiftY == shiftY)
            return &note.guard;
    }
    return nullptr;
}

FrameCrop MelonInstance::getFrameCrop()
{
    const Renderer3D& renderer = nds->GPU.GetRenderer3D();
    const GPU3D& gpu3d = nds->GPU.GPU3D;
    const SunGuardView target { renderer.GetOutputWidth(), renderer.GetOutputMargin(), renderer.GetOutputShiftX(), renderer.GetOutputShiftY(), {} };
    // Wings from a map of the game's own are drawn into all of the targets, and such a game may never have had polygons for this view,
    // not even on a screen without a map
    const SunGuardView drawn = isWideMapGame ? target
        : SunGuardView { gpu3d.RenderViewWidth, gpu3d.RenderViewMargin, gpu3d.RenderViewShiftX, gpu3d.RenderViewShiftY, {} };
    const SunGuardView asked { renderer.GetViewWidth(), renderer.GetViewMargin(), renderer.GetViewShiftX(), renderer.GetViewShiftY(), {} };
    const std::array<SunGuardView, 2> earlierViews = lastDrawnViews;
    lastDrawnViews = { drawn, earlierViews[0] };
    framesSinceScreenSwap = nds->GPU.ScreenSwap != wasScreenSwapped ? 0 : std::min(framesSinceScreenSwap + 1, (int) earlierViews.size() + 1);
    wasScreenSwapped = nds->GPU.ScreenSwap;

    // Back in the middle this lasts until the frames are too
    isLookingAround = isLookViewShown || (isLookingAround && (target != asked || drawn != asked || earlierViews[0] != asked || earlierViews[1] != asked));
    if (!isLookingAround)
    {
        // A view no note has (the renderer fell back to another) gets the least guard its shift needs
        const FrameGuard* noted = findNotedGuard(target.width, target.margin, target.shiftX, target.shiftY);
        return { frameGuardFor(target.width, target.margin, target.shiftX, target.shiftY, noted) };
    }
    SunGuardView shown = drawn;
    if (const FrameGuard* noted = findNotedGuard(drawn.width, drawn.margin, drawn.shiftX, drawn.shiftY))
        shown.guard = *noted;
    // With 3D on both screens in turn, the top one's wings can be from up to two frames ago (GLCompositor's wing hold)
    if (framesSinceScreenSwap <= (int) earlierViews.size())
    {
        for (const SunGuardView& earlier : earlierViews)
            shown = viewOverlap(shown, earlier);
    }
    return lookCrop(target, shown);
}

float MelonInstance::updateDepthFocus(const melonDS::DepthCamera& camera)
{
    const melonDS::DepthFocus& focus = camera.Focus;
    double target = focus.Found ? depthDistance(focus.Depth, focus.WBuffer, camera.Proj) : -1.0;
    if (target <= 0.0)
    {
        // Held for a door's first frames, which don't draw the player yet; longer, the camera may have moved without her
        focusMissingFrames = std::min(focusMissingFrames + 1, DEPTH_FOCUS_HOLD_FRAMES + 1);
        if (focusMissingFrames > DEPTH_FOCUS_HOLD_FRAMES)
            focusDistance = -1.0f;
    }
    else
    {
        // Ease the view distance per scene; take a new one as is after the hold ran out or a W-buffer change.
        if (focus.Scene != focusScene)
        {
            bool snap = focusDistance < 0.0f || focus.WBuffer != isFocusWBuffer;
            focusDistance = snap ? (float) target : focusDistance + ((float) target - focusDistance) * DEPTH_FOCUS_EASE;
            isFocusWBuffer = focus.WBuffer;
            focusScene = focus.Scene;
        }
        focusMissingFrames = 0;
    }
    if (focusDistance < 0.0f)
        return NO_DEPTH_FOCUS;

    // As this frame's depth holds it, which a held focus from a scene with another buffer still maps onto
    double value = distanceDepth(focusDistance, focus.WBuffer, camera.Proj);
    if (!std::isfinite(value) || value <= 0.0)
        return NO_DEPTH_FOCUS;
    return (float) (std::clamp(value, 1.0, 16777214.0) / 16777215.0);
}

// Null when Vulkan can't run here or isn't built in
static std::unique_ptr<Renderer3D> createVulkanRenderer(bool highPriority)
{
#ifdef VKRENDERER_ENABLED
    return VulkanRenderer::New(highPriority);
#else
    return nullptr;
#endif
}

void MelonInstance::checkVulkanFailure()
{
#ifdef VKRENDERER_ENABLED
    if (currentRenderer != Renderer::Vulkan)
        return;
    const auto& vulkanRenderer = static_cast<const VulkanRenderer&>(nds->GPU.GetRenderer3D());
    if (!vulkanRenderer.HasFailed())
        return;
    hasVulkanFailed = true;
    wasVulkanRunning = true;
    unreportedVulkanFailure = vulkanRenderer.GetFailure();
    isRenderConfigurationDirty = true;
#endif
}

void MelonInstance::reportVulkanFailure()
{
    if (!unreportedVulkanFailure)
        return;
    // False when OpenGL failed as well and software draws
    bool isOpenGlUsed = currentRenderer == Renderer::OpenGl;
    Platform::Log(Platform::LogLevel::Error, "Vulkan failed (%s), using the %s renderer\n", unreportedVulkanFailure, isOpenGlUsed ? "OpenGL" : "software");
    unreportedVulkanFailure = nullptr;
    if (frontendContext.eventMessenger)
        frontendContext.eventMessenger->onVulkanFailed(wasVulkanRunning, isOpenGlUsed);
}

void MelonInstance::savePipelineCache()
{
#ifdef VKRENDERER_ENABLED
    if (currentRenderer == Renderer::Vulkan)
        static_cast<VulkanRenderer&>(nds->GPU.GetRenderer3D()).SavePipelineCache();
#endif
}

void MelonInstance::updateRenderer()
{
    // One configuration for all of this, as the renderer it asks for decides the type of its render settings
    std::shared_ptr<EmulatorConfiguration> configuration = loadConfiguration(currentConfiguration);
    Renderer newRenderer = configuration->renderer;

    if (newRenderer != Renderer::Vulkan)
    {
        // Also a failure not told yet, as another renderer was asked for in the same frame
        hasVulkanFailed = false;
        unreportedVulkanFailure = nullptr;
    }
    // Made before the switch below, so a game that already runs on OpenGL keeps its renderer when this fails
    std::unique_ptr<Renderer3D> vulkanRenderer;
    if (newRenderer == Renderer::Vulkan && currentRenderer != Renderer::Vulkan && !hasVulkanFailed)
    {
        vulkanRenderer = createVulkanRenderer(nds->GPU.VKPriority);
        if (!vulkanRenderer)
        {
            hasVulkanFailed = true;
            wasVulkanRunning = false;
            unreportedVulkanFailure = "it didn't start";
        }
    }
    if (hasVulkanFailed)
        newRenderer = Renderer::OpenGl;

    // A renderer that failed is only tried again once something else was asked for in between
    if (failedRenderer && *failedRenderer != newRenderer)
        failedRenderer.reset();

    // SporkGL is a compute renderer mode, so set it before the new renderer's Reset to get its programs on the first batch.
    int sporkGL = newRenderer == Renderer::Compute && static_cast<ComputeRenderSettings&>(*configuration->renderSettings).sporkGL ? 1 : 0;
#ifdef MELONADE_DEBUG_OVERRIDES
    if (debugOverrides.sporkGL >= 0)
        sporkGL = debugOverrides.sporkGL;
#endif
    nds->GPU.SporkGL = sporkGL;
    // Every renderer gets it through the polygons' depth from the next scene; set before Reset so Compute's first batch has it.
    nds->GPU.PreciseDepth = configuration->preciseDepth;

    bool isNewRenderer = newRenderer != currentRenderer && !failedRenderer;
    if (isNewRenderer)
    {
        std::unique_ptr<Renderer3D> renderer;
        switch (newRenderer)
        {
            case Renderer::Software:
                renderer = std::make_unique<SoftRenderer>();
                break;
            case Renderer::OpenGl:
                renderer = GLRenderer::New();
                break;
            case Renderer::Compute:
                renderer = ComputeRenderer::New();
                break;
            case Renderer::Vulkan:
                renderer = std::move(vulkanRenderer);
                break;
            default: __builtin_unreachable();
        }
        // New() returns nullptr on GL failure and the core falls back to software, so track it and do not retry.
        if (!renderer && newRenderer != Renderer::Software)
        {
            Platform::Log(Platform::LogLevel::Error, "Failed to create the %s renderer, using the software renderer\n", newRenderer == Renderer::OpenGl ? "OpenGL" : "Compute");
            currentRenderer = Renderer::Software;
            failedRenderer = newRenderer;
        }
        else
        {
            currentRenderer = newRenderer;
        }
        nds->GPU.SetRenderer3D(std::move(renderer));
        // An old renderer's views mean nothing to the new one's output
        renderViewNoteCount = 0;
    }
    reportVulkanFailure();

    int adaptive3D = configuration->adaptive3D;
    int dynamicRes = configuration->dynamicRes ? 1 : 0;
#ifdef MELONADE_DEBUG_OVERRIDES
    // debug.melonade.adaptive3d and debug.melonade.dynres, 0 included, so the A/B scripts get the mode they set whatever the setting is
    if (debugOverrides.adaptive3d >= 0)
        adaptive3D = debugOverrides.adaptive3d;
    if (debugOverrides.dynres >= 0)
        dynamicRes = debugOverrides.dynres;
#endif
    // Before the renderer gets its scale below. The settings are only OpenGL ones while OpenGL or Vulkan is the renderer in use
    bool hasGlSettings = currentRenderer == Renderer::OpenGl || currentRenderer == Renderer::Vulkan;
    int userGlScale = hasGlSettings ? static_cast<OpenGlRenderSettings&>(*configuration->renderSettings).scale : 1;
    applyDynamicResMode(dynamicRes, adaptive3D, userGlScale, isNewRenderer);

    // The internal resolution the GPU renderers are asked for, for the GPU 2D shadow below
    int renderScale = 1;
    switch (currentRenderer)
    {
        case Renderer::Software:
        {
            // The settings are only software ones if that's the renderer that was asked for, not the fallback
            if (newRenderer == Renderer::Software)
            {
                auto softwareRenderSettings = static_cast<SoftwareRenderSettings&>(*configuration->renderSettings);
                static_cast<SoftRenderer&>(nds->GPU.GetRenderer3D()).SetThreaded(softwareRenderSettings.threadedRendering, nds->GPU);
            }
            break;
        }
        case Renderer::OpenGl:
        {
            auto glRenderSettings = static_cast<OpenGlRenderSettings&>(*configuration->renderSettings);
            auto& glRenderer = static_cast<GLRenderer&>(nds->GPU.GetRenderer3D());
            // Every time, since the renderer may be a new one at 256, and first so a new renderer's targets are only sized once
            glRenderer.SetViewWidth(renderViewWidth);
            glRenderer.SetViewMargin(renderViewMargin);
            glRenderer.SetViewShift(renderViewShiftX + debugViewShiftX, renderViewShiftY + debugViewShiftY);
            // Dynamic resolution's scale while it's on, so all that follows the scale here and later follows it too
            int scale = dynResMode != 0 ? dynResScale : glRenderSettings.scale;
            glRenderer.SetRenderSettings(glRenderSettings.betterPolygons, scale);
            // The scale can resolve the view differently
            noteRenderView(renderViewGuard);
            renderScale = scale;
            break;
        }
        case Renderer::Compute:
        {
            auto computeRenderSettings = static_cast<ComputeRenderSettings&>(*configuration->renderSettings);
            auto& computeRenderer = static_cast<ComputeRenderer&>(nds->GPU.GetRenderer3D());
            // Same order as OpenGL so a new renderer's shaders compile once
            computeRenderer.SetViewWidth(renderViewWidth);
            computeRenderer.SetViewMargin(renderViewMargin);
            computeRenderer.SetViewShift(renderViewShiftX + debugViewShiftX, renderViewShiftY + debugViewShiftY);
            computeRenderer.SetRenderSettings(nds->GPU, computeRenderSettings.scale, computeRenderSettings.highResCoordinates);
            noteRenderView(renderViewGuard);
            computeRenderer.SetColorDither(computeRenderSettings.colorDithering);
            renderScale = computeRenderSettings.scale;
            break;
        }
#ifdef VKRENDERER_ENABLED
        case Renderer::Vulkan:
        {
            const auto& vulkanRenderSettings = static_cast<const OpenGlRenderSettings&>(*configuration->renderSettings);
            auto& vulkanRenderer3D = static_cast<VulkanRenderer&>(nds->GPU.GetRenderer3D());
            // Same order as OpenGL, so a new renderer's targets are only sized once
            vulkanRenderer3D.SetViewWidth(renderViewWidth);
            vulkanRenderer3D.SetViewMargin(renderViewMargin);
            vulkanRenderer3D.SetViewShift(renderViewShiftX + debugViewShiftX, renderViewShiftY + debugViewShiftY);
            // As OpenGL's, but the targets only follow it at the next render, which draws them right away
            int scale = dynResMode != 0 ? dynResScale : vulkanRenderSettings.scale;
            vulkanRenderer3D.SetRenderSettings(scale);
            noteRenderView(renderViewGuard);
            renderScale = scale;
            break;
        }
#endif
        default: __builtin_unreachable();
    }

    bool threaded2d = configuration->threaded2dRendering;
    bool hiresCapture = configuration->hiresCapture;
    int filter2d = configuration->filter2d ? 1 : 0;
    int edgeMark = configuration->edgeMarking ? 1 : 0;
    // The full fix (both of its bits), and only for the renderers that draw it, not the software fallback after a failed New()
    bool canDrawSeams = currentRenderer == Renderer::OpenGl || currentRenderer == Renderer::Vulkan;
    int glSeams = configuration->glSeams && canDrawSeams ? 3 : 0;
#ifdef MELONADE_DEBUG_OVERRIDES
    if (debugOverrides.edgeMark >= 0)
        edgeMark = debugOverrides.edgeMark;
    if (debugOverrides.glSeams >= 0)
        glSeams = debugOverrides.glSeams;
    if (debugOverrides.threaded2d >= 0)
        threaded2d = debugOverrides.threaded2d == 1;
    if (debugOverrides.hiresCapture >= 0)
        hiresCapture = debugOverrides.hiresCapture == 1;
    if (debugOverrides.filter2d >= 0)
        filter2d = debugOverrides.filter2d;
#endif
    // Runs between frames, so the 2D thread can start or stop right away
    nds->GPU.SetThreaded2D(threaded2d);
    // Only the GPU renderers use it (the core ignores it for software), and a change drops the hi-res copies
    nds->GPU.SetHiresCapture(hiresCapture);
    // Only the compositor reads it, at the next Blit, and it does nothing for software
    nds->GPU.Filter2D = filter2d;
    // Read by the GPU renderers at their next frame; software always marks edges
    nds->GPU.GLEdgeMark = edgeMark;
    // Read by the OpenGL and Vulkan renderers as each frame starts (a change draws the frame again); the others ignore it
    nds->GPU.GLSeams = glSeams;
    // Only the GPU renderers can draw the in-between scenes or the GPU 2D shadow, so software doesn't pay for them
    bool isGpuRenderer = currentRenderer != Renderer::Software;

    // "Sharper rotated 2D": shadow mode 1 from 2x up to the scale the compositor still draws sharp (MaxSharpAffineScale).
    isShadow2DOverridden = false;
    shadow2DWide = 0;
    bool isSharpAffineCapLifted = false;
#ifdef MELONADE_DEBUG_OVERRIDES
    // debug.melonade.gpu2d already set the mode for this game and it stays through renderer and setting changes.
    isShadow2DOverridden = debugOverrides.gpu2d >= 0;
    shadow2DWide = debugOverrides.gpu2dWide;
    // gpu2daffine -1 lifts the compositor's cap, so the setting runs above it too
    isSharpAffineCapLifted = debugOverrides.gpu2dAffine < 0;
#endif
    bool isShadow2DScale = renderScale >= 2 && (renderScale <= Shadow2D::MaxSharpAffineScale || isSharpAffineCapLifted);
    // Smooth 2D edges wins when both are on, since the shadow's lines would lose its smoothing.
    bool wantsShadow2D = configuration->sharperRotated2d && filter2d == 0 && isGpuRenderer && isShadow2DScale;
    shadow2DSettingMode = wantsShadow2D ? 1 : 0;
    // WideMelon Gen 4 battles use the shadow too, in mode 3 without the setting; Smooth 2D edges wins here as well.
    canShadow2DWideBattles = filter2d == 0 && isGpuRenderer && gameState.hasWideBattles();
    // The field edge carry (applyShadow2DMode) has the battles' limits: only the GL compositor draws it, and Smooth 2D edges wins
    canWideField = filter2d == 0 && isGpuRenderer && gameState.hasWideField();
    canWideMapGame = filter2d == 0 && isGpuRenderer && (battleNetworkMap.isKnownCart() || kirbyMap.isKnownCart());
    // White 2's weather in the wings is drawn only by the GL compositor, so Smooth 2D edges can stay on.
    canWideWeather = isGpuRenderer && gameState.hasWideWeather();

    bool isHalfCameraOverridden = false;
#ifdef MELONADE_DEBUG_OVERRIDES
    // DebugProperties::apply already set the mode for this game, and it stays through renderer changes
    isHalfCameraOverridden = debugOverrides.halfCamera >= 0;
#endif
    // Also between frames
    if (!isHalfCameraOverridden)
        nds->GPU.GPU3D.SetHalfCameraSmoothing(configuration->framePacingSmooth30Fps && isGpuRenderer);

    applyAdaptive3DMode(adaptive3D);
}

void MelonInstance::applyShadow2DMode()
{
    // Polled only for Gen 4 games with a wide top screen; wide as shown, since the sun guard also widens the render.
#ifdef __ANDROID__
    bool isWideBattle = gameState.updateWideBattle(wideViewWidth > 256);
#else
    // The desktop's --no-wide-battles reads every top screen as 256 wide here, which leaves the battles at the edge
    bool isWideBattle = gameState.updateWideBattle(wideViewWidth > 256 && debugOverrides.wideBattles != 0);
#endif
    // Battle Network 5 and Kirby Super Star Ultra keep mode 3 for the whole game: it draws nothing on frames without a layer past the edge
    isWideMapGame = canWideMapGame && wideViewWidth > 256;
    if (!isShadow2DOverridden)
    {
        // Mode 3 only around a battle with a wide top screen; gpu2dwide rides along and wins over the battle's modes.
        bool isWide2D = (canShadow2DWideBattles && isWideBattle) || isWideMapGame;
        int mode = shadow2DSettingMode ? shadow2DSettingMode : (isWide2D ? 3 : 0);
        int currentMode = nds->GPU.Shadow2D ? nds->GPU.Shadow2D->Mode : 0;
        // Only on change, because SetShadow2D resets the recorder and leaves that frame's 2D on the CPU.
        if (mode != currentMode)
        {
            nds->GPU.SetShadow2D(mode, false, false, shadow2DWide);
#ifdef MELONADE_DEBUG_OVERRIDES
            if (nds->GPU.Shadow2D)
                nds->GPU.Shadow2D->AffineDebug = debugOverrides.gpu2dAffine;
#endif
        }
    }
    // After the mode, which drops them while the shadow is off; nothing outside a battle
    gameState.applyWideBattle(nds);
    wideMapLimits.reset();
    if (isWideMapGame)
        wideMapLimits = battleNetworkMap.isKnownCart() ? battleNetworkMap.apply(nds) : kirbyMap.apply(nds);

    // Field edge carry changes only the 2D lines' control words and the wings, so the shadow and output cap stay.
#ifdef __ANDROID__
    bool isWideField = gameState.updateWideField(canWideField && wideViewWidth > 256);
#else
    // The desktop's --no-wide-field reads every top screen as 256 wide here, which leaves the field's wings as in other games
    bool isWideField = gameState.updateWideField(canWideField && wideViewWidth > 256 && debugOverrides.wideField != 0);
#endif
    nds->GPU.SetWideFieldEdges(isWideField);

    // White 2 weather in the wings: wideweather 0 turns it off, 1 skips the weather check; only while output is wide.
    int wideWeatherSwitch = nds->GPU.WideWeather;
    bool isOutputWide = wideViewWidth > 256 && nds->GPU.GetRenderer3D().GetOutputWidth() > 256;
    nds->GPU.SetWideWeather(gameState.updateWideWeather(nds, canWideWeather && isOutputWide && wideWeatherSwitch != 0, wideWeatherSwitch != 1));
}

void MelonInstance::applyAdaptive3DMode(int mode)
{
    if (mode == adaptive3DMode)
        return;
    adaptive3DMode = mode;
    // A forced divisor applies from the next frame; off and auto start at full rate
    nds->GPU.Adaptive3D = mode >= 2 ? mode : 1;
    adaptive3DController.reset();
    adaptive3DLogFrames = 0;
    nds->GPU.Adaptive3DCount = {};
}

void MelonInstance::runAdaptive3D(int64_t workNs, int64_t budgetNs, bool isSteady)
{
    int mode = adaptive3DMode;
    melonDS::GPU& gpu = nds->GPU;
    if (mode >= 2)
    {
        // Forced, during fast-forward too; set every frame so nothing the core resets can drop it
        gpu.Adaptive3D = mode;
        if (isSteady)
            adaptive3DController.noteWork(workNs, budgetNs);
    }
    else if (isSteady)
    {
        gpu.Adaptive3D = adaptive3DController.update(workNs, budgetNs);
    }
    else
    {
        adaptive3DController.reset();
        gpu.Adaptive3D = 1;
    }

    if (++adaptive3DLogFrames < 60)
        return;
    adaptive3DLogFrames = 0;
    Adaptive3DController::Stats stats = adaptive3DController.takeStats();
#ifndef MELONADE_DEBUG_TOOLS
    // Release builds log this only to the debug log, so logcat is not written every second.
    if (!DebugLog::isEnabled())
    {
        gpu.Adaptive3DCount = {};
        return;
    }
#endif
    const auto& counts = gpu.Adaptive3DCount;
    // the guards that refused, as name:count for the ones that did (melonDS::AdaptiveWhy_* order)
    static constexpr const char* whyNames[melonDS::AdaptiveWhy_Count] = {
        "line", "targets", "seams", "needsdepth", "sun", "textures", "depthwanted", "keep", "captured", "armed", "halfcam",
        "old", "force",
    };
    char why[256] = "-";
    size_t whyLen = 0;
    for (int i = 0; i < melonDS::AdaptiveWhy_Count; i++)
    {
        if (counts.Why[i] == 0 || whyLen >= sizeof(why))
            continue;
        int n = snprintf(why + whyLen, sizeof(why) - whyLen, "%s%s:%u", whyLen ? "," : "", whyNames[i], counts.Why[i]);
        if (n > 0)
            whyLen += static_cast<size_t>(n);
    }
    LOG_INFO_QUEUED(LOG_TAG_DEBUG, "ADAPT3D mode=%d div=%d over=%u maxwork_ms=%.1f ups=%u downs=%u renders=%u skipped=%u flushes=%u refused=%u late=%u why=%s",
                    mode, gpu.Adaptive3D, stats.overFrames, stats.maxWorkNs / 1e6, stats.ups, stats.downs, counts.Renders, counts.Skipped,
                    counts.Flushes, counts.Refused, counts.Late, why);
    gpu.Adaptive3DCount = {};
}

void MelonInstance::applyDynamicResMode(int mode, int adaptive3D, int userScale, bool isNewRenderer)
{
    // One at a time with adaptive 3D, and only OpenGL and Vulkan change their scale cheaply
    bool canChangeScale = currentRenderer == Renderer::OpenGl || currentRenderer == Renderer::Vulkan;
    if (mode > 0 && (adaptive3D != 0 || !canChangeScale))
    {
        bool shouldLog = !isDynResIgnoredLogged;
#ifndef MELONADE_DEBUG_TOOLS
        // Without the debug tools only while the debug log records, as the DYNRES line, so a release build with the setting on and another
        // renderer doesn't write to logcat
        shouldLog = shouldLog && DebugLog::isEnabled();
#endif
        if (shouldLog)
        {
            LOG_INFO(LOG_TAG_DEBUG, "DYNRES ignored: adaptive 3D mode %d, renderer %d (it needs adaptive 3D off and OpenGL or Vulkan)", adaptive3D,
                     static_cast<int>(currentRenderer));
            isDynResIgnoredLogged = true;
        }
        mode = 0;
    }
    // As the controller keeps it, so a scale out of its range doesn't start it over at every call
    userScale = std::clamp(userScale, 1, DynamicResController::MAX_SCALE);
    if (mode == dynResMode && userScale == dynResController.getUserScale() && !isNewRenderer)
        return;
    dynResMode = mode;
    dynResController.reset(userScale);
    dynResScale = dynResController.getScale();
    dynResFlipFrames = 0;
    dynResLogFrames = 0;
    dynResMaxSwitchNs = 0;
}

void MelonInstance::runDynamicRes(int64_t workNs, int64_t budgetNs, bool isSteady)
{
    // Frames not paced at normal speed leave the scale where it is, so fast-forward doesn't switch it
    if (isSteady)
    {
        int scale = dynResScale;
        if (dynResMode == 2)
        {
            dynResController.noteWork(workNs, budgetNs);
            if (++dynResFlipFrames >= DYNRES_FLIP_FRAMES)
            {
                dynResFlipFrames = 0;
                int userScale = dynResController.getUserScale();
                scale = scale == userScale ? dynResController.getFloorScale() : userScale;
            }
        }
        else
        {
            scale = dynResController.update(workNs, budgetNs);
        }
        // Through updateRenderer() before the next frame, as a setting change goes
        if (scale != dynResScale)
        {
            dynResScale = scale;
            isDynResSwitchPending = true;
            isRenderConfigurationDirty = true;
        }
    }

    if (++dynResLogFrames < 60)
        return;
    dynResLogFrames = 0;
    DynamicResController::Stats stats = dynResController.takeStats();
    int64_t maxSwitchNs = dynResMaxSwitchNs;
    dynResMaxSwitchNs = 0;
#ifndef MELONADE_DEBUG_TOOLS
    // Without the debug tools the line goes only into the recorded debug log, as runAdaptive3D's ADAPT3D line
    if (!DebugLog::isEnabled())
        return;
#endif
    LOG_INFO_QUEUED(LOG_TAG_DEBUG, "DYNRES mode=%d scale=%d user=%d floor=%d over=%u maxwork_ms=%.1f downs=%u ups=%u switch_ms=%.2f", dynResMode,
                    dynResScale, dynResController.getUserScale(), dynResController.getFloorScale(), stats.overFrames, stats.maxWorkNs / 1e6,
                    stats.downs, stats.ups, maxSwitchNs / 1e6);
}

}
