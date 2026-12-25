#include "RunConfig.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "GPU3D_TexUpscale.h"
#include "GPU_Shadow2D.h"
#include "MemConstants.h"
#include "NDS.h"

#include "MelonInstance.h"
#include "RewindStates.h"
#include "RunOptions.h"

using namespace melonDS;

// Console memory as RetroAchievements reads it: main RAM by mask and the ARM9 data TCM.
Frontend::NdsMemoryView AchievementsMemory(NDS& nds)
{
    return {nds.MainRAM, nds.MainRAMMask, nds.ARM9.DTCM, DTCMPhysicalSize - 1};
}

const char* RendererName(RendererType type)
{
    switch (type)
    {
    case RendererType::OpenGL: return "OpenGL";
    case RendererType::Compute: return "Compute";
    case RendererType::Vulkan: return "Vulkan";
    default: return "Software";
    }
}

// The app's "Show script drawings in save state pictures" (off by default); also applies to screenshots.
bool LuaDrawingsInStatePictures(const Frontend::Settings& settings)
{
    return settings.GetBool("video_lua_drawings_in_state_pictures", false);
}

// the renderer settings from the settings (with the command line's in them); the desktop's defaults stay the test frontend's
Options::RenderToggles ReadToggles(const Options& opts, const Frontend::Settings& settings)
{
    Options::RenderToggles t;
    t.HiresCapture = settings.GetBool("video_hires_capture", false);
    t.Filter2D = settings.GetBool("video_filter_2d", false) ? (opts.Filter2DMode >= 2 ? opts.Filter2DMode : 1) : 0;
    t.SharperRotated2D = settings.GetBool("video_sharper_rotated_2d", false);
    t.EdgeMarking = settings.GetBool("video_edge_marking", true);
    t.PreciseDepth = settings.GetBool("video_precise_depth", false);
    t.GlSeams = settings.GetBool("video_gl_seams", false);
    t.Smooth30Fps = settings.GetBool("frame_pacing_smooth_30fps", false);
    t.LuaDrawingsInScreenshots = LuaDrawingsInStatePictures(settings);
    return t;
}

Frontend::RewindSettings ReadRewindSettings(const Frontend::Settings& settings)
{
    return Frontend::MakeRewindSettings(settings.GetBool("enable_rewind", false),
        settings.GetInt("rewind_period", Frontend::REWIND_PERIOD_DEFAULT_SECONDS),
        settings.GetInt("rewind_window", Frontend::DefaultRewindSteps(Frontend::MemoryBytes())));
}

// Screen look from settings with the app's keys; the DS screen colors switch is still a setting here.
Frontend::RendererConfig ReadRendererConfig(const Frontend::Settings& settings)
{
    Frontend::RendererConfig config;
    if (!Frontend::ParseVideoFiltering(settings.GetString("video_filtering", "none"), config.Filtering))
        config.Filtering = Frontend::VideoFiltering::None;
    config.Deband = settings.GetBool("video_deband", false);
    config.DsScreenColors = settings.GetBool("video_ds_screen_colors", false);
    config.ScreenShadow = settings.GetBool("video_screen_shadow", false);
    return config;
}

// desktop_smooth_textures as GPU::TexUpscale's value; anything unknown is off
int TexUpscaleFromSetting(const Frontend::Settings& settings)
{
    std::string value = settings.GetString("desktop_smooth_textures", "off");
    return value == "xbrz" ? TexUpscale_xBRZ : value == "xbrz_outlines" ? TexUpscale_xBRZOutlines : TexUpscale_Off;
}

// fast_forward_speed_multiplier: the app's list values as text ("-1" unlimited, "1.5", "2", ...), 0 for unlimited
float FastForwardSpeed(const Frontend::Settings& settings)
{
    float speed = (float)atof(settings.GetString("fast_forward_speed_multiplier", "-1").c_str());
    return speed > 0 ? std::clamp(speed, 1.f, 16.f) : 0.f;
}

// video_renderer's value as the renderer; anything else is Compute
RendererType RendererFromSetting(const std::string& value)
{
    return value == "software" ? RendererType::Software : value == "opengl" ? RendererType::OpenGL
         : value == "vulkan" ? RendererType::Vulkan : RendererType::Compute;
}

// Settings-backed options; desktop defaults stay the test frontend's, not the app's.
void ApplySettings(Options& opts, const Frontend::Settings& settings)
{
    opts.Renderer = RendererFromSetting(settings.GetString("video_renderer", "compute"));
    opts.Scale = std::clamp(settings.GetInt("video_internal_resolution", 4), 1, 16);
    opts.Render = ReadRendererConfig(settings);
    opts.Audio = settings.GetBool("sound_enabled", true);
    opts.VSync = settings.GetBool("frame_pacing_vsync", true);
    opts.FrameBuffer = settings.GetBool("frame_pacing_buffer", true);
    opts.Toggles = ReadToggles(opts, settings);
    opts.TexUpscale = TexUpscaleFromSetting(settings);
    opts.Rewind = ReadRewindSettings(settings);
    opts.Core = Frontend::ReadCoreSettings(settings);
    // the interpreter by default here (whether the x86-64 JIT is faster depends on the game, see the README), where the app's default is on
    opts.Jit = settings.GetBool("enable_jit", false);
    // FreeBIOS unless the custom BIOS is on and its folder set (--bios sets both)
    bool custom = settings.GetBool("use_custom_bios", false);
    opts.BiosDir = custom ? settings.GetString("bios_dir", "") : "";
    opts.DsiBiosDir = settings.GetString("dsi_bios_dir", "");
    opts.BootScreen = settings.GetBool("show_bios", false);
    opts.ConsoleType = settings.GetString("console_type", "ds") == "dsi" ? 1 : 0;
    opts.FastForwardSpeed = FastForwardSpeed(settings);
}

// Hidden and unthrottled runs use swap interval 0 and no pacing.
bool FramePacingOn(const Options& opts)
{
    return opts.VSync && !opts.Hidden && !opts.Unthrottled;
}

const char* RendererSettingValue(RendererType type)
{
    switch (type)
    {
    case RendererType::OpenGL: return "opengl";
    case RendererType::Compute: return "compute";
    case RendererType::Vulkan: return "vulkan";
    default: return "software";
    }
}

// the last --set NAME=VALUE for [name], or [fallback] without one
int SetValue(const std::vector<std::string>& sets, const char* name, int fallback)
{
    std::string prefix = std::string(name) + "=";
    for (const std::string& set : sets)
    {
        if (set.rfind(prefix, 0) == 0)
            fallback = (int)strtol(set.c_str() + prefix.size(), nullptr, 0);
    }
    return fallback;
}

namespace
{

MelonDSAndroid::Renderer SharedRenderer(RendererType type)
{
    switch (type)
    {
    case RendererType::OpenGL: return MelonDSAndroid::Renderer::OpenGl;
    case RendererType::Compute: return MelonDSAndroid::Renderer::Compute;
    case RendererType::Vulkan: return MelonDSAndroid::Renderer::Vulkan;
    default: return MelonDSAndroid::Renderer::Software;
    }
}

}

RendererType DesktopRenderer(MelonDSAndroid::Renderer renderer)
{
    switch (renderer)
    {
    case MelonDSAndroid::Renderer::OpenGl: return RendererType::OpenGL;
    case MelonDSAndroid::Renderer::Compute: return RendererType::Compute;
    case MelonDSAndroid::Renderer::Vulkan: return RendererType::Vulkan;
    default: return RendererType::Software;
    }
}

// Builds EmulatorConfiguration from the command line; options without a setting go through Switches.
std::shared_ptr<MelonDSAndroid::EmulatorConfiguration> MakeConfiguration(const Options& opts, RendererType renderer, int scale)
{
    using namespace MelonDSAndroid;
    static char empty[] = "";
    auto config = std::make_shared<EmulatorConfiguration>();
    config->userInternalFirmwareAndBios = false;
    config->dsBios7Path = config->dsBios9Path = config->dsFirmwarePath = empty;
    config->dsiBios7Path = config->dsiBios9Path = config->dsiFirmwarePath = config->dsiNandPath = empty;
    config->internalFilesDir = empty;
    float fastForward = opts.FastForwardSpeed.load();
    config->fastForwardSpeedMultiplier = fastForward > 0 ? fastForward : -1.0f;
    config->adaptive3D = opts.Core.Adaptive3D;
    // only the app's JNI reads the pacing switches here; the desktop's emulator thread gets them itself (EmulatorThread::SetFramePacing)
    config->framePacingVsync = false;
    config->framePacingBuffer = false;
    config->framePacingSmooth30Fps = opts.Toggles.Smooth30Fps;
    config->showBootScreen = opts.BootScreen;
    config->useJit = opts.Jit;
    // not with --fixed-time, whose runs start the same every time
    config->syncRtcToDevice = opts.Core.SyncsRtcToDevice && !opts.FixedTime;
    config->consoleType = opts.ConsoleType;
    config->audioSettings = AudioSettings {
        .soundEnabled = opts.Audio,
        .muteFastForwardAudio = false,
        .volume = 256,
        .audioInterpolation = (int)opts.Core.Interpolation,
        .audioBitrate = (int)opts.Core.BitDepth,
        .audioLatency = AudioLatency::Medium,
        .micSource = opts.Core.MicSource,
    };
    config->rewindEnabled = opts.Rewind.IsEnabled;
    config->rewindCaptureSpacingSeconds = opts.Rewind.PeriodSeconds;
    // the core divides it by the spacing again
    config->rewindLengthSeconds = Frontend::RewindStateCount(opts.Rewind, {opts.ConsoleType == 1, opts.HasMemoryExpansion},
        Frontend::ComputerRewindMemory()) * opts.Rewind.PeriodSeconds;
    config->firmwareConfiguration = {};
    switch (renderer)
    {
    case RendererType::OpenGL:
    case RendererType::Vulkan:
    {
        auto settings = std::make_unique<OpenGlRenderSettings>();
        settings->betterPolygons = opts.BetterPolygons;
        settings->scale = scale;
        config->renderSettings = std::move(settings);
        break;
    }
    case RendererType::Compute:
    {
        auto settings = std::make_unique<ComputeRenderSettings>();
        settings->scale = scale;
        settings->highResCoordinates = opts.HighResCoordinates;
        // the app's "Smooth gradients" (deband) dithers Compute's colors too (RendererConfiguration.colorDithering)
        settings->colorDithering = opts.ColorDither || opts.Render.Deband;
        config->renderSettings = std::move(settings);
        break;
    }
    default:
    {
        auto settings = std::make_unique<SoftwareRenderSettings>();
        settings->threadedRendering = opts.ThreadedSoft3D;
        config->renderSettings = std::move(settings);
        break;
    }
    }
    config->threaded2dRendering = opts.Threaded2D;
    config->hiresCapture = opts.Toggles.HiresCapture;
    config->filter2d = opts.Toggles.Filter2D != 0;
    config->sharperRotated2d = opts.Toggles.SharperRotated2D;
    // --set PreciseDepth wins, as it did when it was applied after --precise-depth
    config->preciseDepth = SetValue(opts.Sets, "PreciseDepth", opts.Toggles.PreciseDepth) != 0;
    // on by default, the core's default (GPU::GLEdgeMark 1); --set GLEdgeMark goes through the switches
    config->edgeMarking = opts.Toggles.EdgeMarking;
    config->glSeams = opts.Toggles.GlSeams;
    config->luaDrawingsInScreenshots = opts.Toggles.LuaDrawingsInScreenshots;
    config->wideViewWidth = opts.WideWidth;
    config->wideViewMargin = opts.WideMargin;
    config->dsiSdCardSettings = {};
    config->dldiSdCardSettings = {};
    config->dsiSdCardSettings.imagePath = config->dsiSdCardSettings.folderPath = empty;
    if (opts.ConsoleType == 1)
    {
        // BuildArgsFromConfiguration reads these for a DSi (they stay as long as the options do)
        config->dsBios9Path = const_cast<char*>(opts.Dsi.DsBios9.c_str());
        config->dsBios7Path = const_cast<char*>(opts.Dsi.DsBios7.c_str());
        config->dsiBios9Path = const_cast<char*>(opts.Dsi.Bios9.c_str());
        config->dsiBios7Path = const_cast<char*>(opts.Dsi.Bios7.c_str());
        config->dsiFirmwarePath = const_cast<char*>(opts.Dsi.Firmware.c_str());
        config->dsiNandPath = const_cast<char*>(opts.Dsi.Nand.c_str());
    }
    config->dldiSdCardSettings.imagePath = config->dldiSdCardSettings.folderPath = empty;
    config->renderer = SharedRenderer(renderer);
    return config;
}

// Applies the debug.melonade.* switches from the command line to [nds]; the rest go to setDebugOverrides.
DebugProperties::Overrides ApplySwitches(const Options& opts, NDS& nds)
{
    // before the switches, so --set TexUpscale wins
    nds.GPU.TexUpscale = opts.TexUpscale;
    for (const std::string& set : opts.Sets)
    {
        if (!Frontend::ApplySet(nds.GPU, set))
            fprintf(stderr, "unknown --set %s (see --list-sets)\n", set.c_str());
    }
    nds.GPU.GPU3D.SetWideDropLogging(opts.WideDrops);
    nds.GPU.GPU3D.SetCameraLogging(!opts.CameraDumpPath.empty());
    if (opts.LdmDirect >= 0)
        nds.JIT.SetDirectBlockTransfers(opts.LdmDirect == 1);

    DebugProperties::Overrides overrides;
    if (opts.HalfCameraMode > 0)
    {
        nds.GPU.GPU3D.SetHalfCamera(opts.HalfCameraMode);
        overrides.halfCamera = opts.HalfCameraMode;
    }
    // the mode stays for the run, through renderer and scale changes, as debug.melonade.gpu2d does
    if (opts.Gpu2D > 0)
    {
        nds.GPU.SetShadow2D(std::min(opts.Gpu2D, 2), opts.Gpu2D >= 3, opts.Gpu2D == 4, opts.Gpu2DWide);
        if (nds.GPU.Shadow2D)
            nds.GPU.Shadow2D->AffineDebug = opts.Gpu2DAffine;
        overrides.gpu2d = std::min(opts.Gpu2D, 2);
    }
    overrides.gpu2dWide = opts.Gpu2DWide;
    overrides.gpu2dAffine = opts.Gpu2DAffine;
    // the 2x-map-only and identity modes have no setting
    if (opts.Toggles.Filter2D >= 2)
        overrides.filter2d = opts.Toggles.Filter2D;
    // the settings updateRenderer writes on every renderer change, so a --set of them holds through those
    overrides.edgeMark = SetValue(opts.Sets, "GLEdgeMark", -1);
    overrides.glSeams = SetValue(opts.Sets, "GLSeams", -1);
    overrides.wideBattles = opts.WideBattles ? -1 : 0;
    overrides.wideField = opts.WideField ? -1 : 0;
    return overrides;
}

void SetDateTime(const Options& opts, NDS& nds)
{
    // the same start every run, so two runs can be compared byte for byte; otherwise MelonInstance set the PC's time
    if (opts.FixedTime)
    {
        const std::array<int, 6>& t = opts.FixedDateTime;
        nds.RTC.SetDateTime(t[0], t[1], t[2], t[3], t[4], t[5]);
    }
}

void SyncClock(MelonDSAndroid::MelonInstance& instance)
{
    std::array<int, 6> before {}, now {};
    auto read = [&](std::array<int, 6>& t) { instance.getNds()->RTC.GetDateTime(t[0], t[1], t[2], t[3], t[4], t[5]); };
    read(before);
    instance.syncDateTimeToDevice();
    read(now);
    if (now != before)
        printf("clock: forward from %04d-%02d-%02d %02d:%02d:%02d to %04d-%02d-%02d %02d:%02d:%02d\n", before[0], before[1], before[2], before[3],
            before[4], before[5], now[0], now[1], now[2], now[3], now[4], now[5]);
}
