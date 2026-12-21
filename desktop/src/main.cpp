// melonadeDS for PC: runs a ROM with the Android app's core in an SDL2 window; see desktop/README.md.
#include <SDL.h>
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <timeapi.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "NDS.h"
#include "NDSCart.h"
#include "GBACart.h"
#include "Args.h"
#include "SPI_Firmware.h"
#include "GPU.h"
#include "GPU_Shadow2D.h"
#include "GPU3D_Soft.h"
#include "GPU3D_OpenGL.h"
#include "GPU3D_Compute.h"
#include "OpenGLSupport.h"
#include "Platform.h"
#include "Savestate.h"
#include "net/Net.h"

// the app's shared native code (app/src/main/cpp/SharedNative.cmake)
#include "FrontendContext.h"
#include "EmulatorArgsBuilder.h"
#include "MelonInstance.h"
#include "gamestate/GameState.h"
#include "MonotonicClock.h"
#include "renderer/FramePacing.h"
#include "renderer/FrameQueue.h"
#include "renderer/GpuFence.h"
#include "renderer/ScreenshotRenderer.h"
#include "retroachievements/RetroAchievementsManager.h"

#include "achievements/Achievements.h"
#include "achievements/BadgeCache.h"
#include "Audio.h"
#include "CommandLine.h"
#include "Controls.h"
#include "DesktopEventMessenger.h"
#include "EmulatorThread.h"
#include "FileDialog.h"
#include "FileUtil.h"
#include "Frontend.h"
#include "ImageFile.h"
#include "Input.h"
#include "Library.h"
#include "MetadataSync.h"
#include "Secret.h"
#include "Presenter.h"
#include "layout/Layouts.h"
#include "render/Backgrounds.h"
#include "RomFile.h"
#include "RunOptions.h"
#include "SaveSlots.h"
#include "PosixCompat.h"
#include "ScreenWindows.h"
#include "Settings.h"
#include "UiScript.h"
#include "VsyncSource.h"
#include "camera/WideCameraController.h"
#include "camera/WidescreenLaunch.h"
#include "lua/LuaScriptDataStore.h"
#include "lua/LuaScriptStorage.h"
#include "lua/LuaSession.h"
#include "version.h"
#include "ui/Host.h"
#include "ui/Ui.h"

using namespace melonDS;
namespace fs = std::filesystem;

#ifdef _WIN32
// ask hybrid-GPU laptops for the discrete GPU
extern "C"
{
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

void* PcGl_GetProcAddress(const char* name)
{
    return SDL_GL_GetProcAddress(name);
}

namespace
{

#ifdef _WIN32
// PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION, which older MinGW headers don't have
constexpr ULONG kIgnoreTimerResolution = 0x4;
#endif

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
    default: return "Software";
    }
}

using Frontend::ApplySet;
using Frontend::ReadFile;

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

// fast_forward_speed_multiplier: the app's list values as text ("-1" unlimited, "1.5", "2", ...), 0 for unlimited
float FastForwardSpeed(const Frontend::Settings& settings)
{
    float speed = (float)atof(settings.GetString("fast_forward_speed_multiplier", "-1").c_str());
    return speed > 0 ? std::clamp(speed, 1.f, 16.f) : 0.f;
}

// video_renderer's value as the renderer; anything else is Compute
RendererType RendererFromSetting(const std::string& value)
{
    return value == "software" ? RendererType::Software : value == "opengl" ? RendererType::OpenGL : RendererType::Compute;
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
    // the interpreter by default here (the JIT is slower on x86-64, see the README), where the app's default is on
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

MelonDSAndroid::Renderer SharedRenderer(RendererType type)
{
    switch (type)
    {
    case RendererType::OpenGL: return MelonDSAndroid::Renderer::OpenGl;
    case RendererType::Compute: return MelonDSAndroid::Renderer::Compute;
    default: return MelonDSAndroid::Renderer::Software;
    }
}

RendererType DesktopRenderer(MelonDSAndroid::Renderer renderer)
{
    switch (renderer)
    {
    case MelonDSAndroid::Renderer::OpenGl: return RendererType::OpenGL;
    case MelonDSAndroid::Renderer::Compute: return RendererType::Compute;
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
    // only the app's JNI reads the pacing switches here; the desktop's emulator thread gets them itself (EmulatorThread::SetFramePacing)
    config->framePacingVsync = false;
    config->framePacingBuffer = false;
    config->framePacingSmooth30Fps = opts.Toggles.Smooth30Fps;
    config->showBootScreen = opts.BootScreen;
    config->useJit = opts.Jit;
    config->syncRtcToDevice = false;
    config->consoleType = opts.ConsoleType;
    // no interpolation and the full 16 bits, the SPU's defaults (only applied when the settings change during a run)
    config->audioSettings = AudioSettings {
        .soundEnabled = opts.Audio,
        .muteFastForwardAudio = false,
        .volume = 256,
        .audioInterpolation = (int)AudioInterpolation::None,
        .audioBitrate = (int)AudioBitDepth::_16Bit,
        .audioLatency = AudioLatency::Medium,
        .micSource = 0,
    };
    config->rewindEnabled = 0;
    config->rewindCaptureSpacingSeconds = 10;
    config->rewindLengthSeconds = 60;
    config->firmwareConfiguration = {};
    switch (renderer)
    {
    case RendererType::OpenGL:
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

// an empty save file, as the app makes one for a new game, since MelonInstance only loads a ROM with one there
bool EnsureSaveFile(const std::string& path)
{
    std::error_code ec;
    if (fs::exists(path, ec))
        return true;
    FILE* f = fopen(path.c_str(), "wb");
    if (!f)
        return false;
    fclose(f);
    return true;
}

bool LoadStateBytes(const Options& opts, MelonDSAndroid::MelonInstance& emu, const std::vector<u8>& data, const std::string& name)
{
    // A failed load restores the backup; the .sav on disk stays until the game saves again.
    Savestate state(const_cast<u8*>(data.data()), (u32)data.size(), false);
    bool loaded = emu.loadState(&state);
    if (!loaded)
    {
        // Retry a state with no RA section as a core-only state, but only then, since a second try would undo the restore.
        Savestate raw(const_cast<u8*>(data.data()), (u32)data.size(), false);
        if (!raw.Error && !raw.HasSection("RCHV"))
        {
            Savestate backup;
            bool backedUp = !backup.Error && emu.saveState(&backup) && !backup.Error;
            if (backedUp)
            {
                Savestate rawLoad(const_cast<u8*>(data.data()), (u32)data.size(), false);
                loaded = !rawLoad.Error && emu.getNds()->DoSavestate(&rawLoad) && !rawLoad.Error;
                if (loaded)
                    printf("state: %s has no RetroAchievements section, loaded the core's part\n", name.c_str());
                else
                {
                    Savestate back(backup.Buffer(), backup.Length(), false);
                    if (back.Error || !emu.loadState(&back))
                        fprintf(stderr, "savestate %s: the game couldn't be put back as it was\n", name.c_str());
                }
            }
        }
    }
    if (!loaded)
    {
        fprintf(stderr, "savestate %s didn't load\n", name.c_str());
        return false;
    }
    SetDateTime(opts, *emu.getNds());
    printf("state: %s\n", name.c_str());
    return true;
}

bool LoadStateFile(const Options& opts, MelonDSAndroid::MelonInstance& emu, const std::string& path)
{
    std::vector<u8> data;
    if (!ReadFile(path, data) || data.empty())
    {
        fprintf(stderr, "can't read savestate %s\n", path.c_str());
        return false;
    }
    return LoadStateBytes(opts, emu, data, path);
}

bool SaveStateFile(MelonDSAndroid::MelonInstance& emu, const std::string& path)
{
    Savestate state;
    if (state.Error || !emu.saveState(&state) || state.Error)
    {
        fprintf(stderr, "can't make a savestate\n");
        return false;
    }
    FILE* f = fopen(path.c_str(), "wb");
    bool ok = f && fwrite(state.Buffer(), 1, state.Length(), f) == state.Length();
    if (f)
        fclose(f);
    if (!ok)
    {
        fprintf(stderr, "can't write savestate %s\n", path.c_str());
        return false;
    }
    printf("saved state: %s (%u bytes)\n", path.c_str(), state.Length());
    return true;
}

// Open the slot file only after the state is made, through a temp file, so a failed save keeps the old state.
bool SaveStateToPath(MelonDSAndroid::MelonInstance& emu, const fs::path& path)
{
    Savestate state;
    if (state.Error || !emu.saveState(&state) || state.Error)
    {
        fprintf(stderr, "can't make a savestate\n");
        return false;
    }
    if (!Frontend::WriteFileAtomically(path, state.Buffer(), state.Length()))
    {
        fprintf(stderr, "can't write savestate %s\n", Frontend::PathToUtf8(path).c_str());
        return false;
    }
    printf("saved state: %s (%u bytes)\n", Frontend::PathToUtf8(path).c_str(), state.Length());
    return true;
}

bool ReadPath(const fs::path& path, std::vector<u8>& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    in.seekg(0, std::ios::end);
    std::streamoff size = in.tellg();
    in.seekg(0, std::ios::beg);
    if (size <= 0)
        return false;
    out.resize((size_t)size);
    return (bool)in.read((char*)out.data(), size);
}

// the renderer's scale, which drops below --scale when that doesn't fit the GPU's limits; emulator thread
int ActiveScale(MelonDSAndroid::MelonInstance& emu)
{
    Renderer3D& renderer = emu.getNds()->GPU.GetRenderer3D();
    switch (emu.getCurrentRenderer())
    {
    case MelonDSAndroid::Renderer::OpenGl: return static_cast<GLRenderer&>(renderer).GetScaleFactor();
    case MelonDSAndroid::Renderer::Compute: return static_cast<ComputeRenderer&>(renderer).GetScaleFactor();
    default: return 1;
    }
}

std::string ExeDir()
{
    char* base = SDL_GetBasePath();
    std::string dir = base ? base : "./";
    SDL_free(base);
    return dir;
}

// frame times over a stretch of frames, for the title bar and the --frames summary
struct FrameStats
{
    std::vector<double> WorkMs;
    void Add(double ms) { WorkMs.push_back(ms); }
    void Print(const char* label, double wallSeconds) const
    {
        if (WorkMs.empty())
            return;
        std::vector<double> sorted = WorkMs;
        std::sort(sorted.begin(), sorted.end());
        double sum = 0;
        for (double ms : sorted) sum += ms;
        auto pct = [&](double p) { return sorted[std::min(sorted.size() - 1, (size_t)(p * sorted.size()))]; };
        printf("%s: %zu frames in %.2f s (%.1f fps), work per frame avg %.2f ms, p50 %.2f, p99 %.2f, max %.2f\n",
            label, sorted.size(), wallSeconds, sorted.size() / wallSeconds, sum / sorted.size(), pct(0.5), pct(0.99), sorted.back());
    }
};

// A paced frame is due a fixed offset after a vsync; half a refresh of tolerance absorbs phase error.
constexpr int64_t PRESENT_DUE_TOLERANCE_REFRESH_DENOMINATOR = 2;
// the longest the UI thread waits for the next vsync before it does a pass the old way
constexpr int PRESENT_VSYNC_TIMEOUT_MS = 50;
// the menus' pace when nothing else paces them: about 60 per second
constexpr int64_t UI_FRAME_NS = 16666667;
// Camera zoom per wheel notch, and the left stick threshold for player movement.
constexpr float CAMERA_WHEEL_PINCH = 1.08f;
constexpr float CAMERA_LEFT_STICK_MOVE_THRESHOLD = 0.3f;

// the vsync a pass of the UI thread presents for: its time and the refresh period, when the vsync thread gave one (On)
struct PresentVsync
{
    bool On = false;
    int64_t Ns = 0, PeriodNs = 0;
};

// Mean present time over about the last 60, used for the wait-for-frame deadline.
struct RenderTimeMean
{
    int64_t MeanNs = 0;
    int Samples = 0;
    void Track(int64_t ns)
    {
        if (Samples < 60)
            Samples++;
        MeanNs = (MeanNs * (Samples - 1) + ns) / Samples;
    }
};

// what the emulator thread shows in the title, once a second
struct TitleStats
{
    std::mutex Lock;
    FrameStats Second;
    RendererType Renderer = RendererType::Software;
    int Scale = 1;
};

// Returns the frame to show or read, with fences set up as the app's presentFrame does.
Frame* AcquireFrame(MelonDSAndroid::MelonInstance& emu, std::optional<std::chrono::steady_clock::time_point> deadline, int64_t vsyncNs = 0,
    int64_t dueToleranceNs = 0, int64_t upcomingDueNs = 0)
{
    Frame* frame = emu.getPresentationFrame(deadline, vsyncNs, dueToleranceNs, upcomingDueNs);
    if (!frame || !frame->frameTexture)
        return nullptr;
    return frame;
}

// Whether a frame due at [dueNs] (0: unpaced) is presented on the vsync at [vsyncNs].
bool IsDueOn(int64_t dueNs, int64_t vsyncNs, int64_t toleranceNs)
{
    // a frame due this much later than the vsync is presented anyway, as there
    constexpr int64_t MAX_PRESENT_HOLD_NS = 100000000;
    return dueNs == 0 || vsyncNs <= 0 || dueNs <= vsyncNs + toleranceNs || dueNs > vsyncNs + MAX_PRESENT_HOLD_NS;
}

void PrepareFrame(Frame* frame)
{
    if (frame->presentFence)
    {
        destroyGpuFence(GPU_FENCE_NO_DISPLAY, frame->presentFence);
        frame->presentFence = 0;
    }
    if (frame->renderFence)
        waitGpuFence(GPU_FENCE_NO_DISPLAY, frame->renderFence);
}

void ReleaseFrame(Frame* frame)
{
    frame->presentFence = createGpuFence(GPU_FENCE_NO_DISPLAY);
    // so the emulator's context sees the fence
    glFlush();
}

// Writes a frame's depth camera as JSON members for --camera-shown and --depth-raw.
void PrintDepthCamera(FILE* file, bool hasDepth, bool valid, const std::array<float, 16>& proj, const std::array<float, 4>& viewport)
{
    fprintf(file, "\"depth\":%d,\"valid\":%d,\"proj\":[", hasDepth ? 1 : 0, valid ? 1 : 0);
    for (int i = 0; i < 16; i++)
        fprintf(file, "%s%.9g", i ? "," : "", proj[i]);
    fprintf(file, "],\"vp\":[%.9g,%.9g,%.9g,%.9g]", viewport[0], viewport[1], viewport[2], viewport[3]);
}

// --depth-shot: writes the top screen depth as a grayscale PNG at [path]; [rawPath] adds raw output.
void DepthShot(const Frame& frame, const std::string& path, const std::string& rawPath)
{
    if (!frame.hasDepth || !frame.depthTexture)
    {
        fprintf(stderr, "--depth-shot: the frame has no depth (OpenGL only, and not on its first frame)\n");
        return;
    }
    const int width = (int) frame.depthWidth, height = (int) frame.depthHeight;
    std::vector<u8> texels((size_t) width * height * 4);
    GLuint framebuffer = 0;
    GLint previous = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, frame.depthTexture, 0);
    // into client memory, at the alignment the other readbacks set for themselves (RGBA rows are 4-aligned anyway)
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) previous);
    glDeleteFramebuffers(1, &framebuffer);

    if (!rawPath.empty())
    {
        const bool rawWritten = Frontend::WritePng(Frontend::PathFromUtf8(rawPath), texels, width, height);
        printf("depth raw: %s%s, %dx%d\n", rawPath.c_str(), rawWritten ? "" : " (not written)", width, height);
        // the camera this depth came with, for rebuilding positions from it
        printf("depth camera: {");
        PrintDepthCamera(stdout, frame.hasDepth, frame.depthCameraValid, frame.depthProjection, frame.depthViewport);
        printf("}\n");
    }
    if (path.empty())
        return;

    std::vector<u32> depths;
    u32 count2D = 0, countBehind = 0, countW = 0, countOther = 0, countSun = 0, countLight = 0, countUi = 0, nearest = 0xFFFFFF, farthest = 0;
    for (size_t i = 0; i < texels.size(); i += 4)
    {
        const u8 flags = texels[i + 3];
        const u32 depth = (u32) texels[i] << 16 | (u32) texels[i + 1] << 8 | texels[i + 2];
        if (flags & 4)
            countW++;
        if (flags & 8)
            countOther++;
        if (flags & 16)
            countSun++;
        if (flags & 32)
            countLight++;
        if (flags & 64)
            countUi++;
        if (flags & 1)
            count2D++;
        else if (flags & 2)
            countBehind++;
        else
        {
            depths.push_back(depth);
            nearest = std::min(nearest, depth);
            farthest = std::max(farthest, depth);
        }
    }

    // the PNG, top row first, as the texture's rows are (the compositor draws its top line into row 0)
    std::vector<u8> rgba((size_t) width * height * 4);
    const double span = farthest > nearest ? (double) (farthest - nearest) : 1.0;
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            const u8* texel = &texels[((size_t) y * width + x) * 4];
            u8* pixel = &rgba[((size_t) y * width + x) * 4];
            const u32 depth = (u32) texel[0] << 16 | (u32) texel[1] << 8 | texel[2];
            u8 gray = 0;
            if (texel[3] & 1)
                gray = 0;
            else if (texel[3] & 2)
                gray = 255;
            else
                gray = (u8) (16 + 223 * ((double) (depth - nearest) / span));
            pixel[0] = pixel[1] = pixel[2] = gray;
            pixel[3] = 255;
        }
    }
    const bool written = Frontend::WritePng(Frontend::PathFromUtf8(path), rgba, width, height);

    std::sort(depths.begin(), depths.end());
    const size_t pixels3D = depths.size();
    depths.erase(std::unique(depths.begin(), depths.end()), depths.end());
    size_t distinct16 = 0;
    for (size_t i = 0; i < depths.size(); i++)
    {
        if (i == 0 || depths[i] >> 8 != depths[i - 1] >> 8)
            distinct16++;
    }
    printf("depth shot: %s%s, %dx%d; 3D %zu px, depth 0x%06X..0x%06X, %zu distinct values (%zu at 16 bits); 2D %u px, "
           "transparent 3D %u px, W-buffered %u px, other camera %u px, in its sun shadow %u px, light %u px, UI %u px\n",
           path.c_str(), written ? "" : " (not written)", width, height, pixels3D, pixels3D ? nearest : 0, farthest, depths.size(),
           distinct16, count2D, countBehind, countW, countOther, countSun, countLight, countUi);
}

// --camera-dump: writes the latched 3D scene (GPU3D::CameraLog) as a JSON line per swap.
void DumpCameraScene(FILE* file, u32 frame, const GPU3D::CameraLog& log)
{
    const int pick = log.Pick.Index == GPU3D::NoSceneCamera ? -1 : (int) log.Pick.Index;
    fprintf(file, "{\"frame\":%u,\"swap\":%u,\"polys\":%u,\"other\":%u,\"pick\":%d,\"valid\":%d,\"uses\":[", frame, log.Swaps,
            log.Polygons, log.Other, pick, log.Pick.Valid ? 1 : 0);
    for (u32 i = 0; i < log.NumCameras; i++)
    {
        const GPU3D::CameraCount& use = log.Cameras[i];
        fprintf(file, "%s{\"polys\":%u,\"vp\":[%u,%u,%u,%u,%u,%u],\"proj\":[", i ? "," : "", use.Polygons, use.Viewport[0],
                use.Viewport[1], use.Viewport[2], use.Viewport[3], use.Viewport[4], use.Viewport[5]);
        for (int j = 0; j < 16; j++)
            fprintf(file, "%s%d", j ? "," : "", use.Proj[j]);
        fprintf(file, "]}");
    }
    fprintf(file, "]}\n");
}

// --list-textures: one line per texture of the last OpenGL frame (see the code for fields).
void ListTextures(FILE* file, u32 frame, const TextureList& list)
{
    for (const TextureListEntry& e : list.Entries)
    {
        fprintf(file, "frame %u hash %08X param %08X pal %04X format %u size %ux%u polys %u translucent %u alpha %u id %u box %d,%d..%d,%d%s%s%s%s\n",
                frame, e.Hash, e.TexParam, e.TexPalette, (e.TexParam >> 26) & 7, 8u << ((e.TexParam >> 20) & 7),
                8u << ((e.TexParam >> 23) & 7), e.Polygons, e.Translucent, e.Alpha, e.PolygonId, e.Box[0], e.Box[1], e.Box[2], e.Box[3],
                e.Hidden ? " hidden" : "", e.Light ? " light" : "", e.Ui ? " ui" : "", e.Focus ? " focus" : "");
    }
}

// GUI exe has no console; attach to the parent's console when started from one.
bool AttachParentConsole(bool& outConsole, bool& errConsole)
{
#ifndef _WIN32
    // a Linux program has its terminal's streams already
    outConsole = errConsole = false;
    return false;
#else
    auto usable = [](DWORD which)
    {
        HANDLE handle = GetStdHandle(which);
        return handle != nullptr && handle != INVALID_HANDLE_VALUE && GetFileType(handle) != FILE_TYPE_UNKNOWN;
    };
    bool out = usable(STD_OUTPUT_HANDLE), err = usable(STD_ERROR_HANDLE);
    outConsole = errConsole = false;
    if (out && err)
        return false;
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return false;
    if (!out)
        outConsole = freopen("CONOUT$", "w", stdout) != nullptr;
    if (!err)
        errConsole = freopen("CONOUT$", "w", stderr) != nullptr;
    return true;
#endif
}

// For a play run, release the console so Ctrl+C or closing it cannot end the game.
void DetachParentConsole(bool outConsole, bool errConsole)
{
    fflush(stdout);
    fflush(stderr);
    if (outConsole)
        freopen("NUL", "w", stdout);
    if (errConsole)
        freopen("NUL", "w", stderr);
#ifdef _WIN32
    FreeConsole();
#endif
}

// the recent games in the settings (desktop_recent_roms), newest first
constexpr size_t kMaxRecent = 10;

std::vector<std::string> RecentRoms(const Frontend::Settings& settings)
{
    std::vector<std::string> list;
    const picojson::value* value = settings.Find("desktop_recent_roms");
    if (value && value->is<picojson::array>())
    {
        for (const picojson::value& item : value->get<picojson::array>())
        {
            if (item.is<std::string>() && !item.get<std::string>().empty())
                list.push_back(item.get<std::string>());
        }
    }
    return list;
}

void AddRecentRom(Frontend::Settings& settings, const std::string& path)
{
    std::error_code ec;
    fs::path absolute = fs::absolute(Frontend::PathFromUtf8(path), ec);
    std::string full = Frontend::PathToUtf8(ec ? Frontend::PathFromUtf8(path) : absolute.lexically_normal());
    picojson::array list;
    list.emplace_back(full);
    for (const std::string& item : RecentRoms(settings))
    {
        if (_stricmp(item.c_str(), full.c_str()) != 0 && list.size() < kMaxRecent)
            list.emplace_back(item);
    }
    settings.Set("desktop_recent_roms", picojson::value(list));
}

}

int main(int argc, char** argv)
{
    bool outConsole = false, errConsole = false;
    bool attached = AttachParentConsole(outConsole, errConsole);
    Options opts;
    if (!ParseArgs(argc, argv, opts))
    {
        Usage();
        return 1;
    }
    // the runs whose output is the point keep the console: tests and scripted runs, and --verbose
    bool testRun = opts.Hidden || opts.Frames != 0 || !opts.UiScriptPath.empty() || Frontend::VerboseLog;
    // (MELONADE_TEST_DETACH_CONSOLE=1 lets go of it in a test run too, to check that path in a hidden one)
    const char* forceDetach = getenv("MELONADE_TEST_DETACH_CONSOLE");
    if (forceDetach && forceDetach[0] == '1')
        printf("console: %s (stdout %s, stderr %s)\n", attached ? "attached" : "not attached", outConsole ? "the console" : "its own",
            errConsole ? "the console" : "its own");
    if (attached && (!testRun || (forceDetach && forceDetach[0] == '1')))
    {
        printf("console: let go of the parent's console (stdout %s, stderr %s)\n", outConsole ? "was the console" : "kept",
            errConsole ? "was the console" : "kept");
        DetachParentConsole(outConsole, errConsole);
    }
    std::vector<Frontend::UiStep> script;
    if (!opts.UiScriptPath.empty() && !Frontend::LoadUiScript(opts.UiScriptPath, script))
        return 1;

#ifdef _WIN32
    // Opt out of Windows 11 EcoQoS and timer throttling, and ask for 1 ms sleeps for pacing.
    PROCESS_POWER_THROTTLING_STATE throttling {};
    throttling.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    throttling.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | kIgnoreTimerResolution;
    throttling.StateMask = 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &throttling, sizeof(throttling));
    timeBeginPeriod(1);
    // COM on the UI thread, for the file dialog and the slot screenshots (WIC)
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
#endif
    SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "0"); // the driver's own ES context (WGL), not ANGLE
    // Per-monitor DPI aware (v2): windows are sized in real pixels and keep that size across monitors.
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    // the windows' close buttons are handled as events (the main window quits, the second one goes back to together)
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    // the controllers' face buttons by position (the input mapping's face layout decides where the DS's A is), Nintendo pads too
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    // a hidden window never has the focus, and its virtual pad (--virtual-pad) has to be heard anyway
    if (opts.Hidden)
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#ifndef _WIN32
    // the Wayland app ID and the X11 window class are the menu entry's name (melonade-desktop.desktop), so the taskbar shows its icon
    // and name whatever the binary is called; SDL2 reads it from the environment (sdl2-compat makes it SDL3's SDL_APP_ID), one set outside wins
    SDL_setenv("SDL_VIDEO_X11_WMCLASS", "melonade-desktop", 0);
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0)
    {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    std::string exeDir = ExeDir();

    // the profile and its settings, with the command line's settings on top for this run
    bool temporaryProfile = false;
    fs::path profileDir = Frontend::ResolveProfileDir(opts.ProfileDir, opts.Hidden || opts.Frames != 0, Frontend::PathFromUtf8(exeDir), temporaryProfile);
    if (profileDir.empty())
    {
        fprintf(stderr, "can't make the profile folder %s\n", opts.ProfileDir.empty() ? "(%APPDATA%\\melonadeDS)" : opts.ProfileDir.c_str());
        return 1;
    }
    // a temporary profile goes when the run ends, however it ends
    struct ProfileCleanup
    {
        fs::path Dir;
        ~ProfileCleanup() { std::error_code ec; if (!Dir.empty()) fs::remove_all(Dir, ec); }
    } profileCleanup {temporaryProfile ? profileDir : fs::path()};
    // the log, the Compute program cache and F12's screenshots next to the exe; an installed Linux build's folder isn't its own
    // (~/.local/bin, /usr/bin), so unless it's portable its log goes in the profile, its cache in the XDG cache folder and its
    // screenshots in the XDG pictures folder (without HOME, no cache and no screenshots). A build run from its build folder keeps
    // them there: a scripted run's temporary profile goes when the run ends, and its log with it.
    std::string logPath = opts.LogPath.empty() ? exeDir + "melonade.log" : opts.LogPath;
    std::string cacheDir = opts.CacheDir.empty() ? exeDir + "cache" : opts.CacheDir;
    std::string screenshotDir = exeDir + "screenshots";
#ifndef _WIN32
    std::error_code portableEc;
    if (!Frontend::InstalledDataDir().empty() && !fs::exists(Frontend::PathFromUtf8(exeDir) / "portable.txt", portableEc))
    {
        if (opts.LogPath.empty())
            logPath = Frontend::PathToUtf8(profileDir / "melonade.log");
        if (opts.CacheDir.empty())
            cacheDir = Frontend::PathToUtf8(Frontend::XdgCacheDir());
        screenshotDir = Frontend::PathToUtf8(Frontend::XdgPicturesDir());
    }
#endif
    Frontend::LogFile = fopen(logPath.c_str(), "w");
    Frontend::Settings settings;
    settings.Load(profileDir);
#ifndef _WIN32
    // Linux keeps a profile's saved secrets in the keyring, outside its folder: a temporary profile's go with it, as on Windows
    struct TemporarySecrets
    {
        const fs::path& Dir;
        Frontend::Settings& Stored;
        bool Temporary;
        ~TemporarySecrets()
        {
            for (const char* key : {"desktop_ra_token", "desktop_ra_web_api_key"})
            {
                if (Temporary && !Stored.GetString(key, "").empty())
                    Frontend::ForgetSecret(Dir, key);
            }
        }
    } temporarySecrets {profileDir, settings, temporaryProfile};
#endif
    // the main window's vsync is the app's frame pacing switch now
    settings.RenameStored("desktop_vsync", "frame_pacing_vsync");
    for (const auto& [key, value] : opts.SettingOverrides)
        settings.Override(key, value);
    ApplySettings(opts, settings);
    printf("profile: %s%s\n", Frontend::PathToUtf8(profileDir).c_str(), temporaryProfile ? " (temporary)" : "");

    // the layouts (the built-in ones and the profile's layouts.json, the app's file) and the backgrounds they show
    Frontend::Layouts layouts;
    layouts.Load(profileDir);
    if (!opts.ExportLayouts.empty())
    {
        bool written = layouts.Write(Frontend::PathFromUtf8(opts.ExportLayouts));
        printf("layouts: %s %s\n", written ? "written to" : "couldn't write", opts.ExportLayouts.c_str());
        return written ? 0 : 1;
    }
    Frontend::Backgrounds backgrounds;
    backgrounds.Load(profileDir);
    const Frontend::LayoutChoice* runLayout = nullptr;
    if (!opts.LayoutArg.empty() && !(runLayout = layouts.FindByName(opts.LayoutArg)))
    {
        fprintf(stderr, "no layout called %s; there are:\n", opts.LayoutArg.c_str());
        for (const Frontend::LayoutChoice& c : layouts.All())
            fprintf(stderr, "  %s  %s%s\n", c.Id().c_str(), c.DisplayName.c_str(), c.Alias.empty() ? "" : (" (" + c.Alias + ")").c_str());
        return 1;
    }
    // its id too, to find it again after layouts.json changes (the layout editor, the list's copy and delete rebuild the list)
    std::string runLayoutId = runLayout ? runLayout->Id() : "";
    std::optional<std::string> runBackground;
    if (!opts.BackgroundArg.empty())
    {
        std::string key, error;
        if (!backgrounds.ResolveArgument(opts.BackgroundArg, key, error))
        {
            fprintf(stderr, "--background: %s\n", error.c_str());
            return 1;
        }
        runBackground = key;
    }
    // Layout priority: run's --layout, Lua script's, game's own, settings', then Default; a missing one falls through.
    std::string gameLayoutId, gameConfigKey;
    std::optional<std::string> gameRunLayoutId;
    // the layout a Lua script holds (LuaSession's LuaLayoutRequests), none for the player's
    std::optional<std::string> luaLayoutId;
    enum class LayoutFrom { Run, Script, Game, Global, Default };
    // [withScript] false: the player's layout, as a pick of theirs would change it
    auto resolveLayout = [&](LayoutFrom* from, bool withScript = true) -> const Frontend::LayoutChoice&
    {
        LayoutFrom source = LayoutFrom::Default;
        const Frontend::LayoutChoice* choice = runLayout;
        if (choice)
            source = LayoutFrom::Run;
        // A Lua layout beats the game's and settings' but not --layout; a manual pick ends it.
        if (!choice && withScript && luaLayoutId && (choice = layouts.Find(*luaLayoutId)))
            source = LayoutFrom::Script;
        bool runsGlobal = false;
        if (!choice && gameRunLayoutId)
        {
            source = LayoutFrom::Run;
            runsGlobal = gameRunLayoutId->empty() || !(choice = layouts.Find(*gameRunLayoutId));
        }
        if (!choice && !runsGlobal && !gameLayoutId.empty() && (choice = layouts.Find(gameLayoutId)))
            source = LayoutFrom::Game;
        if (!choice)
        {
            LayoutFrom global = runsGlobal ? LayoutFrom::Run : LayoutFrom::Global;
            std::string id = settings.GetString("input_layout_id", "");
            if (!id.empty() && (choice = layouts.Find(id)))
                source = global;
            else if (id.empty() && settings.Find("desktop_layout") && (choice = layouts.FindByName(settings.GetString("desktop_layout", ""))))
                source = global;
        }
        if (from)
            *from = source;
        return choice ? *choice : layouts.Default();
    };

    // the input mapping (input.json), with the controller mappings shipped next to the exe and the profile's own on top
    Frontend::Input input;
    input.Load(profileDir, opts.Hidden);
#ifdef _WIN32
    fs::path shippedDb = Frontend::PathFromUtf8(exeDir) / "gamecontrollerdb.txt";
#else
    // Linux: the install's share/melonadeDS/, else the source tree's
    fs::path shippedDb = Frontend::FindDataFile("gamecontrollerdb.txt", "gamecontrollerdb/gamecontrollerdb.txt");
#endif
    for (const fs::path& db : {shippedDb, profileDir / "gamecontrollerdb.txt"})
    {
        std::error_code dbError;
        if (!fs::exists(db, dbError))
            continue;
        int added = SDL_GameControllerAddMappingsFromFile(Frontend::PathToUtf8(db).c_str());
        if (added < 0)
            fprintf(stderr, "input: %s: %s\n", Frontend::PathToUtf8(db).c_str(), SDL_GetError());
        else
            printf("input: %d controller mappings from %s\n", added, Frontend::PathToUtf8(db).c_str());
    }
    input.RumbleEnabled = settings.GetBool("desktop_rumble", true);
    if (!opts.VirtualPad.empty() && !input.AttachVirtualPad(opts.VirtualPad))
        return 1;

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);

    // the main window, in its place for the mode the run starts in; with detached screens the second one opens once the context is made
    Frontend::ScreenWindows windows;
    Frontend::ScreenWindows::Options windowOptions;
    windowOptions.Hidden = opts.Hidden;
    windowOptions.VSync = FramePacingOn(opts);
    windowOptions.WindowScale = opts.WindowScale;
    // the default size from the command line's --wide (a game's own widescreen isn't known before it boots); the camera shows 192 rows
    windowOptions.TopW = opts.WideWidthArg.value_or(256);
    windowOptions.TopH = 192 + (opts.WideWidthArg && opts.WideWidthArg != 256 && opts.WideCameraArg != true ? 2 * opts.WideMarginArg : 0);
    windowOptions.MainOverride = opts.Window;
    windowOptions.SecondOverride = opts.Window2;
    windowOptions.SaveHiddenPlaces = opts.SaveHiddenPlaces;
    {
        // the default window's shape: the desktop arrangement's, or both screens stacked (the app's Default in portrait) for the others
        Frontend::BuiltInLayout shape = resolveLayout(nullptr).BuiltIn;
        windowOptions.DefaultShape = shape == Frontend::BuiltInLayout::Horizontal ? Frontend::Layout::Horizontal
            : shape == Frontend::BuiltInLayout::TopOnly ? Frontend::Layout::TopOnly
            : shape == Frontend::BuiltInLayout::BottomOnly ? Frontend::Layout::BottomOnly : Frontend::Layout::Vertical;
    }
    windows.SetLayout(resolveLayout(nullptr));
    windows.SetBackgroundOverride(runBackground, opts.BackgroundMode);
    SDL_Window* window = windows.CreateMain(settings, windowOptions);
    if (!window)
    {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    // the UI thread's context, which presents
    SDL_GLContext uiContext = SDL_GL_CreateContext(window);
    if (!uiContext)
    {
        fprintf(stderr, "can't make a GLES 3.2 context: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_MakeCurrent(window, uiContext);
    int missing = PcGl_Load([](const char* name) { return SDL_GL_GetProcAddress(name); });
    printf("GL: %s | %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER), glGetString(GL_SHADING_LANGUAGE_VERSION));
    if (missing)
        printf("GL: %d GLES 3.2 functions missing\n", missing);

    // Emulator thread context shares with the UI one but uses its own hidden window and device context.
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
    SDL_Window* emuWindow = SDL_CreateWindow("melonadeDS emulator", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 16, 16,
        SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext emuContext = emuWindow ? SDL_GL_CreateContext(emuWindow) : nullptr;
    if (!emuContext)
    {
        fprintf(stderr, "can't make the emulator's GLES 3.2 context: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    // SDL made the new context current here; it's the emulator thread's
    SDL_GL_MakeCurrent(emuWindow, nullptr);
    SDL_GL_MakeCurrent(window, uiContext);
    // the swap interval, the main window's fullscreen and the second window
    windows.Start(uiContext);

    Frontend::Presenter presenter;
    if (!presenter.Init())
    {
        fprintf(stderr, "can't set up the screen shaders\n");
        return 1;
    }
    presenter.SetRendererConfig(opts.Render);
    presenter.SetTiltShift(opts.TiltShift);
    presenter.SetBloom(opts.Bloom);
    presenter.SetDepthOfField(opts.DepthOfField);
    presenter.SetShade(opts.Shade);
    presenter.SetSun(opts.Sun);
    presenter.SetBackgrounds(&backgrounds);

    std::error_code ec;
    if (!cacheDir.empty())
        fs::create_directories(Frontend::PathFromUtf8(cacheDir), ec);
    if (ec)
    {
        fprintf(stderr, "compute cache: can't make %s (%s)\n", cacheDir.c_str(), ec.message().c_str());
        cacheDir.clear();
    }
    if (cacheDir.empty())
        printf("compute cache: none on disk this run, the Compute programs are built at each start\n");
    OpenGL::SetShaderCachePath(cacheDir.empty() ? std::string() : cacheDir + "/compute_programs.bin");

    // What the shared code needs from this frontend (FrontendContext.h), before an instance is made
    auto messenger = std::make_shared<Frontend::DesktopEventMessenger>();
    MelonDSAndroid::frontendContext.internalFilesDir = exeDir;
    MelonDSAndroid::frontendContext.eventMessenger = messenger;
    MelonDSAndroid::RetroAchievements::RetroAchievementsManager::EventMessenger = messenger;
    // OutputCapDeband is set before each frame from the presenter's report, or by --set.
    std::atomic_bool forcedOutputDeband = SetValue(opts.Sets, "OutputCapDeband", 0) != 0;
    MelonDSAndroid::setOutputDeband(forcedOutputDeband || presenter.DebandsOutput());

    // the game library (library.db in the profile), its scan on a worker thread once the library is first shown
    Frontend::Library library;
    library.PostToUi = [&](std::function<void()> task) { messenger->Post(std::move(task)); };
    library.SetFolders(settings.GetStringList("rom_search_dirs"), settings.IsOverridden("rom_search_dirs"));
    library.PretendTitleArt = opts.PretendTitleArt;
    library.PretendWideOneIn = opts.PretendWideOneIn;
    // Badge and game icon cache in the media folder; opened once RetroAchievements is.
    Frontend::BadgeCache badges;
    // the metadata and art sync, asked for after each scan (on the library's worker)
    Frontend::MetadataSync metadata;
    library.OnScanDone = [&] { metadata.Request(); };
    metadata.OnArtCleared = [&] { badges.Clear(); };
    library.Open(profileDir, Frontend::BannerLanguage());
    {
        Frontend::MetadataSync::Config config;
        config.NoSync = opts.NoSync;
        config.SyncNow = opts.SyncNow;
        if (opts.SyncBackoffMs > 0)
            config.BackoffMs = opts.SyncBackoffMs;
        auto base = [](std::string url) { while (!url.empty() && url.back() == '/') url.pop_back(); return url; };
        if (!opts.MetadataBaseUrl.empty())
            config.RaBase = config.MediaBase = base(opts.MetadataBaseUrl);
        if (!opts.ThumbnailsBaseUrl.empty())
            config.ThumbnailsBase = base(opts.ThumbnailsBaseUrl);
        if (!opts.DatUrl.empty())
            config.DatUrl = opts.DatUrl;
        // a generic User-Agent: the app and its version, nothing about the user
        config.UserAgent = "melonadeDS-desktop/" MELONADE_VERSION_NAME;
        // the key: the command line's for the run, else the one saved (settings.json's desktop_ra_web_api_key: DPAPI, or the keyring on Linux)
        std::string key = opts.RaWebApiKey;
        if (key.empty())
        {
            std::string stored = settings.GetString("desktop_ra_web_api_key", "");
            if (!stored.empty() && !Frontend::UnprotectSecret(profileDir, "desktop_ra_web_api_key", stored, key))
                fprintf(stderr, "metadata: the saved Web API key can't be read (another account's, or no keyring?); it's ignored\n");
        }
        metadata.Open(library, config, key, settings.GetBool("desktop_libretro_thumbnails", true));
        // --sync-now: the scan now (its end asks for the sync), whatever screen opens
        if (opts.SyncNow)
            library.EnsureScanned();
    }

    // the sound, through the SDL audio callback (Audio.h)
    Frontend::AudioOutput audio;
    auto audioConfig = [&]
    {
        Frontend::AudioOutput::Config config;
        config.Enabled = settings.GetBool("sound_enabled", true);
        config.Volume = std::clamp(settings.GetInt("volume", 256), 0, 256);
        config.Latency = settings.GetString("audio_latency", "medium");
        config.MuteFastForward = settings.GetBool("mute_fast_forward_audio", true);
        return config;
    };
    if (!opts.AudioTrace.empty())
        audio.TraceTo(opts.AudioTrace);
    if (!opts.AudioWav.empty())
        audio.RecordTo(opts.AudioWav);
    audio.Apply(audioConfig());

    // the controllers there now (a hidden run opens only its virtual one: Input::OpenController); the rest come as they're plugged in
    Frontend::Input::LogDriverHints();
    for (int i = 0; i < SDL_NumJoysticks(); i++)
    {
        std::string name;
        input.DescribeJoystick(i, name);
        input.OpenController(i);
    }

    // The game running now (none on the start screen); only the command line's ROM gets --state, --at and the like.
    MelonDSAndroid::MelonInstance* emu = nullptr;
    std::string romPath;
    bool commandLineGame = false;
    Frontend::SaveSlots slots;

    // Input the emulator thread applies before each frame, so scripted runs are frame exact.
    std::atomic<u32> keyMask = 0;
    std::atomic_bool stopRequested = false; // the core asked to stop (SignalStop)
    std::atomic_bool stateFailed = false;   // an --at state load failed: the run stops
    std::atomic_bool startFailed = false;   // the --state didn't load: nothing ran
    // Set by the UI thread before the emulator thread starts; read there until BeginSession runs.
    std::atomic_bool bootHardcore = false;
    std::atomic<u32> currentFrame = 0;
    // UI frames while no game frame runs (the start screen, a menu over the paused game), which --frames counts too
    std::atomic<u32> uiFrames = 0;
    bool touching = false, paused = false, running = true;
    // the right stick's touch cursor is tapping; fast forward held and toggled (the input mapping's)
    bool padTouching = false, ffHold = false, ffToggle = false;
    // the windows want drawing again (a layout, fit or filter change)
    bool redraw = false;
    // Fast forward on while held or toggled with no menu up, at fast_forward_speed_multiplier.
    std::function<void()> updateFastForward = [] {};
    // Bottom screen rect in its window's drawable, for --touch on the emulator thread.
    std::mutex touchLock;
    Frontend::Rect touchRect;
    bool scriptTouching = false; // emulator thread
    u32 presented = 0, presentedThisGame = 0;
    // GPU::Comp1x: presented frames with a screen the compositor drew at 1x, and the first one's number, for the run's summary
    u32 presentedAt1x = 0, firstPresentedAt1x = 0;
    FrameStats stats;
    // --gpu-sync: each game frame's present with its GPU work (the screen filters and the Lua passes), for the run's summary
    FrameStats presentStats;
    TitleStats titleStats;
    std::string statsLabel = RendererName(opts.Renderer);
    auto runStart = std::chrono::steady_clock::now();
    auto secondStart = runStart;
    // the renderer and scale of the game, which hotkeys, --at and the settings change; emulator thread (set before it starts)
    RendererType renderer = opts.Renderer;
    int scale = opts.Scale;
    std::vector<u32> screenshotBuffer(256 * 384);

    // WideMelon camera state wired as the app does (UI thread): launch, session, zoom, last render size.
    Frontend::WidescreenLaunch wideLaunch;
    int wideShowWidth = 0;
    int wideSession = 0;
    float wideStartZoom = 1.f;
    int wideRenderWidth = 256, wideRenderMargin = 0;
    std::optional<Frontend::WideWindow> lastWideWindow;
    // the right stick pans the camera (true) or moves the touch cursor; R3 switches, and each boot starts on the camera
    bool rightStickCamera = true;
    // the mouse's left button dragging the top screen's camera window, and where it was last (window points)
    bool cameraDragging = false;
    int cameraDragX = 0, cameraDragY = 0;
    Frontend::WideCameraCallbacks cameraCallbacks;
    // The zoom last picked by the hotkey; the camera starts there and the game's settings remember it.
    cameraCallbacks.OnZoomPicked = [&](int session, float zoom)
    {
        if (session != wideSession)
            return;
        wideStartZoom = zoom;
        Frontend::RomConfig config = library.GetConfig(gameConfigKey);
        if (config.WideCameraZoom != zoom)
        {
            config.WideCameraZoom = zoom;
            if (!library.SetConfig(gameConfigKey, config))
                fprintf(stderr, "wide camera: couldn't store the zoom in the game's settings\n");
        }
    };
    cameraCallbacks.OnCameraChanged = [&](float x, float zoom, float y)
    {
        if (emu)
            emu->updateWideCamera(x, zoom, y);
    };
    cameraCallbacks.GameScene = [&] { return emu ? emu->pollGameScene() : Frontend::GameScene::UNKNOWN; };
    // Render width the camera's zoom needs; setWideView takes it from any thread before the next frame.
    cameraCallbacks.OnRenderZoomNeeded = [&](int session, float zoom)
    {
        if (session != wideSession || !emu)
            return;
        int width = wideLaunch.GetRenderWidth(wideShowWidth, zoom), margin = wideLaunch.GetRenderMargin(wideShowWidth, zoom);
        if (width == wideRenderWidth && margin == wideRenderMargin)
            return;
        wideRenderWidth = width;
        wideRenderMargin = margin;
        emu->setWideView(width, margin);
        printf("wide camera: render zoom %g, width %d, margin %d\n", zoom, width, margin);
    };
    Frontend::WideCameraController camera(cameraCallbacks);
    // The game's Lua scripts: set up each boot, requests routed to arbiters on the UI thread.
    Frontend::LuaSession luaSession(profileDir);
    messenger->OnLuaScriptStopped = [&](int scriptId, const std::string& error) { luaSession.OnScriptStopped(scriptId, error); };
    messenger->OnLuaSwapScreens = [&](int scriptId, bool value) { luaSession.OnUiRequest(Frontend::LuaUiSetting::SwapScreens, scriptId, value); };
    messenger->OnLuaShowControls = [&](int scriptId, bool value) { luaSession.OnUiRequest(Frontend::LuaUiSetting::ShowControls, scriptId, value); };
    messenger->OnLuaFastForward = [&](int scriptId, bool value) { luaSession.OnUiRequest(Frontend::LuaUiSetting::FastForward, scriptId, value); };
    messenger->OnLuaSetLayout = [&](int scriptId, const std::optional<std::string>& key) { luaSession.OnLayoutRequest(scriptId, key); };
    messenger->OnLuaTiltShift = [&](int scriptId, const Frontend::TiltShift& request) { luaSession.OnTiltShift(scriptId, request); };
    messenger->OnLuaBloom = [&](int scriptId, const Frontend::Bloom& request) { luaSession.OnBloom(scriptId, request); };
    messenger->OnLuaDepthOfField = [&](int scriptId, const Frontend::DepthOfField& request) { luaSession.OnDepthOfField(scriptId, request); };
    messenger->OnLuaShade = [&](int scriptId, const Frontend::Shade& request) { luaSession.OnShade(scriptId, request); };
    messenger->OnLuaSun = [&](int scriptId, const Frontend::Sun& request) { luaSession.OnSun(scriptId, request); };
    messenger->OnLuaWideCamera = [&](int scriptId, const Frontend::WideCameraRequest& request) { luaSession.OnWideCamera(scriptId, request); };
    messenger->OnLuaStateLoaded = [&] { luaSession.OnStateLoaded(); };
    // on the emulator thread: wakes the session's writer
    messenger->OnLuaStorageSaved = [&] { luaSession.RequestDataSave(); };
    luaSession.Hooks.OnWideCameraChanged = [&](const Frontend::WideCameraRequest& request) { camera.SetScriptRequest(request); };
    // Makes a camera session for the booting game from its settings, with command-line flags over them.
    auto startWidescreen = [&](const Frontend::RomConfig& game)
    {
        std::optional<int> viewWidth = game.WideViewWidth;
        if (opts.WideWidthArg)
            viewWidth = *opts.WideWidthArg == 256 ? std::nullopt : opts.WideWidthArg;
        bool cameraOn = opts.WideCameraArg.value_or(game.WideCamera);
        std::optional<int> maxWidth = opts.WideCameraMaxArg ? opts.WideCameraMaxArg : game.WideCameraMaxWidth;
        // the software renderer only does the normal width
        wideLaunch = Frontend::ResolveWidescreenLaunch(viewWidth, cameraOn, maxWidth, game.WideCameraReturnToCenter, game.WideCameraZoomOnText,
            renderer != RendererType::Software);
        wideShowWidth = wideLaunch.IsWideSession() ? wideLaunch.ViewWidth : 0;
        wideStartZoom = opts.WideCameraZoomArg.value_or(game.ValidWideCameraZoom());
        wideSession++;
        // the app's getWideCameraSettings: none while it's off or has no room to zoom out past the shown width
        std::optional<Frontend::WideCameraSettings> settings;
        int maxRenderWidth = wideLaunch.GetMaxRenderWidth(wideShowWidth);
        if (wideLaunch.IsCameraOn() && wideShowWidth > 0 && maxRenderWidth > wideShowWidth)
            settings = Frontend::WideCameraSettings {wideShowWidth, wideLaunch.CameraReturnsToCenter, wideLaunch.CameraZoomsInOnText, maxRenderWidth};
        if (wideLaunch.IsCameraOn())
        {
            wideRenderWidth = wideLaunch.GetRenderWidth(wideShowWidth, wideStartZoom);
            wideRenderMargin = wideLaunch.GetRenderMargin(wideShowWidth, wideStartZoom);
        }
        else
        {
            // --wide-margin's rows without the camera, as before it
            wideRenderWidth = wideLaunch.IsWideSession() ? wideLaunch.ViewWidth : 256;
            wideRenderMargin = opts.WideMarginArg;
        }
        opts.WideWidth = wideRenderWidth;
        opts.WideMargin = wideRenderMargin;
        lastWideWindow.reset();
        camera.SetState({wideSession, settings, wideStartZoom});
        // no script of this session has asked anything yet (the last one's requests went as it ended)
        camera.SetScriptRequest(Frontend::WideCameraRequest());
        // the right stick pans the camera from the start of each game
        rightStickCamera = true;
        input.RightStickMovesCursor = !settings;
        if (!wideLaunch.IsWideSession())
            printf("widescreen: off%s\n", viewWidth && renderer == RendererType::Software ? " (the software renderer)" : "");
        else if (!settings)
            printf("widescreen: %d wide%s\n", wideShowWidth, wideLaunch.IsCameraOn() ? ", the camera off (its widest view isn't wider)" : "");
        else
            printf("widescreen: %d wide, the camera on (up to %d, zoom %g: rendered %d wide, margin %d)\n", wideShowWidth, maxRenderWidth,
                wideStartZoom, wideRenderWidth, wideRenderMargin);
    };

    // The command line's game and test runs end the app when the core stops; a game from the menus goes back to the library (main loop).
    Platform::StopReason stopReason = Platform::StopReason::Unknown;
    messenger->OnStop = [&](Platform::StopReason reason)
    {
        stopRequested = true;
        stopReason = reason;
        if (commandLineGame || opts.Hidden || opts.Frames != 0)
            running = false;
    };

    // UI thread: saves the newest frame (the last one the emulator pushed) at the internal resolution
    auto screenshot = [&](const std::string& path)
    {
        std::vector<u8> pixels;
        int w = 0, h = 0;
        Frame* frame = emu ? AcquireFrame(*emu, std::nullopt) : nullptr;
        bool ok = false;
        if (frame)
        {
            PrepareFrame(frame);
            ok = presenter.ReadFrame(Frontend::FrameView::Of(*frame), pixels, w, h, LuaDrawingsInStatePictures(settings));
            ReleaseFrame(frame);
        }
        if (ok && Frontend::WriteBMP(path.c_str(), pixels, w, h))
            printf("screenshot %s (%dx%d)\n", path.c_str(), w, h);
        else
            fprintf(stderr, "screenshot %s failed\n", path.c_str());
    };

    // emulator thread: [task] on the UI thread, waited for
    auto runOnUiThread = [&](std::function<void()> task)
    {
        std::promise<void> done;
        messenger->Post([&] { task(); done.set_value(); });
        done.get_future().wait();
    };

    // emulator thread: a new configuration for the renderer and scale (applied at the next frame), and the renderer line printed after it
    bool printRenderer = true;
    auto updateConfiguration = [&](MelonDSAndroid::MelonInstance& instance)
    {
        instance.updateConfiguration(MakeConfiguration(opts, renderer, scale));
        printRenderer = true;
    };

    // UI thread: a hotkey pressed with [mod] in the window [windowId] (0: the main one); set below, also run by --at key=
    std::function<void(SDL_Keycode key, Uint16 mod, Uint32 windowId)> hotkey;

    // --camera-dump's file: written on the emulator thread (AfterFrame), closed after emuThread below has stopped
    std::unique_ptr<FILE, int (*)(FILE*)> cameraDump(nullptr, fclose);
    u32 cameraDumpSwaps = 0;
    if (!opts.CameraDumpPath.empty())
    {
        cameraDump.reset(fopen(opts.CameraDumpPath.c_str(), "w"));
        if (!cameraDump)
            fprintf(stderr, "--camera-dump: can't write %s\n", opts.CameraDumpPath.c_str());
    }
    // --list-textures' file: written on the emulator thread (AfterFrame), closed after emuThread below has stopped
    std::unique_ptr<FILE, int (*)(FILE*)> textureList(nullptr, fclose);
    u32 textureListFrames = 0;
    if (!opts.ListTexturesPath.empty())
    {
        textureList.reset(fopen(opts.ListTexturesPath.c_str(), "w"));
        if (!textureList)
            fprintf(stderr, "--list-textures: can't write %s\n", opts.ListTexturesPath.c_str());
    }
    // --camera-shown's file: written on the UI thread (present below), once per frame sequence
    std::unique_ptr<FILE, int (*)(FILE*)> cameraShown(nullptr, fclose);
    u64 cameraShownSequence = 0;
    if (!opts.CameraShownPath.empty())
    {
        cameraShown.reset(fopen(opts.CameraShownPath.c_str(), "w"));
        if (!cameraShown)
            fprintf(stderr, "--camera-shown: can't write %s\n", opts.CameraShownPath.c_str());
    }

    // before the emulator thread, which reads its tracker, so it goes after it
    Frontend::VsyncSource vsyncSource;
    Frontend::EmulatorThread emuThread;

    // RetroAchievements (achievements/Achievements.h): its client and workers, and the token login with the run's token or the saved one
    Frontend::Achievements achievements;
    {
        Frontend::Achievements::Config config;
        config.Disabled = opts.NoRa;
        config.Host = opts.RaHost;
        config.UserName = settings.GetString("ra_username", "");
        std::string stored = settings.GetString("desktop_ra_token", "");
        if (!stored.empty() && !Frontend::UnprotectSecret(profileDir, "desktop_ra_token", stored, config.Token))
            fprintf(stderr, "ra: the saved login can't be read (another account's, or no keyring?); logged out\n");
        config.RunUserName = opts.RaUser;
        config.RunToken = opts.RaToken;
        config.HardcoreRun = opts.RaHardcore;
        config.RichPresence = settings.GetBool("ra_rich_presence", true);
        Frontend::Achievements::Hooks hooks;
        hooks.PostToUi = [&](std::function<void()> task) { messenger->Post(std::move(task)); };
        hooks.PostToEmulator = [&](std::function<void()> task) { emuThread.Post([task](MelonDSAndroid::MelonInstance&) { task(); }); };
        hooks.SaveToken = [&](const std::string& userName, const std::string& token)
        {
            std::string protectedToken = Frontend::ProtectSecret(profileDir, "desktop_ra_token", token);
            settings.SetStored("ra_username", picojson::value(userName));
            if (protectedToken.empty())
                fprintf(stderr, "ra: the login couldn't be stored safely; it's kept for this run only\n");
            else
                settings.SetStored("desktop_ra_token", picojson::value(protectedToken));
            settings.Save();
            printf("settings: ra_username = %s, desktop_ra_token = (encrypted)\n", userName.c_str());
        };
        hooks.ClearToken = [&]
        {
            Frontend::ForgetSecret(profileDir, "desktop_ra_token");
            settings.SetStored("desktop_ra_token", picojson::value(std::string()));
            settings.Save();
            printf("settings: desktop_ra_token removed\n");
        };
        achievements.Open(config, std::move(hooks));
    }
    // the UI thread's copy of the events it takes each pass (Achievements::DrainEvents), printed and handed to the menus
    std::vector<Frontend::AchievementEvent> achievementEvents;
    // the badge cache's workers, with RetroAchievements (none with --no-ra)
    if (achievements.IsEnabled())
        badges.Open(library.ProfileDir() / "media", "melonadeDS-desktop/" MELONADE_VERSION_NAME);
    // the game stopped (stopGame): the menus drop its indicators and popups; set once the menus are there
    std::function<void()> onAchievementSessionEnd = [] {};
    // the session's game got its answer (loaded, none, failed), which --open pause/achievements waits for
    bool raLoadSettled = false;
    // Applies frame pacing (vsync thread, swap interval, emulator pacing) at start and on settings change.
    bool framePacingRan = false; // the vsync thread ran in this run: the summary has a pacing line
    auto applyFramePacing = [&]
    {
        bool on = FramePacingOn(opts);
        if (on)
            vsyncSource.Start(window);
        else
            vsyncSource.Stop();
        framePacingRan = framePacingRan || vsyncSource.IsRunning();
        windows.SetVSync(on);
        emuThread.SetFramePacing(vsyncSource.IsRunning() ? vsyncSource.Tracker() : nullptr, on, opts.FrameBuffer);
    };
    applyFramePacing();
    Frontend::EmulatorThread::Callbacks callbacks;
    callbacks.OnStart = [&](MelonDSAndroid::MelonInstance& instance)
    {
        SetDateTime(opts, *instance.getNds());
        // as LuaEngine::wantsDepth: the depth of field, shading, sun shadows, haze, a 3D-only glow and the lights read the depth
        bool bloomWantsDepth = opts.Bloom && (opts.Bloom->HasHaze() || (opts.Bloom->HasBloom() && (opts.Bloom->OnlyThreeD || opts.Bloom->Lights)));
        instance.setDepthWanted(opts.DepthOfField.has_value() || opts.Shade.has_value() || opts.Sun.has_value() || bloomWantsDepth
                                || !opts.DepthShotPath.empty() || !opts.DepthRawPath.empty());
        // and the characters' own shadows the core draws for it, as melon.screen.sun has it draw them
        if (opts.Sun)
            instance.setFrontendSun({true, opts.Sun->Direction, opts.Sun->Up});
        // with the guard band that goes with it, which the core only renders while that sun is on
        instance.setFrontendSunGuard(opts.SunGuard, opts.SunGuardOnAllSides);
        instance.setDebugViewShift(opts.WideShiftX, opts.WideShiftY);
        instance.setFrontendHiddenTextures(opts.HiddenTextures);
        instance.setFrontendLightTextures(opts.LightTextures);
        instance.setFrontendUiTextures(opts.UiTextures);
        instance.setFrontendFocusTextures(opts.FocusTextures);
        // the savestates' achievement progress is rc_client's (before a --state loads, so its progress goes there)
        if (achievements.IsEnabled())
            instance.setAchievementsProgressHandler(&achievements);
        if (commandLineGame && !opts.StatePath.empty() && bootHardcore)
            fprintf(stderr, "ra: --state ignored in hardcore mode\n");
        else if (commandLineGame && !opts.StatePath.empty() && !LoadStateFile(opts, instance, opts.StatePath))
        {
            startFailed = true;
            return false;
        }
        return true;
    };
    // Hardcore state on any thread: the session's once begun, else what the game booted with.
    auto hardcoreNow = [&] { return achievements.GetSession().Active ? achievements.IsHardcoreSession() : bootHardcore.load(); };
    int lastShadowMode = 0, lastScene = -2;
    bool lastWideField = false;
    std::vector<s16> audioBuf(2 * 1024);
    callbacks.BeforeFrame = [&](MelonDSAndroid::MelonInstance& instance, u32 frame)
    {
        if (stopRequested || (opts.Frames && frame + uiFrames >= opts.Frames))
            return false;
        // the trim a (re)started audio stream asked for, at the frame's start
        if (audio.IsOpen())
            audio.BeforeFrame(instance);

        // Send the whole key mask every frame; a reset or state load changes core keys behind the instance's back.
        u32 mask = keyMask | (commandLineGame ? Frontend::PressMask(opts.Presses, frame) : 0);
        for (u32 bit = 0; bit < 12; bit++)
            (mask & (1u << bit)) ? instance.pressKey(bit) : instance.releaseKey(bit);

        // --touch: a point of the bottom screen's window, through the same mapping as the mouse
        if (commandLineGame && !opts.Touches.empty())
        {
            bool held = false;
            for (const Options::Touch& touch : opts.Touches)
            {
                if (frame < touch.From || frame > touch.To)
                    continue;
                Frontend::Rect r;
                {
                    std::lock_guard guard(touchLock);
                    r = touchRect;
                }
                int tx = r.W > 0 ? (int)((touch.X - r.X) / r.W * 256) : -1, ty = r.H > 0 ? (int)((touch.Y - r.Y) / r.H * 192) : -1;
                if (tx < 0 || tx > 255 || ty < 0 || ty > 191)
                {
                    if (frame == touch.From)
                        printf("touch %.0f,%.0f at frame %u: off the bottom screen\n", touch.X, touch.Y, frame);
                    continue;
                }
                if (frame == touch.From)
                    printf("touch %.0f,%.0f at frame %u: DS %d,%d\n", touch.X, touch.Y, frame, tx, ty);
                instance.touchScreen((u16)tx, (u16)ty);
                held = true;
                break;
            }
            if (!held && scriptTouching)
                instance.releaseScreen();
            scriptTouching = held;
        }

        for (const Options::At& at : opts.Ats)
        {
            if (!commandLineGame || at.Frame != frame)
                continue;
            if (at.Action == "reset")
            {
                instance.reset();
                SetDateTime(opts, *instance.getNds());
            }
            else if (at.Action == "state")
            {
                if (opts.StatePath.empty())
                    fprintf(stderr, "--at %u:state: no state to load\n", at.Frame);
                else if (hardcoreNow())
                    fprintf(stderr, "ra: --at %u:state ignored in hardcore mode\n", at.Frame);
                else if (!LoadStateFile(opts, instance, opts.StatePath))
                {
                    fprintf(stderr, "--at %u:state: the state didn't load, stopping\n", at.Frame);
                    stateFailed = true;
                    return false;
                }
            }
            else if (at.Action.rfind("save=", 0) == 0)
                SaveStateFile(instance, at.Action.substr(5));
            else if (at.Action.rfind("scale=", 0) == 0)
            {
                scale = std::clamp(atoi(at.Action.c_str() + 6), 1, 16);
                updateConfiguration(instance);
            }
            else if (at.Action.rfind("shot=", 0) == 0)
            {
                std::string path = at.Action.substr(5);
                runOnUiThread([&] { screenshot(path); });
            }
            else if (at.Action.rfind("key=", 0) == 0)
            {
                // a hotkey as if it was typed in the main window: key=F9, key=ctrl+r, key=shift+f11
                std::string name = at.Action.substr(4);
                Uint16 mod = KMOD_NONE;
                for (;;)
                {
                    if (_strnicmp(name.c_str(), "ctrl+", 5) == 0) { mod |= KMOD_LCTRL; name.erase(0, 5); }
                    else if (_strnicmp(name.c_str(), "shift+", 6) == 0) { mod |= KMOD_LSHIFT; name.erase(0, 6); }
                    else if (_strnicmp(name.c_str(), "alt+", 4) == 0) { mod |= KMOD_LALT; name.erase(0, 4); }
                    else break;
                }
                SDL_Keycode key = SDL_GetKeyFromName(name.c_str());
                if (key == SDLK_UNKNOWN)
                    fprintf(stderr, "--at %u:%s: unknown key\n", at.Frame, at.Action.c_str());
                else
                    runOnUiThread([&] { hotkey(key, mod, 0); input.TypeKeyHotkeys(key, mod); });
            }
            else if (at.Action == "renderer=soft" || at.Action == "renderer=gl" || at.Action == "renderer=compute")
            {
                renderer = at.Action == "renderer=gl" ? RendererType::OpenGL
                         : at.Action == "renderer=compute" ? RendererType::Compute : RendererType::Software;
                updateConfiguration(instance);
            }
            else if (!ApplySet(instance.getNds()->GPU, at.Action))
                fprintf(stderr, "unknown --at %u:%s (see --list-sets)\n", at.Frame, at.Action.c_str());
            else if (at.Action.rfind("OutputCapDeband=", 0) == 0)
            {
                forcedOutputDeband = SetValue({at.Action}, "OutputCapDeband", 0) != 0;
                MelonDSAndroid::setOutputDeband(forcedOutputDeband);
            }
            printf("at frame %u: %s\n", at.Frame, at.Action.c_str());
        }
        return true;
    };
    callbacks.AfterFrame = [&](MelonDSAndroid::MelonInstance& instance, u32 frame, u32 lines, double workMs)
    {
        NDS& nds = *instance.getNds();
        RendererType current = DesktopRenderer(instance.getCurrentRenderer());
        if (printRenderer)
        {
            printf("renderer: %s, scale %d, width %d, margin %d\n", RendererName(current), ActiveScale(instance), opts.WideWidth, opts.WideMargin);
            printRenderer = false;
        }
        stats.Add(workMs);
        statsLabel = RendererName(current);
        {
            std::lock_guard guard(titleStats.Lock);
            titleStats.Second.Add(workMs);
            titleStats.Renderer = current;
            titleStats.Scale = ActiveScale(instance);
        }
        currentFrame = frame + 1;

        if (cameraDump)
        {
            const GPU3D::CameraLog* log = nds.GPU.GPU3D.GetCameraLog();
            if (log && log->Swaps != cameraDumpSwaps)
            {
                DumpCameraScene(cameraDump.get(), frame, *log);
                cameraDumpSwaps = log->Swaps;
            }
        }

        if (textureList)
        {
            // asked for again every frame, so a renderer switched to lists too
            Renderer3D& renderer = nds.GPU.GetRenderer3D();
            renderer.SetTextureListing(true);
            const TextureList* list = renderer.GetTextureList();
            if (list && list->Frames != textureListFrames)
            {
                ListTextures(textureList.get(), frame, *list);
                textureListFrames = list->Frames;
            }
        }

        if (opts.GameState)
        {
            // MelonInstance::applyShadow2DMode turns the GPU 2D shadow on and off around a Gen 4 game's battles before the frame
            int mode = nds.GPU.Shadow2D ? nds.GPU.Shadow2D->Mode : 0;
            if (mode != lastShadowMode)
            {
                printf("frame %u: GPU 2D shadow mode %d\n", frame, mode);
                lastShadowMode = mode;
            }
            // and the field edge carry on the overworld
            if (nds.GPU.WideFieldEdges != lastWideField)
            {
                printf("frame %u: field edge carry %s\n", frame, nds.GPU.WideFieldEdges ? "on" : "off");
                lastWideField = nds.GPU.WideFieldEdges;
            }
            // Polled every frame, as the camera does
            int scene = instance.pollGameScene();
            if (scene != lastScene)
            {
                const char* name = MelonDSAndroid::GameState::getSceneName(scene);
                printf("frame %u: game state %s\n", frame, name ? name : "unknown");
                lastScene = scene;
            }
        }

        // the audio callback reads the core's audio itself; without sound it's dropped, so the ring doesn't sit full
        if (audio.IsOpen())
            audio.AfterFrame(instance);
        else
            while (instance.readAudioOutput(audioBuf.data(), (int)audioBuf.size() / 2) > 0) {}

        // the achievements' frame, on the memory this frame left
        achievements.DoFrame(AchievementsMemory(nds), frame);
    };
    // rc_client's timers (an unlock's retry, the pings) while the game is paused; without RetroAchievements the parked thread just waits
    if (achievements.IsEnabled())
        callbacks.OnIdle = [&](MelonDSAndroid::MelonInstance& instance) { achievements.Idle(AchievementsMemory(*instance.getNds())); };
    callbacks.OnStop = [&](MelonDSAndroid::MelonInstance& instance)
    {
        instance.setAchievementsProgressHandler(nullptr);
        OpenGL::ShaderCacheStats cacheStats;
        OpenGL::SaveShaderCache(cacheStats);
    };
    emuThread.SetLimitFps(!opts.Unthrottled);
    emuThread.SetGpuSync(opts.GpuSync);

    // Recompute --touch's rect after anything that moves the bottom screen.
    auto refreshTouchRect = [&]
    {
        Frontend::Rect r = windows.BottomRect();
        std::lock_guard guard(touchLock);
        touchRect = r;
    };
    // the windows on the layout resolveLayout picks now
    auto applyLayout = [&]
    {
        windows.SetLayout(resolveLayout(nullptr));
        refreshTouchRect();
    };
    // A layout picked while playing is stored where the active one came from; --layout stays run-only.
    auto pickLayout = [&](const std::string& id)
    {
        const Frontend::LayoutChoice* choice = layouts.Find(id);
        if (!choice)
            return;
        // the player's pick wins over a script's layout
        luaSession.OnPlayerPickedLayout();
        LayoutFrom from;
        resolveLayout(&from, false);
        if (from == LayoutFrom::Run && runLayout)
        {
            runLayout = choice;
            runLayoutId = choice->Id();
        }
        else if (from == LayoutFrom::Run)
            gameRunLayoutId = id;
        else if (from == LayoutFrom::Game)
        {
            Frontend::RomConfig config = library.GetConfig(gameConfigKey);
            config.LayoutId = id;
            if (!library.SetConfig(gameConfigKey, config))
                fprintf(stderr, "layout: couldn't store it in the game's settings; it holds for this run\n");
            gameLayoutId = id;
        }
        else
            settings.Set("input_layout_id", picojson::value(id));
        printf("layout picked for the %s\n", from == LayoutFrom::Run ? "run" : from == LayoutFrom::Game ? "game" : "settings");
        applyLayout();
    };

    // Scripts for a boot: --lua-script files, else the game's enabled scripts from its linked folder.
    auto makeLuaLaunch = [&](bool commandLine, MelonDSAndroid::MelonInstance& instance)
    {
        Frontend::LuaLaunch launch;
        if (commandLine && !opts.LuaScriptPaths.empty())
        {
            for (const std::string& file : opts.LuaScriptPaths)
            {
                fs::path scriptPath = Frontend::PathFromUtf8(file);
                std::string name = Frontend::PathToUtf8(scriptPath.filename());
                launch.Scripts.emplace_back(name, Frontend::LuaScriptStorage::ReadScriptFile(scriptPath));
                launch.StoredOptions[name] = opts.LuaOptions;
                // top-level names in the first one's folder, which aren't modules there either
                launch.ContentScriptPaths.insert(name);
                printf("Lua script: %s\n", file.c_str());
            }
            std::error_code pathError;
            fs::path first = fs::absolute(Frontend::PathFromUtf8(opts.LuaScriptPaths[0]), pathError);
            if (!pathError)
                launch.ContentFolder = first.parent_path();
            launch.SavesOptions = false;
        }
        else
        {
            Frontend::RomConfig config = library.GetConfig(gameConfigKey);
            std::optional<fs::path> folder;
            if (!config.LuaScriptFolder.empty())
                folder = Frontend::PathFromUtf8(config.LuaScriptFolder);
            std::optional<std::vector<std::string>> folderNames;
            bool isListingComplete = true;
            if (folder)
            {
                if (auto listed = Frontend::LuaScriptStorage::ListScripts(*folder))
                {
                    folderNames.emplace();
                    for (const Frontend::LuaScriptStorage::ScriptFile& script : listed->Scripts)
                        folderNames->push_back(script.Name);
                    isListingComplete = listed->IsComplete;
                    if (!isListingComplete)
                        fprintf(stderr, "lua: the script folder couldn't be listed whole: scripts in its subfolders that aren't listed are kept\n");
                }
                else
                    fprintf(stderr, "lua: the game's script folder %s can't be read, so its script list stays as it was\n",
                        config.LuaScriptFolder.c_str());
            }
            std::vector<Frontend::RomLuaScript> synced =
                Frontend::LuaScriptFolderSync::Sync(config.LuaScripts, folder.has_value(), folderNames, isListingComplete);
            if (synced != config.LuaScripts)
            {
                config.LuaScripts = synced;
                if (!library.SetConfig(gameConfigKey, config))
                    fprintf(stderr, "lua: couldn't store the game's script list\n");
            }
            std::vector<std::string> enabled;
            for (const Frontend::RomLuaScript& script : synced)
            {
                // every script the game has, enabled or not, is left out of the modules
                launch.ContentScriptPaths.insert(script.FileName);
                if (!script.Enabled)
                    continue;
                enabled.push_back(script.FileName);
                launch.StoredOptions[script.FileName] = script.Options;
            }
            if (!enabled.empty())
                launch.Scripts = Frontend::LuaScriptStorage::ReadScripts(folder, enabled);
            launch.ContentFolder = folder;
        }
        // where the scripts' saved data is kept: by the cart's game code, or for homebrew's placeholder codes by the game's settings key
        std::optional<std::string> gameCode;
        if (NDSCart::CartCommon* cart = instance.getNds()->NDSCartSlot.GetCart())
            gameCode = std::string(cart->GetHeader().GameCode, strnlen(cart->GetHeader().GameCode, 4));
        launch.DataGameKey = Frontend::LuaScriptDataStore::GetGameKey(gameCode, gameConfigKey);
        // the app's areSaveStateLoadsAllowed: not in hardcore (where no script runs at all, as in the app)
        launch.AreStateLoadsAllowed = !bootHardcore.load();
        return launch;
    };

    // The game's camera and layout undone: when it stops, or when its boot fails after it set them.
    auto resetGameView = [&]
    {
        // the camera off, its session over (a pick or a resize still on its way is dropped), and the scripts' requests with it
        wideSession++;
        camera.SetState({wideSession, std::nullopt, 1.f});
        lastWideWindow.reset();
        cameraDragging = false;
        input.RightStickMovesCursor = true;
        gameLayoutId.clear();
        gameRunLayoutId.reset();
        applyLayout();
    };
    // Boots [path] (UTF-8); the command line's game also gets --gba, --state, --at, --press, --touch; false on failure.
    auto stopGame = [&]
    {
        if (!emu)
            return;
        // the audio callback lets go of the instance first
        audio.SetInstance(nullptr);
        input.StopRumble();
        // out of the frame loop, still serving what the emulator thread may wait for, then the instance goes on its thread
        emuThread.RequestFinish();
        while (!emuThread.IsFinished())
        {
            messenger->Drain();
            SDL_Delay(1);
        }
        emuThread.Stop();
        emu = nullptr;
        // the achievements' game unloaded, now that no frame can run
        achievements.EndSession();
        onAchievementSessionEnd();
        bootHardcore = false;
        // the scripts' last storage saved, their requests undone, and their events still on the way dropped
        messenger->EndLuaSession();
        luaSession.End();
        romPath.clear();
        slots.Clear();
        commandLineGame = false;
        touching = false;
        paused = false;
        keyMask = 0;
        padTouching = false;
        ffToggle = false;
        updateFastForward();
        windows.UpdateTitles("");
        resetGameView();
        // back to the library: the sync that was held off, or asked for meanwhile
        metadata.GameEnded();
        // with the process's handle count, so a leak over many boots shows
#ifdef _WIN32
        DWORD handles = 0;
        GetProcessHandleCount(GetCurrentProcess(), &handles);
        printf("game stopped (%lu handles)\n", (unsigned long)handles);
#else
        printf("game stopped\n");
#endif
    };
    // Why the last boot failed, in words for a toast.
    std::string bootError;
    // [romFile] is the file to load when it is not [path]; [path] names the game (its save and slots).
    auto bootGame = [&](const std::string& path, bool commandLine, std::string romFile = "") -> bool
    {
        stopGame();
        bootError.clear();
        if (romFile.empty())
        {
            std::string error;
            romFile = library.PrepareNow(path, error);
            if (romFile.empty())
            {
                fprintf(stderr, "can't open %s: %s\n", path.c_str(), error.c_str());
                return false;
            }
        }
        // the settings as they are now (the menus may have changed them), with the command line's on top
        ApplySettings(opts, settings);
        renderer = opts.Renderer;
        scale = opts.Scale;
        presenter.SetRendererConfig(opts.Render);
        // what the library waited to write (its last focused game)
        settings.SaveIfChanged();

        // Game settings from library.db, then --rom-config, --console, DSiWare DSi, then the game's own, in that order.
        Frontend::Library::Identity identity = library.IdentityFor(path, romFile);
        Frontend::RomConfig stored = library.GetConfig(Frontend::Library::ConfigKey(identity.RaHash, path));
        Frontend::RomConfig game = stored;
        bool consoleArg = false;
        for (const auto& [key, value] : opts.RomConfigOverrides)
        {
            std::string error;
            game.Apply(key, value, error);
            consoleArg |= key == "console";
        }
        const char* consoleFrom = "the Console setting";
        using Console = Frontend::RomConfig::Console;
        if (consoleArg && game.ConsoleType != Console::Default)
        {
            opts.ConsoleType = game.ConsoleType == Console::Dsi ? 1 : 0;
            consoleFrom = "--rom-config";
        }
        else if (consoleArg || settings.IsOverridden("console_type"))
            consoleFrom = consoleArg ? "the Console setting (--rom-config console=default)" : "--console";
        else if (identity.DsiWare)
        {
            opts.ConsoleType = 1;
            consoleFrom = "DSiWare";
        }
        else if (stored.ConsoleType != Console::Default)
        {
            opts.ConsoleType = stored.ConsoleType == Console::Dsi ? 1 : 0;
            consoleFrom = "the game's settings";
        }
        printf("game settings: %s%s (by %s); boots as %s (%s)\n", game.Describe().c_str(), opts.RomConfigOverrides.empty() ? "" : " with --rom-config",
            identity.RaHash.empty() ? "path" : identity.RaHash.c_str(), opts.ConsoleType == 1 ? "DSi" : "DS", consoleFrom);
        // The game's own layout while it runs; --layout still wins.
        gameLayoutId = stored.LayoutId;
        gameConfigKey = Frontend::Library::ConfigKey(identity.RaHash, path);
        gameRunLayoutId.reset();
        for (const auto& [key, value] : opts.RomConfigOverrides)
        {
            if (key == "layout")
                gameRunLayoutId = game.LayoutId;
        }
        if (!gameLayoutId.empty() && !layouts.Find(gameLayoutId))
            printf("game settings: its layout %s isn't in layouts.json, so the global one shows\n", gameLayoutId.c_str());
        applyLayout();
        startWidescreen(game);
        // from here a failed boot undoes the game's layout and camera, as a stop does
        auto bootFailed = [&]
        {
            resetGameView();
            return false;
        };

        // The console, as before the shared code: FreeBIOS and a generated firmware unless --bios says otherwise
        std::unique_ptr<NDSArgs> args;
        if (opts.ConsoleType == 1)
        {
            // a DSi, as the app boots one (EmulatorArgsBuilder): BIOS, firmware and NAND from the DSi folder, the DS BIOS from the DS one
            if (opts.DsiBiosDir.empty() || !settings.GetBool("use_custom_bios", false) || settings.GetString("bios_dir", "").empty())
            {
                fprintf(stderr, "DSi mode needs the custom BIOS on, with the DS BIOS folder and the DSi BIOS folder (bios9.bin, bios7.bin, "
                    "firmware.bin, nand.bin) set\n");
                bootError = "DSi mode needs the custom BIOS and the DSi BIOS folder (Settings > Emulation)";
                return bootFailed();
            }
            std::string ds = settings.GetString("bios_dir", ""), dsi = opts.DsiBiosDir;
            opts.Dsi = {dsi + "/bios9.bin", dsi + "/bios7.bin", dsi + "/firmware.bin", dsi + "/nand.bin", ds + "/bios9.bin", ds + "/bios7.bin"};
            auto config = MakeConfiguration(opts, renderer, scale);
            config->userInternalFirmwareAndBios = false;
            std::optional<std::unique_ptr<NDSArgs>> built = MelonDSAndroid::BuildArgsFromConfiguration(*config, 0);
            if (!built || !*built)
            {
                fprintf(stderr, "the DSi BIOS, firmware or NAND in %s didn't load\n", dsi.c_str());
                bootError = "The DSi BIOS, firmware or NAND didn't load";
                return bootFailed();
            }
            args = std::move(*built);
        }
        else
            args = std::make_unique<NDSArgs>();
#ifdef JIT_ENABLED
        // the app's JIT settings (block size 32), but fast memory only on request
        args->JIT = std::nullopt;
        if (opts.Jit)
        {
            JITArgs jit;
            jit.FastMemory = opts.FastMem;
            args->JIT = jit;
        }
#else
        args->JIT = std::nullopt;
#endif
        args->OutputSampleRate = 48000.0;
        bool haveFirmware = opts.ConsoleType == 1;
        if (opts.ConsoleType == 0 && !Frontend::LoadBiosDir(opts.BiosDir, *args, haveFirmware))
            return bootFailed();
        if (!haveFirmware)
            args->Firmware = Firmware(0);
        if (!haveFirmware && opts.BootScreen)
        {
            fprintf(stderr, "--boot-screen needs the official BIOS and firmware (--bios)\n");
            opts.BootScreen = false;
        }

        // Set Comp1x before the first frame so the run's frames do not depend on when the UI first presents.
        MelonDSAndroid::setHalvesAt1xSupported(presenter.CanDrawHalvesAt1x(windows.SurfaceCount()));
        auto instance = std::make_unique<MelonDSAndroid::MelonInstance>(0, MakeConfiguration(opts, renderer, scale), std::move(args),
            std::make_shared<Net>(), std::make_unique<MelonDSAndroid::ScreenshotRenderer>(screenshotBuffer.data()), opts.ConsoleType);
        instance->setDebugOverrides(ApplySwitches(opts, *instance->getNds()));

        // Test runs copy the save into the temp profile so they never write a real save.
        std::string savePath = Frontend::PathToUtf8(Frontend::PathFromUtf8(path).replace_extension(".sav"));
        if (commandLine && !opts.SavePath.empty())
            savePath = opts.SavePath;
        else if (temporaryProfile)
        {
            fs::path copy = profileDir / "saves" / Frontend::PathFromUtf8(path).filename().replace_extension(".sav");
            std::error_code saveError;
            fs::create_directories(copy.parent_path(), saveError);
            if (!fs::exists(copy, saveError) && fs::exists(Frontend::PathFromUtf8(savePath), saveError))
                fs::copy_file(Frontend::PathFromUtf8(savePath), copy, saveError);
            savePath = Frontend::PathToUtf8(copy);
        }
        std::vector<u8> sav;
        if (ReadFile(savePath, sav) && !sav.empty())
            printf("save: %s\n", savePath.c_str());
        if (!EnsureSaveFile(savePath) || !instance->loadRom(romFile, savePath))
        {
            fprintf(stderr, "can't load ROM %s with the save %s (not a DS ROM the core can parse, or a file it can't read or write)\n",
                romFile.c_str(), savePath.c_str());
            return bootFailed();
        }
        // The GBA slot: the command line's --gba for its game, else the game's own setting (empty by default, as in the app)
        using Slot = Frontend::RomConfig::GbaSlot;
        Slot slot = game.Gba;
        std::string gbaRom = game.GbaRomPath;
        if (commandLine && !opts.GbaRomPath.empty())
        {
            slot = opts.GbaRomPath == "rumble" ? Slot::RumblePak : Slot::GbaRom;
            gbaRom = opts.GbaRomPath;
        }
        if (slot == Slot::RumblePak)
        {
            instance->loadRumblePak();
            printf("GBA slot: Rumble Pak\n");
        }
        else if (slot == Slot::MemoryExpansion)
        {
            instance->loadGbaMemoryExpansion();
            printf("GBA slot: Memory expansion\n");
        }
        else if (slot == Slot::GbaRom && gbaRom.empty())
            fprintf(stderr, "GBA slot: no GBA ROM chosen, so it's empty\n");
        else if (slot == Slot::GbaRom)
        {
            // its save next to it, as --gba has always done
            std::string gbaSave = Frontend::PathToUtf8(Frontend::PathFromUtf8(gbaRom).replace_extension(".sav"));
            if (!EnsureSaveFile(gbaSave) || !instance->loadGbaRom(gbaRom, gbaSave))
                fprintf(stderr, "%s isn't a GBA ROM the core can parse\n", gbaRom.c_str());
            else
                printf("GBA slot: %s\n", gbaRom.c_str());
        }
        // hardcore is decided here, as BeginSession will decide it once the thread runs: no scripts and no state loads then, as the app
        bootHardcore = achievements.WouldStartHardcore(settings.GetBool("ra_hardcore_enabled", false));
        if (bootHardcore && commandLine && !opts.LuaScriptPaths.empty())
            fprintf(stderr, "ra: --lua-script ignored in hardcore mode\n");
        // the scripts, before the emulator thread starts, whose MelonInstance::start() loads them with the game
        luaSession.Start(*instance, bootHardcore ? Frontend::LuaLaunch() : makeLuaLaunch(commandLine, *instance), windows.IsSwapped());
        emu = instance.get();
        romPath = path;
        commandLineGame = commandLine;
        // no sync while a game runs (one running stops), as the app's EmulatorViewModel
        metadata.GameStarted();
        // the slots: --state-dir for the command line's game only; otherwise next to the ROM, or in a test run in the profile
        fs::path stateDir = commandLine && !opts.StateDir.empty() ? Frontend::PathFromUtf8(opts.StateDir)
            : temporaryProfile ? profileDir / "states" : fs::path();
        if (!stateDir.empty())
        {
            std::error_code dirError;
            fs::create_directories(stateDir, dirError);
        }
        slots.SetGame(Frontend::PathFromUtf8(path), stateDir, profileDir);
        currentFrame = 0;
        presentedThisGame = 0;
        stats = {};
        statsLabel = RendererName(renderer);
        printRenderer = true;
        lastShadowMode = 0;
        lastScene = -2;
        scriptTouching = false;
        stopRequested = false;
        {
            Frontend::FrameView planned;
            bool wide = renderer != RendererType::Software && opts.WideWidth != 256;
            planned.TopWidth = wide ? opts.WideWidth : 256;
            planned.TopMargin = wide ? opts.WideMargin : 0;
            // the camera's first window, the middle of the frame at its start zoom
            if (wide && camera.IsEnabled())
                planned.Window = Frontend::WideWindow::Centered(wideShowWidth, opts.WideWidth, planned.TopScreenHeight());
            windows.SetFrameShape(planned);
            refreshTouchRect();
        }
        AddRecentRom(settings, path);
        library.MarkPlayed(path);
        if (romFile != path)
            printf("game: %s (unpacked to %s)\n", path.c_str(), romFile.c_str());
        else
            printf("game: %s\n", path.c_str());
        MelonDSAndroid::MelonInstance* started = instance.get();
        emuThread.SetFastForwardSpeed(opts.FastForwardSpeed);
        emuThread.Start(emuWindow, emuContext, std::move(instance), callbacks);
        // the achievements' session, once the thread can take what it posts: its game loads by hash, with hardcore fixed from here on
        achievements.SetRichPresence(settings.GetBool("ra_rich_presence", true));
        raLoadSettled = false;
        achievements.BeginSession(identity.RaHash, settings.GetBool("ra_hardcore_enabled", false));
        audio.SetInstance(started);
        audio.SetRunning(true);
        return true;
    };

    // the mouse at window point x,y of the window that shows the bottom screen
    auto touchAt = [&](int x, int y)
    {
        Frontend::Rect r = windows.BottomRect();
        if (r.W <= 0 || !emu)
            return;
        // window points to drawable pixels, as the rect is in the latter
        SDL_Window* bottom = windows.BottomWindow();
        int ww, wh, dw, dh;
        SDL_GetWindowSize(bottom, &ww, &wh);
        SDL_GL_GetDrawableSize(bottom, &dw, &dh);
        float px = x * (float)dw / ww, py = y * (float)dh / wh;
        int tx = (int)((px - r.X) / r.W * 256), ty = (int)((py - r.Y) / r.H * 192);
        if (!touching && (tx < 0 || tx > 255 || ty < 0 || ty > 191))
            return;
        touching = true;
        emu->touchScreen((u16)std::clamp(tx, 0, 255), (u16)std::clamp(ty, 0, 191));
    };

    // Menus draw over the game only when a screen, toast, keyboard or RA popup is up.
    Ui::App ui;
    Ui::Host host;
    bool uiBuilt = false;
    windows.MainOverlay = [&] { if (uiBuilt) ui.Render(); };
    // the touch cursor over the bottom screen, in whichever window shows it (not under a menu)
    windows.BottomOverlay = [&](Frontend::Presenter& p, const Frontend::Rect& r, int w, int h)
    {
        Frontend::Input::Cursor cursor = input.GetCursor();
        if (!emu || ui.IsOpen() || !cursor.Visible)
            return;
        float px = r.X + (cursor.X + 0.5f) / 256 * r.W, py = r.Y + (cursor.Y + 0.5f) / 192 * r.H;
        p.DrawCursor(px, py, std::max(6.f, r.W / 256 * 6), cursor.Pressed, w, h);
    };
    updateFastForward = [&]
    {
        bool on = emu && !ui.IsOpen() && (ffHold || ffToggle);
        emuThread.SetFastForwardSpeed(opts.FastForwardSpeed);
        emuThread.SetFastForward(on);
        audio.SetFastForward(on, opts.FastForwardSpeed);
    };
    // the rumble the game asks for (the Rumble Pak), on the pad that played last
    messenger->OnRumble = [&](int durationMs) { input.Rumble(durationMs); };
    messenger->OnRumbleStop = [&] { input.StopRumble(); };

    // Applies the arbiters' picks; a screen effect from the command line wins so tests show what they asked.
    luaSession.Hooks.OnEffectsChanged = [&](const Frontend::LuaEffects& effects)
    {
        presenter.SetTiltShift(opts.TiltShift ? opts.TiltShift : effects.TiltShiftEffect);
        presenter.SetBloom(opts.Bloom ? opts.Bloom : effects.BloomEffect);
        presenter.SetDepthOfField(opts.DepthOfField ? opts.DepthOfField : effects.DepthOfFieldEffect);
        presenter.SetShade(opts.Shade ? opts.Shade : effects.ShadeEffect);
        presenter.SetSun(opts.Sun ? opts.Sun : effects.SunEffect);
        redraw = true;
    };
    luaSession.Hooks.OnLayoutChanged = [&](const std::optional<std::string>& layoutId)
    {
        luaLayoutId = layoutId;
        applyLayout();
        redraw = true;
    };
    luaSession.Hooks.LayoutExists = [&](const std::string& id) { return layouts.Find(id) != nullptr; };
    // the swap and the fast forward toggle (not the held one), as getLuaUiSetting reads them; show_controls has no desktop equivalent
    luaSession.Hooks.GetUiSetting = [&](Frontend::LuaUiSetting setting)
    {
        return setting == Frontend::LuaUiSetting::SwapScreens ? windows.IsSwapped() : setting == Frontend::LuaUiSetting::FastForward && ffToggle;
    };
    luaSession.Hooks.ApplyUiSetting = [&](Frontend::LuaUiSetting setting, bool value)
    {
        if (setting == Frontend::LuaUiSetting::SwapScreens)
        {
            windows.SetSwapped(value);
            refreshTouchRect();
            redraw = true;
        }
        else if (setting == Frontend::LuaUiSetting::FastForward)
        {
            ffToggle = value;
            updateFastForward();
        }
    };
    luaSession.Hooks.OnScriptSwitchedOff = [&](const std::string& name, const std::string& error)
    {
        fprintf(stderr, "lua: script %s was switched off: %s\n", name.c_str(), error.c_str());
        ui.Toast("Script " + name + " was switched off: " + error);
    };
    // the pause menu's Options dialog saves the values to the game's settings, into the newest config (the app's setLuaScriptOptions)
    luaSession.Hooks.SaveOptions = [&](const std::string& fileName, const std::map<std::string, std::string>& values)
    {
        Frontend::RomConfig config = library.GetConfig(gameConfigKey);
        if (Frontend::LuaSession::MergeOptions(config.LuaScripts, fileName, values) && !library.SetConfig(gameConfigKey, config))
            fprintf(stderr, "lua: couldn't store %s's options in the game's settings\n", fileName.c_str());
    };
    // the app resets the achievements' indicators here; the desktop has none yet
    luaSession.Hooks.OnStateLoaded = [] { printf("lua: a script loaded a state\n"); };
    host.Settings = &settings;
    host.Library = &library;
    host.Metadata = &metadata;
    host.Lua = &luaSession;
    host.Achievements = &achievements;
    host.Badges = achievements.IsEnabled() ? &badges : nullptr;
    onAchievementSessionEnd = [&] { ui.EndAchievementSession(); };
    host.HardcoreSession = [&] { return emu != nullptr && hardcoreNow(); };
    host.HardcoreAtNextStart = [&] { return achievements.WouldStartHardcore(settings.GetBool("ra_hardcore_enabled", false)); };
    // the player stopping the game or quitting: asked first while an unlock or a score hasn't reached RetroAchievements yet
    auto confirmStop = [&](std::function<void()> stop)
    {
        if (!emu || !achievements.HasPendingUnlocks())
        {
            stop();
            return;
        }
        if (!ui.HasScreen("ra/pending"))
            ui.Push(Ui::MakePendingUnlocksQuestion(std::move(stop)));
    };
    // the key in use: the command line's (for the run), the saved one, or none
    std::string raKeySource = !opts.RaWebApiKey.empty() ? "command line" : metadata.HasApiKey() ? "saved" : "";
    host.RaKeySource = [&] { return raKeySource; };
    host.SaveRaKey = [&](const std::string& key) -> bool
    {
        bool kept = true;
        std::string stored = Frontend::ProtectSecret(profileDir, "desktop_ra_web_api_key", key);
        if (stored.empty())
        {
            ui.Toast("The key couldn't be stored safely; it's used for this run only");
            raKeySource = "command line";
            kept = false;
        }
        else
        {
            // stored, not an override: a key typed in the menus is kept even when --ra-web-api-key gave the run's
            settings.SetStored("desktop_ra_web_api_key", picojson::value(stored));
            settings.Save();
            raKeySource = "saved";
        }
        printf("settings: desktop_ra_web_api_key = (encrypted)\n");
        fflush(stdout);
        metadata.SetApiKey(key);
        return kept;
    };
    host.RemoveRaKey = [&]
    {
        Frontend::ForgetSecret(profileDir, "desktop_ra_web_api_key");
        settings.SetStored("desktop_ra_web_api_key", picojson::value(std::string()));
        settings.Save();
        raKeySource.clear();
        printf("settings: desktop_ra_web_api_key removed\n");
        fflush(stdout);
        metadata.SetApiKey("");
    };
    host.Hidden = opts.Hidden;
    host.GameRunning = [&] { return emu != nullptr; };
    host.GameTitle = [&] { return Frontend::PathToUtf8(Frontend::PathFromUtf8(romPath).stem()); };
    host.RendererStatus = [&]
    {
        std::lock_guard guard(titleStats.Lock);
        if (titleStats.Renderer == RendererType::Software)
            return std::string("Software");
        return std::string(RendererName(titleStats.Renderer)) + " " + std::to_string(titleStats.Scale) + "x";
    };
    host.Reset = [&]
    {
        if (emu)
            emuThread.Post([&](MelonDSAndroid::MelonInstance& instance)
            {
                instance.reset();
                SetDateTime(opts, *instance.getNds());
                printf("reset\n");
                // (the reset reset the achievements' progress too: the list shows it)
                messenger->Post([&] { ui.AchievementsChanged(); });
            });
    };
    host.ListSlots = [&] { return slots.List(); };
    host.SlotFileNames = [&] { return slots.FileNames(); };
    host.SaveSlot = [&](int slot, std::function<void(bool)> done)
    {
        if (!emu)
        {
            done(false);
            return;
        }
        fs::path file = slots.StatePath(slot);
        // Saves the state between frames, then the slot screenshot from the newest pushed frame.
        emuThread.Post([&, slot, file, done](MelonDSAndroid::MelonInstance& instance)
        {
            bool ok = SaveStateToPath(instance, file);
            messenger->Post([&, slot, ok, done]
            {
                if (ok && emu)
                {
                    // the old picture goes first, as the app deletes it before it takes the new one
                    slots.DeleteScreenshot(slot);
                    std::vector<u8> pixels;
                    int w = 0, h = 0;
                    Frontend::FrameView view;
                    if (Frame* frame = AcquireFrame(*emu, std::nullopt))
                    {
                        PrepareFrame(frame);
                        view = Frontend::FrameView::Of(*frame);
                        bool read = presenter.ReadFrame(view, pixels, w, h, LuaDrawingsInStatePictures(settings));
                        ReleaseFrame(frame);
                        if (read && slots.WriteScreenshot(slot, pixels, w, h, view.TopWidth, view.TopMargin, view.NativeLeft(), view.NativeTop()))
                            printf("slot %d screenshot: %s\n", slot, Frontend::PathToUtf8(slots.ScreenshotPath(slot)).c_str());
                        else
                            fprintf(stderr, "slot %d: no screenshot\n", slot);
                    }
                }
                done(ok);
            });
        });
    };
    host.LoadSlot = [&](int slot, std::function<void(bool)> done)
    {
        if (!emu)
        {
            done(false);
            return;
        }
        // the menus and the hotkey don't offer it in hardcore; this is the last stop
        if (hardcoreNow())
        {
            fprintf(stderr, "ra: loading a state is off in hardcore mode\n");
            done(false);
            return;
        }
        fs::path file = slots.StatePath(slot);
        emuThread.Post([&, file, done](MelonDSAndroid::MelonInstance& instance)
        {
            std::vector<u8> data;
            bool ok = ReadPath(file, data) && LoadStateBytes(opts, instance, data, Frontend::PathToUtf8(file));
            // (the state brought its achievements' progress: the list shows it)
            messenger->Post([&, done, ok]
            {
                ui.AchievementsChanged();
                done(ok);
            });
        });
    };
    host.QuitToStart = [&]
    {
        confirmStop([&]
        {
            messenger->Post([&]
            {
                stopGame();
                ui.ShowStart();
            });
        });
    };
    host.Quit = [&] { confirmStop([&] { running = false; }); };
    // A hidden run quits without asking because it cannot show the question.
    auto quitFromSystem = [&]
    {
        if (!opts.Hidden)
        {
            host.Quit();
            return;
        }
        if (emu && achievements.HasPendingUnlocks())
            printf("ra: a hidden run quits with an unlock or a score not sent yet\n");
        running = false;
    };
    // Set while a menu game unpacks, so no other game starts meanwhile.
    bool menuBooting = false;
    // Menu game start: [file] is the ROM to load, or empty with [error] when unpacking failed.
    auto bootFromMenus = [&](const std::string& path, const std::string& file, const std::string& error)
    {
        menuBooting = false;
        if (!file.empty() && bootGame(path, false, file))
            ui.CloseAll();
        else
        {
            if (!error.empty())
                fprintf(stderr, "can't open %s: %s\n", path.c_str(), error.c_str());
            // back to the library (the game that ran before is stopped)
            if (!emu && ui.TopId() != "library")
                ui.ShowStart();
            ui.Toast(!bootError.empty() ? bootError : "Couldn't open " + Frontend::PathToUtf8(Frontend::PathFromUtf8(path).filename()));
        }
    };
    host.BootRom = [&](const std::string& path) -> bool
    {
        if (menuBooting)
        {
            ui.Toast("Another game is starting");
            return false;
        }
        menuBooting = true;
        // a zip or 7z unpacked on the library's worker first, so the menus keep drawing
        if (Frontend::IsArchiveName(Frontend::PathFromUtf8(path)))
            library.Prepare(path, [&, path](const std::string& file, const std::string& error) { bootFromMenus(path, file, error); });
        else
            messenger->Post([&, path] { bootFromMenus(path, path, ""); });
        return true;
    };
    host.OpenRom = [&]
    {
        if (opts.Hidden)
        {
            ui.Toast("The file dialog doesn't open in a hidden run");
            return;
        }
        messenger->Post([&]
        {
            std::vector<std::string> recent = RecentRoms(settings);
            std::string start = recent.empty() ? "" : Frontend::PathToUtf8(Frontend::PathFromUtf8(recent[0]).parent_path());
            if (std::optional<std::string> path = Frontend::OpenRomDialog(window, start))
                host.BootRom(*path);
        });
    };
    host.Layouts = &layouts;
    host.Backgrounds = &backgrounds;
    host.LayoutInUse = [&] { return windows.GetLayout().Id(); };
    host.LayoutSource = [&]() -> std::string
    {
        // where a pick goes, which a script's layout doesn't change
        LayoutFrom from;
        resolveLayout(&from, false);
        return from == LayoutFrom::Run ? "run" : from == LayoutFrom::Game ? "game" : "global";
    };
    host.PickLayoutInGame = [&](const std::string& id) { pickLayout(id); };
    // the layout editor's window: together the main one; detached the one asked for, or the focused one
    host.LayoutEditTarget = [&](int surface)
    {
        Frontend::LayoutEditTarget target;
        target.Detached = windows.IsDetached();
        target.Surface = !target.Detached ? 0 : surface < 0 ? windows.FocusedSurface() : std::clamp(surface, 0, 1);
        // the main window shows the top screen unless they're swapped
        target.TopScreen = (target.Surface == 0) != windows.IsSwapped();
        windows.SurfaceSize(target.Surface, target.W, target.H);
        return target;
    };
    host.SetLayoutPreview = [&](const std::optional<Frontend::LayoutPreview>& preview)
    {
        windows.SetPreview(preview);
        redraw = true;
    };
    host.ShownAsLayout = [&](int surface) { return windows.ShownAsLayout(surface); };
    host.LayoutsChanged = [&]
    {
        // layouts.json changed and the list was made again: the run's layout found again by its id (gone: the next one in line)
        runLayout = runLayoutId.empty() ? nullptr : layouts.Find(runLayoutId);
        applyLayout();
    };
    host.PickBackgroundFile = [&](std::function<void(const std::optional<std::string>&)> done)
    {
        if (opts.Hidden)
        {
            done(std::nullopt);
            return;
        }
        // after the frame, as Open ROM: the dialog is modal and the menus can't draw meanwhile
        messenger->Post([&, done] { done(Frontend::OpenImageDialog(window)); });
    };
    host.IsDetached = [&] { return windows.IsDetached(); };
    host.SetDetached = [&](bool detached)
    {
        windows.SetDetached(detached);
        refreshTouchRect();
    };
    host.IsSwapped = [&] { return windows.IsSwapped(); };
    host.ToggleSwap = [&]
    {
        luaSession.OnPlayerChanged(Frontend::LuaUiSetting::SwapScreens);
        windows.ToggleSwap();
        refreshTouchRect();
    };
    host.Input = &input;
    host.DeleteSlot = [&](int slot) { return slots.Delete(slot); };
    host.PickFolder = [&](const std::string& start) -> std::optional<std::string>
    {
        if (opts.Hidden)
            return std::nullopt;
        return Frontend::OpenFolderDialog(window, start);
    };
    host.PickGbaRom = [&](const std::string& start) -> std::optional<std::string>
    {
        if (opts.Hidden)
            return std::nullopt;
        return Frontend::OpenGbaRomDialog(window, start);
    };
    // the renderer settings again, on the emulator thread when a game runs (MakeConfiguration reads them there)
    auto applyToggles = [&]
    {
        Options::RenderToggles toggles = ReadToggles(opts, settings);
        if (emu)
            emuThread.Post([&, toggles](MelonDSAndroid::MelonInstance& instance) { opts.Toggles = toggles; updateConfiguration(instance); });
        else
            opts.Toggles = toggles;
    };
    // Sends the emulator what the windows can show after each present; output cap only with --output-cap.
    auto sendPresentation = [&]
    {
        int surfaces = windows.SurfaceCount();
        MelonDSAndroid::setHalvesAt1xSupported(presenter.CanDrawHalvesAt1x(surfaces));
        if (opts.OutputCap)
            MelonDSAndroid::setOutputScaleNeed(presenter.OutputScaleNeed(surfaces));
        MelonDSAndroid::setOutputDeband(forcedOutputDeband || presenter.DebandsOutput());
    };
    // the screens' look again from the settings: the presenter's at once, and deband's Compute dithering on the emulator thread
    auto applyRendererConfig = [&]
    {
        Frontend::RendererConfig config = ReadRendererConfig(settings);
        presenter.SetRendererConfig(config);
        sendPresentation();
        if (emu)
            emuThread.Post([&, config](MelonDSAndroid::MelonInstance& instance)
            {
                bool ditherChanged = config.Deband != opts.Render.Deband;
                opts.Render = config;
                if (ditherChanged)
                    updateConfiguration(instance);
            });
        else
            opts.Render = config;
        redraw = true;
    };
    host.ChangeSetting = [&](const std::string& key, const picojson::value& value) -> bool
    {
        printf("settings: %s = %s\n", key.c_str(), value.serialize().c_str());
        fflush(stdout);
        auto text = [&] { return value.is<std::string>() ? value.get<std::string>() : value.to_str(); };
        // the windows' own, which they store
        if (key == "desktop_screens")
        {
            windows.SetDetached(text() == "detached");
            refreshTouchRect();
            return true;
        }
        if (key == "desktop_swap_screens")
        {
            if (value.evaluate_as_boolean() != windows.IsSwapped())
            {
                luaSession.OnPlayerChanged(Frontend::LuaUiSetting::SwapScreens);
                windows.ToggleSwap();
            }
            refreshTouchRect();
            return true;
        }
        if (key == "input_layout_id")
        {
            // the player's pick of the global layout wins over a script's
            luaSession.OnPlayerPickedLayout();
            settings.Set(key, value);
            applyLayout();
            return true;
        }
        if (key == "desktop_fit_top" || key == "desktop_fit_bottom")
        {
            std::string fit = text();
            windows.SetFit(key == "desktop_fit_top", fit == "integer" ? Frontend::Fit::Integer : fit == "stretch" ? Frontend::Fit::Stretch
                                                                                                                 : Frontend::Fit::Aspect);
            refreshTouchRect();
            return true;
        }
        settings.Set(key, value);
        if (key == "rom_search_dirs")
        {
            library.SetFolders(settings.GetStringList(key), settings.IsOverridden(key));
            library.Rescan();
            return true;
        }
        if (key == "desktop_libretro_thumbnails")
        {
            metadata.SetLibretro(settings.GetBool(key, true));
            return true;
        }
        if (key == "video_renderer")
        {
            std::string r = text();
            RendererType requested = RendererFromSetting(r);
            if (emu)
                emuThread.Post([&, requested](MelonDSAndroid::MelonInstance& instance) { renderer = requested; updateConfiguration(instance); });
            // the toggles shown for it change (edge marking for software, seams for OpenGL)
            return true;
        }
        if (key == "video_internal_resolution")
        {
            int value = std::clamp(settings.GetInt(key, 4), 1, 16);
            if (emu)
                emuThread.Post([&, value](MelonDSAndroid::MelonInstance& instance) { scale = value; updateConfiguration(instance); });
            return true;
        }
        if (key == "video_hires_capture" || key == "video_filter_2d" || key == "video_sharper_rotated_2d" || key == "video_edge_marking"
            || key == "video_precise_depth" || key == "video_gl_seams" || key == "frame_pacing_smooth_30fps")
        {
            applyToggles();
            return true;
        }
        if (key == "video_filtering" || key == "video_deband" || key == "video_ds_screen_colors" || key == "video_screen_shadow")
        {
            applyRendererConfig();
            return true;
        }
        if (key == "frame_pacing_vsync" || key == "frame_pacing_buffer")
        {
            opts.VSync = settings.GetBool("frame_pacing_vsync", true);
            opts.FrameBuffer = settings.GetBool("frame_pacing_buffer", true);
            applyFramePacing();
            return true;
        }
        if (key == "frame_pacing_lock_60hz")
        {
            windows.ApplyExclusiveMode();
            return true;
        }
        if (key == "desktop_theme")
        {
            ui.ApplyTheme();
            return true;
        }
        if (key == "desktop_bottom_no_title" || key == "desktop_bottom_on_top")
        {
            windows.ApplySecondStyle();
            return true;
        }
        if (key == "sound_enabled" || key == "volume" || key == "audio_latency" || key == "mute_fast_forward_audio")
        {
            audio.Apply(audioConfig());
            return true;
        }
        if (key == "fast_forward_speed_multiplier")
        {
            opts.FastForwardSpeed = FastForwardSpeed(settings);
            updateFastForward();
            return true;
        }
        if (key == "desktop_rumble")
        {
            input.RumbleEnabled = settings.GetBool("desktop_rumble", true);
            if (!input.RumbleEnabled)
                input.StopRumble();
            return true;
        }
        // the console, the BIOS, the JIT and the GBA slot are set up as a game boots
        if (key == "enable_jit" || key == "console_type" || key == "use_custom_bios" || key == "bios_dir" || key == "dsi_bios_dir"
            || key == "show_bios")
            return false;
        // the rest is read when it's used (desktop_fullscreen_mode at the next F11)
        return true;
    };
    if (!ui.Init(window, uiContext, host, opts.Hidden))
    {
        fprintf(stderr, "can't set up the menus (ImGui)\n");
        return 1;
    }

    // the command line's ROM, unless --open asks for the library
    bool openLibrary = opts.OpenScreen == "start" || opts.OpenScreen == "library" || opts.OpenScreen == "library/details"
        || opts.OpenScreen == "library/settings" || opts.OpenScreen == "library/settings/mods";
    if (!opts.RomPath.empty() && !openLibrary)
    {
        if (!bootGame(opts.RomPath, true))
            return 1;
    }
    else
        ui.ShowStart(opts.OpenScreen == "library/details" ? Ui::LibraryOpen::Details
                     : opts.OpenScreen == "library/settings" ? Ui::LibraryOpen::Settings
                     : opts.OpenScreen == "library/settings/mods" ? Ui::LibraryOpen::SettingsMods : Ui::LibraryOpen::None);
    // --open: with a game once its first frame is shown, like the script
    std::string pendingOpen = openLibrary ? "" : opts.OpenScreen;

    // --ui-script's state
    size_t scriptPos = 0;
    bool scriptStarted = false, scriptEnded = false;
    int scriptDelay = 0;
    // a sleep step's end (real time)
    std::chrono::steady_clock::time_point scriptSleepUntil {};
    bool scriptWaitFrame = false;
    bool scriptWaitScan = false;
    bool scriptWaitSync = false;
    int scriptSyncQuiet = 0;
    u32 scriptFrame = 0;
    std::function<void()> scriptRelease;
    // the left button held by a mouse-down step, for the mouse-move steps of a drag
    bool scriptMouseHeld = false;

    // UI thread: the window as drawn now (the game's newest frame, then the menus' last frame), into [path] (_top/_bottom when detached)
    auto windowShot = [&](const std::string& path)
    {
        // --window-shot-linear: the shot with the linear filter, the run with its own
        Frontend::RendererConfig config = presenter.GetRendererConfig();
        if (opts.WindowShotLinear)
        {
            Frontend::RendererConfig shotConfig = config;
            shotConfig.Filtering = Frontend::VideoFiltering::Linear;
            presenter.SetRendererConfig(shotConfig);
        }
        Frame* frame = emu ? AcquireFrame(*emu, std::nullopt) : nullptr;
        if (frame)
        {
            PrepareFrame(frame);
            // the camera's window as last presented, without moving it on (a frame of another width draws without it)
            Frontend::FrameView view = Frontend::FrameView::Of(*frame);
            view.Window = lastWideWindow;
            windows.WindowShot(presenter, view, path);
            ReleaseFrame(frame);
        }
        else
            windows.WindowShot(presenter, Frontend::FrameView(), path);
        presenter.SetRendererConfig(config);
    };

    // draws [frame] (null: no game, black) into the windows, with the menus over the main one, and shows them
    auto present = [&](Frame* frame)
    {
        if (frame)
        {
            PrepareFrame(frame);
            Frontend::FrameView view = Frontend::FrameView::Of(*frame);
            // the WideMelon camera moves once per presented frame, here, so every window shows the same window (FrameRenderCoordinator)
            camera.SetScreensSwapped(windows.IsBottomScreenWide());
            view.Window = camera.OnFrame(monotonicNanos(), view.TopWidth, view.TopMargin, view.TopWingLines, view.TopGuard);
            lastWideWindow = view.Window;
            if (cameraShown && view.Sequence != cameraShownSequence)
            {
                // the top screen's render size and the guard band in it too (left, right, top, bottom), following the sun's requests
                fprintf(cameraShown.get(), "{\"seq\":%llu,\"top\":[%d,%d,%d,%d,%d,%d],", (unsigned long long) view.Sequence, view.TopWidth,
                    view.TopMargin, view.TopGuard.left, view.TopGuard.right, view.TopGuard.top, view.TopGuard.bottom);
                PrintDepthCamera(cameraShown.get(), view.DepthTexture != 0, view.DepthCameraValid, view.DepthProjection, view.DepthViewport);
                // the camera's window of the shown frame: show width, frame width, x, width, frame height, y, height, and its wing lines
                if (view.Window)
                {
                    const Frontend::WideWindow& w = *view.Window;
                    fprintf(cameraShown.get(), ",\"wide\":[%d,%d,%.3f,%.3f,%d,%.3f,%.3f],\"wings\":%d", w.ShowWidth, w.FrameWidth, w.X, w.Width,
                        w.FrameHeight, w.Y, w.Height, view.TopWingLines);
                }
                fprintf(cameraShown.get(), "}\n");
                cameraShownSequence = view.Sequence;
            }
            auto presentStart = std::chrono::steady_clock::now();
            windows.Present(presenter, view, [&] { ReleaseFrame(frame); });
            if (opts.GpuSync)
            {
                glFinish();
                presentStats.Add(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - presentStart).count());
            }
            presentedThisGame++;
            if (frame->halvesAt1x != 0 && presentedAt1x++ == 0)
                firstPresentedAt1x = presented + 1;
        }
        else
            windows.Present(presenter, Frontend::FrameView(), [] {});
        // the main window's swap has returned: the vsync when no DRM output was found (Linux)
        vsyncSource.OnSwap(monotonicNanos());
        sendPresentation();
        presented++;
        refreshTouchRect();
    };

    u64 lastSequence = 0;
    hotkey = [&](SDL_Keycode key, Uint16 mod, Uint32 windowId)
    {
        switch (key)
        {
        case SDLK_p:
            if (!emu || ui.IsOpen())
                break;
            paused = !paused;
            paused ? emuThread.Pause() : emuThread.Resume();
            audio.SetRunning(!paused);
            // the camera's sticks, keys and drag, whose releases may come while it's paused
            camera.ReleaseHeldInput();
            cameraDragging = false;
            break;
        case SDLK_r:
            if ((mod & KMOD_CTRL) && emu)
            {
                emuThread.Post([&](MelonDSAndroid::MelonInstance& instance)
                {
                    instance.reset();
                    SetDateTime(opts, *instance.getNds());
                    printf("reset\n");
                });
            }
            break;
        case SDLK_F5:
        case SDLK_F6:
        case SDLK_F7:
        {
            RendererType requested = key == SDLK_F5 ? RendererType::Software : key == SDLK_F6 ? RendererType::OpenGL : RendererType::Compute;
            settings.Set("video_renderer", picojson::value(std::string(RendererSettingValue(requested))));
            if (emu)
                emuThread.Post([&, requested](MelonDSAndroid::MelonInstance& instance) { renderer = requested; updateConfiguration(instance); });
            break;
        }
        case SDLK_F3:
        case SDLK_F4:
        {
            int step = key == SDLK_F3 ? -1 : 1;
            if (!emu)
            {
                int value = std::clamp(settings.GetInt("video_internal_resolution", 4) + step, 1, 16);
                settings.Set("video_internal_resolution", picojson::value(std::to_string(value)));
                break;
            }
            emuThread.Post([&, step](MelonDSAndroid::MelonInstance& instance)
            {
                scale = std::clamp(scale + step, 1, 16);
                updateConfiguration(instance);
                // the settings are the UI thread's
                messenger->Post([&, value = scale] { settings.Set("video_internal_resolution", picojson::value(std::to_string(value))); });
            });
            break;
        }
        case SDLK_F2:
        {
            // not while the layout editor is open: it would store a layout choice under it (and change which one its new layout replaces)
            if (ui.HasScreen("layout-editor"))
            {
                ui.Toast("Close the layout editor to pick another layout");
                break;
            }
            // the next layout in the list, stored where the one in use came from
            const std::vector<Frontend::LayoutChoice>& all = layouts.All();
            size_t i = 0;
            while (i < all.size() && all[i].Id() != windows.GetLayout().Id())
                i++;
            pickLayout(all[(i + 1) % all.size()].Id());
            redraw = true;
            break;
        }
        case SDLK_F8:
        {
            // linear on and off (from another filter, linear)
            bool linear = presenter.GetRendererConfig().Filtering == Frontend::VideoFiltering::Linear;
            settings.Set("video_filtering", picojson::value(std::string(linear ? "none" : "linear")));
            applyRendererConfig();
            break;
        }
        case SDLK_F10: windows.CycleFit(windowId); redraw = true; break;
        default: break;
        }
        refreshTouchRect();
    };

    // Hotkeys come from the input mapping; the defaults are in Input.cpp.
    bool quickBusy = false;
    input.OnAction = [&](Frontend::Action action, bool down, SDL_JoystickID source)
    {
        using Frontend::Action;
        // the window with the focus, for fullscreen (0, the main one, when none has it, as in a hidden run)
        SDL_Window* focus = SDL_GetKeyboardFocus();
        Uint32 focusId = focus ? SDL_GetWindowID(focus) : 0;
        switch (action)
        {
        case Action::Pause:
            if (emu && !ui.IsOpen())
                ui.OpenPause();
            break;
        case Action::FastForwardHold:
            ffHold = down;
            updateFastForward();
            break;
        case Action::FastForward:
            if (!emu || ui.IsOpen())
                break;
            luaSession.OnPlayerChanged(Frontend::LuaUiSetting::FastForward);
            ffToggle = !ffToggle;
            updateFastForward();
            ui.Toast(ffToggle ? "Fast forward on" : "Fast forward off");
            break;
        case Action::QuickSave:
        case Action::QuickLoad:
        {
            if (!emu || ui.IsOpen() || quickBusy)
                break;
            bool save = action == Action::QuickSave;
            if (!save && host.HardcoreSession())
            {
                ui.Toast("Loading states is off in hardcore mode");
                break;
            }
            if (!save && !std::filesystem::exists(slots.StatePath(0), ec))
            {
                ui.Toast("The quick slot is empty");
                break;
            }
            quickBusy = true;
            auto done = [&, save](bool ok)
            {
                quickBusy = false;
                ui.Toast(save ? (ok ? "Saved to the quick slot" : "Couldn't save to the quick slot")
                              : (ok ? "Loaded the quick slot" : "Couldn't load the quick slot"));
            };
            save ? host.SaveSlot(0, done) : host.LoadSlot(0, done);
            break;
        }
        case Action::SwapScreens:
            // the player's swap: no script holds it anymore
            luaSession.OnPlayerChanged(Frontend::LuaUiSetting::SwapScreens);
            windows.ToggleSwap();
            redraw = true;
            break;
        case Action::DetachScreens:
            // the layout editor edits one window's layout: the windows stay as they are until it's closed
            if (ui.HasScreen("layout-editor"))
            {
                if (down)
                    ui.Toast("Close the layout editor to put the screens together or apart");
                break;
            }
            windows.SetDetached(!windows.IsDetached());
            redraw = true;
            break;
        case Action::Fullscreen: windows.ToggleFullscreen(focusId); redraw = true; break;
        case Action::Screenshot:
        {
            if (!emu)
                break;
            if (screenshotDir.empty())
            {
                fprintf(stderr, "screenshot: no folder for it (no HOME)\n");
                break;
            }
            fs::create_directories(Frontend::PathFromUtf8(screenshotDir), ec);
            char name[64];
            snprintf(name, sizeof(name), "/frame%06u.bmp", currentFrame.load());
            screenshot(screenshotDir + name);
            break;
        }
        case Action::Rewind:
            if (emu && !ui.IsOpen())
                ui.Toast("Rewind comes in a later version");
            break;
        case Action::WideCameraZoom:
            // the next zoom step, applied by the camera's next frame (none while it's off)
            if (emu && !ui.IsOpen())
                camera.OnZoomPress();
            break;
        default:
            // the DS buttons go through GameMask(), the touch tap through the cursor below
            break;
        }
        if (action >= Action::Pause)
            printf("hotkey: %s%s\n", Frontend::ActionKey(action), IsHeldAction(action) ? (down ? " down" : " up") : "");
        fflush(stdout);
        refreshTouchRect();
    };

    // one step of --ui-script, after each UI frame drawn
    auto scriptTick = [&]
    {
        if (script.empty() || scriptEnded)
            return;
        // on the library right away, with a game once its first frame is shown
        if (!scriptStarted)
        {
            if (emu && presentedThisGame == 0)
                return;
            scriptStarted = true;
        }
        if (scriptDelay > 0)
        {
            scriptDelay--;
            return;
        }
        if (std::chrono::steady_clock::now() < scriptSleepUntil)
            return;
        // a save or load from the menus finishes first (the menus close when it's done)
        if (ui.Busy)
            return;
        if (scriptRelease)
        {
            std::function<void()> release = std::move(scriptRelease);
            scriptRelease = nullptr;
            release();
            scriptDelay = 1;
            return;
        }
        if (scriptWaitScan)
        {
            if (library.Busy())
                return;
            scriptWaitScan = false;
            printf("script: the library's scan is done (%zu games)\n", library.Entries()->size());
            scriptDelay = 1;
            return;
        }
        if (scriptWaitSync)
        {
            // idle, with its art drawn, for a few passes in a row (a publish lands a frame before the art is asked for)
            bool quiet = !metadata.Busy() && !ui.ArtPending();
            scriptSyncQuiet = quiet ? scriptSyncQuiet + 1 : 0;
            if (scriptSyncQuiet < 4)
                return;
            scriptWaitSync = false;
            printf("script: the metadata sync is idle (requests: %s)\n", metadata.RequestCounts().c_str());
            scriptDelay = 1;
            return;
        }
        if (scriptWaitFrame)
        {
            if (emu && emuThread.HeldAt() != scriptFrame && !emuThread.IsFinished())
                return;
            scriptWaitFrame = false;
            printf("script: held at frame %u\n", scriptFrame);
        }
        if (scriptPos >= script.size())
        {
            scriptEnded = true;
            running = false;
            return;
        }
        const Frontend::UiStep& step = script[scriptPos++];
        printf("script %d: %s\n", step.Line, step.Text.c_str());
        fflush(stdout);
        using Kind = Frontend::UiStep::Kind;
        switch (step.Type)
        {
        case Kind::Action:
        {
            using Frontend::MenuAction;
            const std::string& a = step.Arg;
            MenuAction action = a == "up" ? MenuAction::Up : a == "down" ? MenuAction::Down : a == "left" ? MenuAction::Left
                : a == "right" ? MenuAction::Right : a == "confirm" ? MenuAction::Confirm : a == "back" ? MenuAction::Back
                : a == "tab-next" ? MenuAction::TabNext : a == "tab-prev" ? MenuAction::TabPrev : a == "clear" ? MenuAction::Clear : MenuAction::Menu;
            ui.Inject(action);
            scriptDelay = 1;
            break;
        }
        case Kind::Text:
            ui.InjectText(step.Arg);
            scriptDelay = 1;
            break;
        case Kind::Key:
        {
            SDL_Keycode key = SDL_GetKeyFromName(step.Arg.c_str());
            if (key == SDLK_UNKNOWN)
            {
                fprintf(stderr, "script %d: unknown key %s\n", step.Line, step.Arg.c_str());
                break;
            }
            SDL_Event event {};
            event.type = SDL_KEYDOWN;
            event.key.windowID = SDL_GetWindowID(window);
            event.key.state = SDL_PRESSED;
            event.key.keysym.sym = key;
            event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
            SDL_PushEvent(&event);
            event.type = SDL_KEYUP;
            event.key.state = SDL_RELEASED;
            scriptRelease = [event]() mutable { SDL_PushEvent(&event); };
            break;
        }
        case Kind::KeyDown:
        case Kind::KeyUp:
        case Kind::KeyRepeat:
        {
            SDL_Keycode key = SDL_GetKeyFromName(step.Arg.c_str());
            if (key == SDLK_UNKNOWN)
            {
                fprintf(stderr, "script %d: unknown key %s\n", step.Line, step.Arg.c_str());
                break;
            }
            SDL_Event event {};
            bool down = step.Type != Kind::KeyUp;
            event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
            event.key.windowID = SDL_GetWindowID(window);
            event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
            event.key.keysym.sym = key;
            event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
            // key-repeat: the KEYDOWNs a held key sends after its first one
            event.key.repeat = step.Type == Kind::KeyRepeat ? 1 : 0;
            SDL_PushEvent(&event);
            scriptDelay = 1;
            break;
        }
        case Kind::Pad:
        case Kind::PadDown:
        case Kind::PadUp:
        {
            SDL_GameControllerButton button = SDL_GameControllerGetButtonFromString(step.Arg.c_str());
            if (button == SDL_CONTROLLER_BUTTON_INVALID)
            {
                fprintf(stderr, "script %d: unknown controller button %s\n", step.Line, step.Arg.c_str());
                break;
            }
            bool press = step.Type != Kind::PadUp, release = step.Type != Kind::PadDown;
            // the virtual pad's button, through SDL's events, or else an event as a pad with no id (-1) would send it
            auto set = [&input, button](bool down)
            {
                if (input.HasVirtualPad())
                {
                    input.SetVirtualButton(button, down);
                    return;
                }
                SDL_Event event {};
                event.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
                event.cbutton.which = -1;
                event.cbutton.button = (Uint8)button;
                event.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
                SDL_PushEvent(&event);
            };
            if (press && release)
            {
                set(true);
                scriptRelease = [set] { set(false); };
            }
            else
            {
                set(press);
                scriptDelay = 1;
            }
            break;
        }
        case Kind::MouseDown:
        case Kind::MouseUp:
        {
            // Move the pointer first: ImGui takes a click where the mouse last moved.
            SDL_Event motion {};
            motion.type = SDL_MOUSEMOTION;
            motion.motion.windowID = SDL_GetWindowID(window);
            motion.motion.x = step.Value;
            motion.motion.y = (int)step.Number;
            motion.motion.state = step.Type == Kind::MouseUp ? SDL_BUTTON_LMASK : 0;
            SDL_PushEvent(&motion);
            SDL_Event event {};
            bool down = step.Type == Kind::MouseDown;
            event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
            event.button.windowID = SDL_GetWindowID(window);
            event.button.button = SDL_BUTTON_LEFT;
            event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
            event.button.clicks = 1;
            event.button.x = step.Value;
            event.button.y = (int)step.Number;
            SDL_PushEvent(&event);
            scriptMouseHeld = down;
            scriptDelay = 1;
            break;
        }
        case Kind::MouseMove:
        {
            // a drag's move: the button held since the last mouse-down
            SDL_Event motion {};
            motion.type = SDL_MOUSEMOTION;
            motion.motion.windowID = SDL_GetWindowID(window);
            motion.motion.x = step.Value;
            motion.motion.y = (int)step.Number;
            motion.motion.state = scriptMouseHeld ? SDL_BUTTON_LMASK : 0;
            SDL_PushEvent(&motion);
            scriptDelay = 1;
            break;
        }
        case Kind::Wheel:
        {
            SDL_Event wheel {};
            wheel.type = SDL_MOUSEWHEEL;
            wheel.wheel.windowID = SDL_GetWindowID(window);
            wheel.wheel.y = step.Value;
            wheel.wheel.preciseY = (float)step.Value;
            wheel.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
            SDL_PushEvent(&wheel);
            scriptDelay = 1;
            break;
        }
        case Kind::Axis:
        {
            SDL_GameControllerAxis axis = SDL_GameControllerGetAxisFromString(step.Arg.c_str());
            if (axis == SDL_CONTROLLER_AXIS_INVALID || !input.HasVirtualPad())
            {
                fprintf(stderr, "script %d: axis %s needs --virtual-pad and an SDL axis name\n", step.Line, step.Arg.c_str());
                break;
            }
            input.SetVirtualAxis(axis, step.Value);
            scriptDelay = 1;
            break;
        }
        case Kind::Wait:
            scriptDelay = (int)step.Number;
            break;
        case Kind::Sleep:
            scriptSleepUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(step.Number);
            break;
        case Kind::Frame:
            if (!emu)
                fprintf(stderr, "script %d: frame %u: no game is running\n", step.Line, step.Number);
            else if (ui.IsOpen())
                fprintf(stderr, "script %d: frame %u: a menu is open, close it first\n", step.Line, step.Number);
            else if (emuThread.HeldAt() == step.Number)
                break;
            else if (currentFrame > step.Number)
                fprintf(stderr, "script %d: frame %u: the game is past it (frame %u)\n", step.Line, step.Number, currentFrame.load());
            else
            {
                // held there, from wherever it is now (running, or held at an earlier frame)
                emuThread.HoldAt(step.Number);
                if (emuThread.IsPaused())
                {
                    paused = false;
                    emuThread.Resume();
                }
                scriptFrame = step.Number;
                scriptWaitFrame = true;
            }
            break;
        case Kind::Shot:
            windowShot(step.Arg);
            break;
        case Kind::Screenshot:
            screenshot(step.Arg);
            break;
        case Kind::WaitScan:
            scriptWaitScan = true;
            break;
        case Kind::WaitSync:
            scriptWaitSync = true;
            scriptSyncQuiet = 0;
            break;
        case Kind::Quit:
            scriptEnded = true;
            running = false;
            break;
        }
    };

    // the menus over a running game pause it and take its input; closing them resumes it
    bool menuOverGame = false;
    bool openFailed = false; // --open named a screen that isn't there
    auto lastPresent = std::chrono::steady_clock::now();
    // Frame pacing present stats: vsyncs passed, last presented, and present time.
    uint64_t presentVsyncCount = 0;
    uint64_t presentVsyncPasses = 0, presentVsyncsMissed = 0;
    int64_t lastPresentVsyncNs = 0;
    RenderTimeMean renderTime;
    // the sequence of the frame the frame queue handed out last, to tell a new one from the previous one again
    u64 acquiredSequence = 0;
    // Next vsync after the last pass; with none for a while, run a pass the old way so the loop never stalls.
    auto waitForPresentVsync = [&]() -> PresentVsync
    {
        PresentVsync vsync;
        if (!vsyncSource.IsRunning())
            return vsync;
        const DisplayVsyncTracker* tracker = vsyncSource.Tracker();
        if (tracker->getRefreshPeriodNs() <= 0 || monotonicNanos() - tracker->getLastVsyncNs() > VsyncFramePacer::MAX_VSYNC_AGE_NS)
        {
            presentVsyncCount = vsyncSource.Count();
            return vsync;
        }
        uint64_t count = vsyncSource.WaitAfter(presentVsyncCount, PRESENT_VSYNC_TIMEOUT_MS);
        if (count == presentVsyncCount)
            return vsync;
        if (presentVsyncPasses > 0 && count > presentVsyncCount + 1)
            presentVsyncsMissed += count - presentVsyncCount - 1;
        presentVsyncPasses++;
        presentVsyncCount = count;
        vsync.On = true;
        vsync.Ns = tracker->getLastVsyncNs();
        vsync.PeriodNs = tracker->getRefreshPeriodNs();
        return vsync;
    };
    Frontend::Input::Cursor lastCursor;
    // The camera's last D-pad state and the last mouse position, which a wheel step zooms at.
    u32 cameraDirections = 0;
    int mouseX = 0, mouseY = 0;
    Uint32 mouseWindow = 0;
    // [windowId]'s point x,y in its drawable's pixels per point, for the top screen's rect
    auto drawableScale = [](Uint32 windowId, float& sx, float& sy)
    {
        sx = sy = 1.f;
        SDL_Window* w = SDL_GetWindowFromID(windowId);
        int ww = 0, wh = 0, dw = 0, dh = 0;
        if (!w)
            return;
        SDL_GetWindowSize(w, &ww, &wh);
        SDL_GL_GetDrawableSize(w, &dw, &dh);
        if (ww > 0 && wh > 0)
        {
            sx = (float)dw / ww;
            sy = (float)dh / wh;
        }
    };
    // Whether the camera takes the mouse at x,y of [windowId]: on, no menu, point on the top screen.
    auto cameraTakesMouse = [&](Uint32 windowId, int x, int y)
    {
        if (!emu || ui.IsOpen() || !camera.IsEnabled() || windowId != SDL_GetWindowID(windows.TopWindow()))
            return false;
        Frontend::Rect r = windows.TopRect();
        float sx, sy;
        drawableScale(windowId, sx, sy);
        float px = x * sx, py = y * sy;
        return r.W > 0 && r.H > 0 && px >= r.X && px < r.X + r.W && py >= r.Y && py < r.Y + r.H;
    };
    while (running)
    {
        SDL_Event ev;
        while (SDL_PollEvent(&ev))
        {
            // The device each press comes from, for the input setup's first page.
            if (ev.type == SDL_KEYDOWN && !ev.key.repeat)
                input.NoteDevice(Frontend::Input::kKeyboard);
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN)
                input.NoteDevice(ev.cbutton.which);
            else if (ev.type == SDL_CONTROLLERAXISMOTION && std::abs(ev.caxis.value) > Frontend::kStickDeadZone)
                input.NoteDevice(ev.caxis.which);
            // The "press a button" capture in the input setup takes every input first.
            if (input.Capturing() && input.CaptureEvent(ev))
                continue;
            // the menus next: what they take, the game doesn't see
            bool menus = ui.ProcessEvent(ev);
            switch (ev.type)
            {
            case SDL_QUIT:
                quitFromSystem();
                break;
            case SDL_WINDOWEVENT:
            {
                bool quit = false;
                windows.OnWindowEvent(ev.window, quit);
                if (quit)
                    quitFromSystem();
                // the camera's held input, whose releases go to the window that has the focus now
                if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
                {
                    camera.ReleaseHeldInput();
                    cameraDragging = false;
                }
                // the main window on another monitor: the vsync thread waits on that one's output (Linux)
                if (ev.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED && ev.window.windowID == SDL_GetWindowID(window))
                    vsyncSource.OnDisplayChanged(window);
                if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || ev.window.event == SDL_WINDOWEVENT_EXPOSED
                    || ev.window.event == SDL_WINDOWEVENT_CLOSE)
                {
                    redraw = true;
                    refreshTouchRect();
                }
                break;
            }
            case SDL_KEYDOWN:
            case SDL_KEYUP:
            {
                if (menus)
                    break;
                // the keys work in whichever window has the focus: the input mapping's, then the fixed F-keys
                input.OnEvent(ev);
                if (ev.type == SDL_KEYDOWN && !ev.key.repeat)
                    hotkey(ev.key.keysym.sym, ev.key.keysym.mod, ev.key.windowID);
                break;
            }
            case SDL_MOUSEBUTTONDOWN:
                mouseX = ev.button.x;
                mouseY = ev.button.y;
                mouseWindow = ev.button.windowID;
                // touch comes from the window that shows the bottom screen
                if (!menus && ev.button.button == SDL_BUTTON_LEFT && ev.button.windowID == SDL_GetWindowID(windows.BottomWindow()))
                    touchAt(ev.button.x, ev.button.y);
                // and a drag on the top screen's picture moves the camera, as a finger does (WideCameraTouchHandler)
                if (!menus && ev.button.button == SDL_BUTTON_LEFT && !touching && cameraTakesMouse(ev.button.windowID, ev.button.x, ev.button.y))
                {
                    cameraDragging = true;
                    cameraDragX = ev.button.x;
                    cameraDragY = ev.button.y;
                    camera.SetTouching(true);
                }
                break;
            case SDL_MOUSEMOTION:
                mouseX = ev.motion.x;
                mouseY = ev.motion.y;
                mouseWindow = ev.motion.windowID;
                if (!menus && touching && ev.motion.windowID == SDL_GetWindowID(windows.BottomWindow()))
                    touchAt(ev.motion.x, ev.motion.y);
                if (cameraDragging)
                {
                    // as fractions of the drawn picture, so it follows the pointer
                    Frontend::Rect r = windows.TopRect();
                    float sx, sy;
                    drawableScale(ev.motion.windowID, sx, sy);
                    if (r.W > 0 && r.H > 0)
                        camera.OnTouchMove((ev.motion.x - cameraDragX) * sx / r.W, 1.f, (ev.motion.y - cameraDragY) * sy / r.H);
                    cameraDragX = ev.motion.x;
                    cameraDragY = ev.motion.y;
                }
                break;
            case SDL_MOUSEBUTTONUP:
                if (ev.button.button == SDL_BUTTON_LEFT && touching)
                {
                    touching = false;
                    if (emu)
                        emu->releaseScreen();
                }
                if (ev.button.button == SDL_BUTTON_LEFT && cameraDragging)
                {
                    cameraDragging = false;
                    camera.SetTouching(false);
                }
                break;
            case SDL_MOUSEWHEEL:
                // a wheel step on the top screen's picture zooms as a pinch would: away from you in, towards you out
                if (!menus && ev.wheel.windowID == mouseWindow && cameraTakesMouse(ev.wheel.windowID, mouseX, mouseY))
                {
                    float steps = ev.wheel.preciseY * (ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f);
                    camera.OnTouchMove(0.f, std::pow(CAMERA_WHEEL_PINCH, std::clamp(steps, -10.f, 10.f)), 0.f);
                }
                break;
            case SDL_JOYDEVICEADDED:
            {
                // a pad SDL has no mapping for shows up as a joystick only: logged, and said, so it doesn't look ignored
                std::string name;
                if (!input.DescribeJoystick(ev.jdevice.which, name) && (!opts.Hidden || SDL_JoystickIsVirtual(ev.jdevice.which)))
                    ui.Toast(name + " has no controller mapping");
                break;
            }
            case SDL_CONTROLLERDEVICEADDED:
                input.OpenController(ev.cdevice.which);
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                input.CloseController(ev.cdevice.which);
                break;
            case SDL_CONTROLLERBUTTONDOWN:
            case SDL_CONTROLLERBUTTONUP:
                // With the camera on, the right stick click toggles camera or touch cursor.
                if (!menus && emu && camera.IsEnabled() && ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK)
                {
                    if (ev.type == SDL_CONTROLLERBUTTONDOWN)
                    {
                        rightStickCamera = !rightStickCamera;
                        input.RightStickMovesCursor = !rightStickCamera;
                        camera.OnSticks(0.f, 0.f, false);
                        ui.Toast(rightStickCamera ? "Right stick: camera" : "Right stick: touch cursor");
                        printf("right stick: %s\n", rightStickCamera ? "camera" : "touch cursor");
                    }
                    break;
                }
                if (!menus)
                    input.OnEvent(ev);
                break;
            case SDL_CONTROLLERAXISMOTION:
                if (!menus)
                    input.OnEvent(ev);
                break;
            default: break;
            }
        }
        // combos held long enough, the touch cursor's move; then the DS buttons for the next frame (none under a menu)
        input.Tick();
        keyMask = emu && !ui.IsOpen() ? input.GameMask() : 0;
        // Camera sticks and D-pad input, not while a menu is up.
        if (emu && !ui.IsOpen() && camera.IsEnabled())
        {
            float rightX = 0.f, rightY = 0.f;
            bool isLeftStickPushed = false;
            input.CameraSticks(rightX, rightY, isLeftStickPushed, CAMERA_LEFT_STICK_MOVE_THRESHOLD);
            camera.OnSticks(rightStickCamera ? rightX : 0.f, rightStickCamera ? rightY : 0.f, isLeftStickPushed);
        }
        {
            using Frontend::WideCameraDirection;
            const std::pair<Frontend::Action, WideCameraDirection> directions[] = {{Frontend::Action::Up, WideCameraDirection::Up},
                {Frontend::Action::Down, WideCameraDirection::Down}, {Frontend::Action::Left, WideCameraDirection::Left},
                {Frontend::Action::Right, WideCameraDirection::Right}};
            u32 held = keyMask;
            for (const auto& [action, direction] : directions)
            {
                u32 bit = 1u << (int)action;
                if ((held & bit) != (cameraDirections & bit))
                    camera.OnKey(direction, (held & bit) != 0);
            }
            cameraDirections = held;
        }
        {
            // the touch cursor taps where it is, as long as the tap is held
            Frontend::Input::Cursor cursor = input.GetCursor();
            if (emu && !ui.IsOpen() && cursor.Pressed)
            {
                if (!padTouching)
                    printf("touch cursor: tap at DS %d,%d\n", (int)cursor.X, (int)cursor.Y);
                emu->touchScreen((u16)cursor.X, (u16)cursor.Y);
                padTouching = true;
            }
            else if (padTouching)
            {
                padTouching = false;
                if (emu && !touching)
                    emu->releaseScreen();
            }
            if (cursor.Visible != lastCursor.Visible || cursor.Pressed != lastCursor.Pressed
                || (cursor.Visible && (cursor.X != lastCursor.X || cursor.Y != lastCursor.Y)))
                redraw = true;
            lastCursor = cursor;
        }

        // Drain emulator events, emulator-thread waits and the menus' queued actions.
        messenger->Drain();
        // the achievements' events, printed (a tracker's every change left out) and shown by the menus (popups, indicators, the list)
        achievements.DrainEvents(achievementEvents);
        for (const Frontend::AchievementEvent& event : achievementEvents)
        {
            using RaEvent = Frontend::AchievementEvent::Type;
            if (event.Kind != RaEvent::LeaderboardTrackerUpdate)
                printf("ra: %s\n", Frontend::DescribeEvent(event).c_str());
            if (event.Kind == RaEvent::GameLoaded || event.Kind == RaEvent::GameHasNoAchievements || event.Kind == RaEvent::GameLoadFailed)
                raLoadSettled = true;
            ui.OnAchievementEvent(event);
        }
        if (!achievementEvents.empty())
            fflush(stdout);
        // a game from the menus that the core stopped: back to the library, with the app's toast for the reason
        if (running && emu && stopRequested && emuThread.IsFinished())
        {
            printf("the core stopped the game (reason %d)\n", (int)stopReason);
            stopGame();
            if (ui.TopId() != "library")
                ui.ShowStart();
            if (stopReason == Platform::StopReason::GBAModeNotSupported)
                ui.Toast("GBA mode is not supported");
            else if (stopReason == Platform::StopReason::BadExceptionRegion)
                ui.Toast("An error was encountered during the ROM's execution");
        }
        if (!running || (emu && emuThread.IsFinished()))
            break;

        // --open and pause/achievements waits, for about ten seconds of frames at most.
        bool waitForRa = pendingOpen == "pause/achievements" && emu && achievements.IsEnabled() && !raLoadSettled && presentedThisGame < 600;
        if (!pendingOpen.empty() && (!emu || presentedThisGame > 0) && !waitForRa)
        {
            if (!ui.OpenPath(pendingOpen))
            {
                fprintf(stderr, "--open %s: no such screen%s\n", pendingOpen.c_str(), emu ? "" : " without a game");
                openFailed = true;
                running = false;
                break;
            }
            pendingOpen.clear();
        }

        // a menu opened over the game pauses it, with its held keys let go; closed, the game goes on
        bool overGame = emu && ui.IsOpen();
        if (overGame != menuOverGame)
        {
            menuOverGame = overGame;
            if (overGame)
            {
                // the menus take the input from here: nothing stays held for the game
                input.ReleaseAll();
                keyMask = 0;
                // and the camera's, whose releases the menus take (the app's onOverlaysPresent)
                camera.ReleaseHeldInput();
                cameraDragging = false;
                if (touching || padTouching)
                {
                    touching = padTouching = false;
                    emu->releaseScreen();
                }
                emuThread.Pause();
                audio.SetRunning(false);
            }
            else
            {
                paused = false;
                emuThread.Resume();
                audio.SetRunning(true);
            }
            updateFastForward();
        }

        // Unpaced draws the newest frame; paced makes one pass per vsync, presenting the due frame or the previous one.
        bool uiActive = ui.Active();
        bool gameIdle = !emu || emuThread.IsParked();
        PresentVsync vsync = waitForPresentVsync();
        Frame* frame = nullptr;
        if (emu && vsync.On)
        {
            // Wait only while nothing due is queued and the emulating frame can still be due on this vsync.
            int64_t toleranceNs = vsync.PeriodNs / PRESENT_DUE_TOLERANCE_REFRESH_DENOMINATOR;
            int64_t deadlineNs = vsync.Ns + vsync.PeriodNs - 2 * renderTime.MeanNs;
            frame = AcquireFrame(*emu, std::nullopt, vsync.Ns, toleranceNs);
            while (!gameIdle && !(frame && frame->sequence != acquiredSequence)
                && IsDueOn(emuThread.UpcomingFrameDueNs(), vsync.Ns, toleranceNs) && emuThread.WaitForFrame(deadlineNs))
                frame = AcquireFrame(*emu, std::nullopt, vsync.Ns, toleranceNs);
        }
        else if (emu)
            frame = AcquireFrame(*emu, std::chrono::steady_clock::now() + std::chrono::milliseconds(8));
        if (frame)
            acquiredSequence = frame->sequence;
        auto renderStart = std::chrono::steady_clock::now();
        bool newFrame = frame && frame->sequence != lastSequence;
        bool again = vsync.On && frame && !gameIdle;
        // Draw menus at about 60 fps when nothing else paces the loop.
        bool idleUi = uiActive && gameIdle && !opts.Unthrottled;
        bool skipVsync = idleUi && vsync.On && vsync.Ns - lastPresentVsyncNs < UI_FRAME_NS - vsync.PeriodNs / 2;
        if (!skipVsync && (newFrame || redraw || uiActive || again))
        {
            if (idleUi && !vsync.On && !FramePacingOn(opts))
            {
                auto due = lastPresent + std::chrono::microseconds(16667);
                if (std::chrono::steady_clock::now() < due)
                    std::this_thread::sleep_until(due);
            }
            // RetroAchievements' indicators go with each present, without drawing every pass as the screens and popups do
            uiBuilt = uiActive || ui.HasIndicators();
            if (uiBuilt)
                ui.BuildFrame();
            present(frame);
            lastPresent = std::chrono::steady_clock::now();
            if (vsync.On)
            {
                lastPresentVsyncNs = vsync.Ns;
                renderTime.Track(std::chrono::duration_cast<std::chrono::nanoseconds>(lastPresent - renderStart).count());
            }
            if (frame)
                lastSequence = frame->sequence;
            redraw = false;
            if (gameIdle)
            {
                uiFrames++;
                if (opts.Frames && currentFrame + uiFrames >= opts.Frames)
                    running = false;
            }
        }
        else if (!emu && !vsync.On)
            SDL_Delay(5);
        // after each pass of the loop (a UI frame when the menus are up), also while the game is held with nothing drawn
        scriptTick();

        auto now = std::chrono::steady_clock::now();
        double secs = std::chrono::duration<double>(now - secondStart).count();
        if (secs >= 1.0)
        {
            std::lock_guard guard(titleStats.Lock);
            const std::vector<double>& work = titleStats.Second.WorkMs;
            double sum = 0;
            for (double ms : work)
                sum += ms;
            if (emu)
            {
                char title[256];
                snprintf(title, sizeof(title), " - %s %dx - %.1f fps - %.2f ms%s", RendererName(titleStats.Renderer),
                    titleStats.Scale, work.size() / secs, work.empty() ? 0.0 : sum / work.size(), paused || menuOverGame ? " (paused)" : "");
                windows.UpdateTitles(title);
            }
            if (opts.AudioLog)
            {
                // the game's pace over the same second, which the audio follows
                printf("audio: game at %.2f fps\n", work.size() / secs);
                audio.PrintStats();
            }
            titleStats.Second.WorkMs.clear();
            secondStart = now;
        }
    }

    // Out of the frame loop first, still serving what the emulator thread may wait for, so the last frame stays for the shots below
    if (emu)
    {
        emuThread.RequestFinish();
        while (!emuThread.IsFinished())
        {
            messenger->Drain();
            SDL_Delay(1);
        }
    }
    double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - runStart).count();

    // --frames or the UI script ended the run: the window as it was last drawn, menus included
    bool reachedFrames = opts.Frames && currentFrame + uiFrames >= opts.Frames;
    if ((reachedFrames || scriptEnded) && !opts.WindowShotPath.empty())
        windowShot(opts.WindowShotPath);
    if ((reachedFrames || scriptEnded) && (!opts.DepthShotPath.empty() || !opts.DepthRawPath.empty()))
    {
        Frame* frame = emu ? AcquireFrame(*emu, std::nullopt) : nullptr;
        if (frame)
        {
            PrepareFrame(frame);
            DepthShot(*frame, opts.DepthShotPath, opts.DepthRawPath);
            ReleaseFrame(frame);
        }
        else
            fprintf(stderr, "--depth-shot: no frame\n");
    }

    stats.Print(statsLabel.c_str(), wall);
    presentStats.Print("present (--gpu-sync)", wall);
    printf("presented: %u frames in %.2f s (%.1f per second), %s\n", presented, wall, presented / wall,
        windows.IsDetached() ? "detached (two windows)" : "together");
    if (presentedAt1x)
        printf("presented at 1x: %u frames had a screen at 1x (GPU::Comp1x), the first at present %u\n", presentedAt1x, firstPresentedAt1x);
    else
        printf("presented at 1x: none\n");
    if (framePacingRan)
    {
        // over the run's games, the frames at normal speed: paced and locked to the vsync grid, and the ones the timer ran with pacing on
        Frontend::EmulatorThread::PacingStats pacing = emuThread.GetPacingStats();
        auto percent = [&](uint64_t count) { return pacing.Frames ? 100.0 * (double)count / (double)pacing.Frames : 0.0; };
        int64_t periodNs = vsyncSource.Tracker()->getRefreshPeriodNs();
        printf("pacing: %llu frames at normal speed, %.1f%% paced, %.1f%% locked, divisor %d, refresh %.4f ms (%.3f Hz), %llu on the timer; "
            "present loop on %llu vsyncs, %llu missed\n",
            (unsigned long long)pacing.Frames, percent(pacing.Paced), percent(pacing.Locked), pacing.LastDivisor, periodNs / 1e6,
            periodNs > 0 ? 1e9 / (double)periodNs : 0.0, (unsigned long long)pacing.TimerWithPacing, (unsigned long long)presentVsyncPasses,
            (unsigned long long)presentVsyncsMissed);
    }
    if (!opts.ScreenshotPath.empty() && !startFailed && emu)
        screenshot(opts.ScreenshotPath);

    // The instance goes on the emulator thread with its context current; audio lets go of it first.
    audio.SetInstance(nullptr);
    input.StopRumble();
    emuThread.Stop();
    emu = nullptr;
    achievements.EndSession();
    // the scripts' last storage, which the instance's stop put in the outbox
    messenger->EndLuaSession();
    luaSession.End();
    // before the main window it watches goes
    vsyncSource.Stop();
    // what waited to be written (the library's last focused game)
    settings.SaveIfChanged();
    ui.Shutdown();
    // the sync stopped (its requests cancelled), then the library's worker (a scan stops between two files)
    metadata.Close();
    badges.Close();
    library.Close();
    // RetroAchievements' last requests (an unlock on its way gets a moment), then its client, and its last events printed
    achievements.Close();
    achievements.DrainEvents(achievementEvents);
    for (const Frontend::AchievementEvent& event : achievementEvents)
        printf("ra: %s\n", Frontend::DescribeEvent(event).c_str());
    MelonDSAndroid::frontendContext.eventMessenger = nullptr;
    presenter.Free();
    audio.Close();
    SDL_GL_DeleteContext(emuContext);
    SDL_DestroyWindow(emuWindow);
    // the window places saved, and the second window closed
    windows.Close();
    SDL_GL_DeleteContext(uiContext);
    SDL_DestroyWindow(window);
    SDL_Quit();
#ifdef _WIN32
    CoUninitialize();
    timeEndPeriod(1);
#endif
    if (Frontend::LogFile)
        fclose(Frontend::LogFile);
    fflush(stdout);
    return startFailed || openFailed ? 1 : stateFailed ? 2 : 0;
}
