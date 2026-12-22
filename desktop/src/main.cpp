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
#include "GBACart.h"
#include "GPU.h"
#include "GPU_Shadow2D.h"
#include "GPU3D_Soft.h"
#include "GPU3D_OpenGL.h"
#include "GPU3D_Compute.h"
#include "OpenGLSupport.h"
#include "Platform.h"
#include "Savestate.h"

// the app's shared native code (app/src/main/cpp/SharedNative.cmake)
#include "FrontendContext.h"
#include "MelonInstance.h"
#include "gamestate/GameState.h"
#include "MonotonicClock.h"
#include "renderer/FramePacing.h"
#include "renderer/FrameQueue.h"
#include "renderer/GpuFence.h"
#include "retroachievements/RetroAchievementsManager.h"

#include "achievements/Achievements.h"
#include "achievements/BadgeCache.h"
#include "Audio.h"
#include "CommandLine.h"
#include "Controls.h"
#include "DebugDumps.h"
#include "DesktopEventMessenger.h"
#include "EmulatorThread.h"
#include "FileDialog.h"
#include "FileUtil.h"
#include "Frontend.h"
#include "GameSession.h"
#include "ImageFile.h"
#include "Input.h"
#include "Library.h"
#include "MetadataSync.h"
#include "Secret.h"
#include "Presenter.h"
#include "layout/Layouts.h"
#include "render/Backgrounds.h"
#include "RomFile.h"
#include "RunConfig.h"
#include "RunOptions.h"
#include "SaveSlots.h"
#include "PosixCompat.h"
#include "ScreenWindows.h"
#include "Settings.h"
#include "StateFiles.h"
#include "UiScript.h"
#include "UiScriptRunner.h"
#include "VsyncSource.h"
#include "camera/WideCameraController.h"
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

using Frontend::ApplySet;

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
    Frontend::GameSession::LayoutPicks layoutPicks;
    if (!opts.LayoutArg.empty() && !(layoutPicks.RunLayout = layouts.FindByName(opts.LayoutArg)))
    {
        fprintf(stderr, "no layout called %s; there are:\n", opts.LayoutArg.c_str());
        for (const Frontend::LayoutChoice& c : layouts.All())
            fprintf(stderr, "  %s  %s%s\n", c.Id().c_str(), c.DisplayName.c_str(), c.Alias.empty() ? "" : (" (" + c.Alias + ")").c_str());
        return 1;
    }
    layoutPicks.RunLayoutId = layoutPicks.RunLayout ? layoutPicks.RunLayout->Id() : "";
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
        Frontend::BuiltInLayout shape = Frontend::GameSession::ResolveLayout(layoutPicks, layouts, settings, nullptr).BuiltIn;
        windowOptions.DefaultShape = shape == Frontend::BuiltInLayout::Horizontal ? Frontend::Layout::Horizontal
            : shape == Frontend::BuiltInLayout::TopOnly ? Frontend::Layout::TopOnly
            : shape == Frontend::BuiltInLayout::BottomOnly ? Frontend::Layout::BottomOnly : Frontend::Layout::Vertical;
    }
    windows.SetLayout(Frontend::GameSession::ResolveLayout(layoutPicks, layouts, settings, nullptr));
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

    // UI frames while no game frame runs (the start screen, a menu over the paused game), which --frames counts too
    std::atomic<u32> uiFrames = 0;
    bool running = true;
    // fast forward held (the input mapping's)
    bool ffHold = false;
    // the windows want drawing again (a layout, fit or filter change)
    bool redraw = false;
    u32 presented = 0;
    // GPU::Comp1x: presented frames with a screen the compositor drew at 1x, and the first one's number, for the run's summary
    u32 presentedAt1x = 0, firstPresentedAt1x = 0;
    // --gpu-sync: each game frame's present with its GPU work (the screen filters and the Lua passes), for the run's summary
    FrameStats presentStats;
    TitleStats titleStats;
    auto runStart = std::chrono::steady_clock::now();
    auto secondStart = runStart;
    // the mouse's left button dragging the top screen's camera window: where it was last (window points)
    int cameraDragX = 0, cameraDragY = 0;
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


    // emulator thread: [task] on the UI thread, waited for
    auto runOnUiThread = [&](std::function<void()> task)
    {
        std::promise<void> done;
        messenger->Post([&] { task(); done.set_value(); });
        done.get_future().wait();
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
    Frontend::GameSession session(opts, settings, layouts, library, windows, presenter, audio, input, emuThread, achievements, luaSession,
        metadata, *messenger, profileDir, temporaryProfile, emuWindow, emuContext, callbacks, std::move(layoutPicks));
    luaSession.Hooks.OnWideCameraChanged = [&](const Frontend::WideCameraRequest& request) { session.Camera.SetScriptRequest(request); };
    // The command line's game and test runs end the app when the core stops; a game from the menus goes back to the library (main loop).
    Platform::StopReason stopReason = Platform::StopReason::Unknown;
    messenger->OnStop = [&](Platform::StopReason reason)
    {
        session.StopRequested = true;
        stopReason = reason;
        if (session.CommandLineGame || opts.Hidden || opts.Frames != 0)
            running = false;
    };

    // UI thread: saves the newest frame (the last one the emulator pushed) at the internal resolution
    auto screenshot = [&](const std::string& path)
    {
        std::vector<u8> pixels;
        int w = 0, h = 0;
        Frame* frame = session.Emu ? AcquireFrame(*session.Emu, std::nullopt) : nullptr;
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
        if (session.CommandLineGame && !opts.StatePath.empty() && session.BootHardcore)
            fprintf(stderr, "ra: --state ignored in hardcore mode\n");
        else if (session.CommandLineGame && !opts.StatePath.empty() && !LoadStateFile(opts, instance, opts.StatePath))
        {
            session.StartFailed = true;
            return false;
        }
        return true;
    };
    bool lastWideField = false;
    std::vector<s16> audioBuf(2 * 1024);
    callbacks.BeforeFrame = [&](MelonDSAndroid::MelonInstance& instance, u32 frame)
    {
        if (session.StopRequested || (opts.Frames && frame + uiFrames >= opts.Frames))
            return false;
        // the trim a (re)started audio stream asked for, at the frame's start
        if (audio.IsOpen())
            audio.BeforeFrame(instance);

        // Send the whole key mask every frame; a reset or state load changes core keys behind the instance's back.
        u32 mask = session.KeyMask | (session.CommandLineGame ? Frontend::PressMask(opts.Presses, frame) : 0);
        for (u32 bit = 0; bit < 12; bit++)
            (mask & (1u << bit)) ? instance.pressKey(bit) : instance.releaseKey(bit);

        // --touch: a point of the bottom screen's window, through the same mapping as the mouse
        if (session.CommandLineGame && !opts.Touches.empty())
        {
            bool held = false;
            for (const Options::Touch& touch : opts.Touches)
            {
                if (frame < touch.From || frame > touch.To)
                    continue;
                Frontend::Rect r;
                {
                    std::lock_guard guard(session.TouchLock);
                    r = session.TouchRect;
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
            if (!held && session.ScriptTouching)
                instance.releaseScreen();
            session.ScriptTouching = held;
        }

        for (const Options::At& at : opts.Ats)
        {
            if (!session.CommandLineGame || at.Frame != frame)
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
                else if (session.HardcoreNow())
                    fprintf(stderr, "ra: --at %u:state ignored in hardcore mode\n", at.Frame);
                else if (!LoadStateFile(opts, instance, opts.StatePath))
                {
                    fprintf(stderr, "--at %u:state: the state didn't load, stopping\n", at.Frame);
                    session.StateFailed = true;
                    return false;
                }
            }
            else if (at.Action.rfind("save=", 0) == 0)
                SaveStateToPath(instance, Frontend::PathFromUtf8(at.Action.substr(5)));
            else if (at.Action.rfind("scale=", 0) == 0)
            {
                session.Scale = std::clamp(atoi(at.Action.c_str() + 6), 1, 16);
                session.UpdateConfiguration(instance);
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
                session.Renderer = at.Action == "renderer=gl" ? RendererType::OpenGL
                         : at.Action == "renderer=compute" ? RendererType::Compute : RendererType::Software;
                session.UpdateConfiguration(instance);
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
        if (session.PrintRenderer)
        {
            printf("renderer: %s, scale %d, width %d, margin %d\n", RendererName(current), ActiveScale(instance), opts.WideWidth, opts.WideMargin);
            session.PrintRenderer = false;
        }
        session.Stats.Add(workMs);
        session.StatsLabel = RendererName(current);
        {
            std::lock_guard guard(titleStats.Lock);
            titleStats.Second.Add(workMs);
            titleStats.Renderer = current;
            titleStats.Scale = ActiveScale(instance);
        }
        session.CurrentFrame = frame + 1;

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
            if (mode != session.LastShadowMode)
            {
                printf("frame %u: GPU 2D shadow mode %d\n", frame, mode);
                session.LastShadowMode = mode;
            }
            // and the field edge carry on the overworld
            if (nds.GPU.WideFieldEdges != lastWideField)
            {
                printf("frame %u: field edge carry %s\n", frame, nds.GPU.WideFieldEdges ? "on" : "off");
                lastWideField = nds.GPU.WideFieldEdges;
            }
            // Polled every frame, as the camera does
            int scene = instance.pollGameScene();
            if (scene != session.LastScene)
            {
                const char* name = MelonDSAndroid::GameState::getSceneName(scene);
                printf("frame %u: game state %s\n", frame, name ? name : "unknown");
                session.LastScene = scene;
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


    // the mouse at window point x,y of the window that shows the bottom screen
    auto touchAt = [&](int x, int y)
    {
        Frontend::Rect r = windows.BottomRect();
        if (r.W <= 0 || !session.Emu)
            return;
        // window points to drawable pixels, as the rect is in the latter
        SDL_Window* bottom = windows.BottomWindow();
        int ww, wh, dw, dh;
        SDL_GetWindowSize(bottom, &ww, &wh);
        SDL_GL_GetDrawableSize(bottom, &dw, &dh);
        float px = x * (float)dw / ww, py = y * (float)dh / wh;
        int tx = (int)((px - r.X) / r.W * 256), ty = (int)((py - r.Y) / r.H * 192);
        if (!session.Touching && (tx < 0 || tx > 255 || ty < 0 || ty > 191))
            return;
        session.Touching = true;
        session.Emu->touchScreen((u16)std::clamp(tx, 0, 255), (u16)std::clamp(ty, 0, 191));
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
        if (!session.Emu || ui.IsOpen() || !cursor.Visible)
            return;
        float px = r.X + (cursor.X + 0.5f) / 256 * r.W, py = r.Y + (cursor.Y + 0.5f) / 192 * r.H;
        p.DrawCursor(px, py, std::max(6.f, r.W / 256 * 6), cursor.Pressed, w, h);
    };
    session.UpdateFastForward = [&]
    {
        bool on = session.Emu && !ui.IsOpen() && (ffHold || session.FfToggle);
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
        session.Picks.LuaLayoutId = layoutId;
        session.ApplyLayout();
        redraw = true;
    };
    luaSession.Hooks.LayoutExists = [&](const std::string& id) { return layouts.Find(id) != nullptr; };
    // the swap and the fast forward toggle (not the held one), as getLuaUiSetting reads them; show_controls has no desktop equivalent
    luaSession.Hooks.GetUiSetting = [&](Frontend::LuaUiSetting setting)
    {
        return setting == Frontend::LuaUiSetting::SwapScreens ? windows.IsSwapped()
                                                              : setting == Frontend::LuaUiSetting::FastForward && session.FfToggle;
    };
    luaSession.Hooks.ApplyUiSetting = [&](Frontend::LuaUiSetting setting, bool value)
    {
        if (setting == Frontend::LuaUiSetting::SwapScreens)
        {
            windows.SetSwapped(value);
            session.RefreshTouchRect();
            redraw = true;
        }
        else if (setting == Frontend::LuaUiSetting::FastForward)
        {
            session.FfToggle = value;
            session.UpdateFastForward();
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
        Frontend::RomConfig config = library.GetConfig(session.GameConfigKey);
        if (Frontend::LuaSession::MergeOptions(config.LuaScripts, fileName, values) && !library.SetConfig(session.GameConfigKey, config))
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
    session.OnAchievementSessionEnd = [&] { ui.EndAchievementSession(); };
    host.HardcoreSession = [&] { return session.Emu != nullptr && session.HardcoreNow(); };
    host.HardcoreAtNextStart = [&] { return achievements.WouldStartHardcore(settings.GetBool("ra_hardcore_enabled", false)); };
    // the player stopping the game or quitting: asked first while an unlock or a score hasn't reached RetroAchievements yet
    auto confirmStop = [&](std::function<void()> stop)
    {
        if (!session.Emu || !achievements.HasPendingUnlocks())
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
    host.GameRunning = [&] { return session.Emu != nullptr; };
    host.GameTitle = [&] { return Frontend::PathToUtf8(Frontend::PathFromUtf8(session.RomPath).stem()); };
    host.RendererStatus = [&]
    {
        std::lock_guard guard(titleStats.Lock);
        if (titleStats.Renderer == RendererType::Software)
            return std::string("Software");
        return std::string(RendererName(titleStats.Renderer)) + " " + std::to_string(titleStats.Scale) + "x";
    };
    host.Reset = [&]
    {
        if (session.Emu)
            emuThread.Post([&](MelonDSAndroid::MelonInstance& instance)
            {
                instance.reset();
                SetDateTime(opts, *instance.getNds());
                printf("reset\n");
                // (the reset reset the achievements' progress too: the list shows it)
                messenger->Post([&] { ui.AchievementsChanged(); });
            });
    };
    host.ListSlots = [&] { return session.Slots.List(); };
    host.SlotFileNames = [&] { return session.Slots.FileNames(); };
    host.SaveSlot = [&](int slot, std::function<void(bool)> done)
    {
        if (!session.Emu)
        {
            done(false);
            return;
        }
        fs::path file = session.Slots.StatePath(slot);
        // Saves the state between frames, then the slot screenshot from the newest pushed frame.
        emuThread.Post([&, slot, file, done](MelonDSAndroid::MelonInstance& instance)
        {
            bool ok = SaveStateToPath(instance, file);
            messenger->Post([&, slot, ok, done]
            {
                if (ok && session.Emu)
                {
                    // the old picture goes first, as the app deletes it before it takes the new one
                    session.Slots.DeleteScreenshot(slot);
                    std::vector<u8> pixels;
                    int w = 0, h = 0;
                    Frontend::FrameView view;
                    if (Frame* frame = AcquireFrame(*session.Emu, std::nullopt))
                    {
                        PrepareFrame(frame);
                        view = Frontend::FrameView::Of(*frame);
                        bool read = presenter.ReadFrame(view, pixels, w, h, LuaDrawingsInStatePictures(settings));
                        ReleaseFrame(frame);
                        if (read
                            && session.Slots.WriteScreenshot(slot, pixels, w, h, view.TopWidth, view.TopMargin, view.NativeLeft(), view.NativeTop()))
                            printf("slot %d screenshot: %s\n", slot, Frontend::PathToUtf8(session.Slots.ScreenshotPath(slot)).c_str());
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
        if (!session.Emu)
        {
            done(false);
            return;
        }
        // the menus and the hotkey don't offer it in hardcore; this is the last stop
        if (session.HardcoreNow())
        {
            fprintf(stderr, "ra: loading a state is off in hardcore mode\n");
            done(false);
            return;
        }
        fs::path file = session.Slots.StatePath(slot);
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
                session.Stop();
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
        if (session.Emu && achievements.HasPendingUnlocks())
            printf("ra: a hidden run quits with an unlock or a score not sent yet\n");
        running = false;
    };
    // Set while a menu game unpacks, so no other game starts meanwhile.
    bool menuBooting = false;
    // Menu game start: [file] is the ROM to load, or empty with [error] when unpacking failed.
    auto bootFromMenus = [&](const std::string& path, const std::string& file, const std::string& error)
    {
        menuBooting = false;
        if (!file.empty() && session.Boot(path, false, file))
            ui.CloseAll();
        else
        {
            if (!error.empty())
                fprintf(stderr, "can't open %s: %s\n", path.c_str(), error.c_str());
            // back to the library (the game that ran before is stopped)
            if (!session.Emu && ui.TopId() != "library")
                ui.ShowStart();
            ui.Toast(!session.BootError.empty() ? session.BootError
                                                : "Couldn't open " + Frontend::PathToUtf8(Frontend::PathFromUtf8(path).filename()));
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
        using LayoutFrom = Frontend::GameSession::LayoutFrom;
        LayoutFrom from;
        session.ResolveLayout(&from, false);
        return from == LayoutFrom::Run ? "run" : from == LayoutFrom::Game ? "game" : "global";
    };
    host.PickLayoutInGame = [&](const std::string& id) { session.PickLayout(id); };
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
        session.Picks.RunLayout = session.Picks.RunLayoutId.empty() ? nullptr : layouts.Find(session.Picks.RunLayoutId);
        session.ApplyLayout();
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
        session.RefreshTouchRect();
    };
    host.IsSwapped = [&] { return windows.IsSwapped(); };
    host.ToggleSwap = [&]
    {
        luaSession.OnPlayerChanged(Frontend::LuaUiSetting::SwapScreens);
        windows.ToggleSwap();
        session.RefreshTouchRect();
    };
    host.Input = &input;
    host.DeleteSlot = [&](int slot) { return session.Slots.Delete(slot); };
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
        if (session.Emu)
            emuThread.Post([&, toggles](MelonDSAndroid::MelonInstance& instance) { opts.Toggles = toggles; session.UpdateConfiguration(instance); });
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
        if (session.Emu)
            emuThread.Post([&, config](MelonDSAndroid::MelonInstance& instance)
            {
                bool ditherChanged = config.Deband != opts.Render.Deband;
                opts.Render = config;
                if (ditherChanged)
                    session.UpdateConfiguration(instance);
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
            session.RefreshTouchRect();
            return true;
        }
        if (key == "desktop_swap_screens")
        {
            if (value.evaluate_as_boolean() != windows.IsSwapped())
            {
                luaSession.OnPlayerChanged(Frontend::LuaUiSetting::SwapScreens);
                windows.ToggleSwap();
            }
            session.RefreshTouchRect();
            return true;
        }
        if (key == "input_layout_id")
        {
            // the player's pick of the global layout wins over a script's
            luaSession.OnPlayerPickedLayout();
            settings.Set(key, value);
            session.ApplyLayout();
            return true;
        }
        if (key == "desktop_fit_top" || key == "desktop_fit_bottom")
        {
            std::string fit = text();
            windows.SetFit(key == "desktop_fit_top", fit == "integer" ? Frontend::Fit::Integer : fit == "stretch" ? Frontend::Fit::Stretch
                                                                                                                 : Frontend::Fit::Aspect);
            session.RefreshTouchRect();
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
            if (session.Emu)
                emuThread.Post([&, requested](MelonDSAndroid::MelonInstance& instance)
                {
                    session.Renderer = requested;
                    session.UpdateConfiguration(instance);
                });
            // the toggles shown for it change (edge marking for software, seams for OpenGL)
            return true;
        }
        if (key == "video_internal_resolution")
        {
            int value = std::clamp(settings.GetInt(key, 4), 1, 16);
            if (session.Emu)
                emuThread.Post([&, value](MelonDSAndroid::MelonInstance& instance) { session.Scale = value; session.UpdateConfiguration(instance); });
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
            session.UpdateFastForward();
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
        if (!session.Boot(opts.RomPath, true))
            return 1;
    }
    else
        ui.ShowStart(opts.OpenScreen == "library/details" ? Ui::LibraryOpen::Details
                     : opts.OpenScreen == "library/settings" ? Ui::LibraryOpen::Settings
                     : opts.OpenScreen == "library/settings/mods" ? Ui::LibraryOpen::SettingsMods : Ui::LibraryOpen::None);
    // --open: with a game once its first frame is shown, like the script
    std::string pendingOpen = openLibrary ? "" : opts.OpenScreen;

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
        Frame* frame = session.Emu ? AcquireFrame(*session.Emu, std::nullopt) : nullptr;
        if (frame)
        {
            PrepareFrame(frame);
            // the camera's window as last presented, without moving it on (a frame of another width draws without it)
            Frontend::FrameView view = Frontend::FrameView::Of(*frame);
            view.Window = session.LastWideWindow;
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
            session.Camera.SetScreensSwapped(windows.IsBottomScreenWide());
            view.Window = session.Camera.OnFrame(monotonicNanos(), view.TopWidth, view.TopMargin, view.TopWingLines, view.TopGuard);
            session.LastWideWindow = view.Window;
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
            session.PresentedThisGame++;
            if (frame->halvesAt1x != 0 && presentedAt1x++ == 0)
                firstPresentedAt1x = presented + 1;
        }
        else
            windows.Present(presenter, Frontend::FrameView(), [] {});
        // the main window's swap has returned: the vsync when no DRM output was found (Linux)
        vsyncSource.OnSwap(monotonicNanos());
        sendPresentation();
        presented++;
        session.RefreshTouchRect();
    };

    u64 lastSequence = 0;
    hotkey = [&](SDL_Keycode key, Uint16 mod, Uint32 windowId)
    {
        switch (key)
        {
        case SDLK_p:
            if (!session.Emu || ui.IsOpen())
                break;
            session.Paused = !session.Paused;
            session.Paused ? emuThread.Pause() : emuThread.Resume();
            audio.SetRunning(!session.Paused);
            // the camera's sticks, keys and drag, whose releases may come while it's paused
            session.Camera.ReleaseHeldInput();
            session.CameraDragging = false;
            break;
        case SDLK_r:
            if ((mod & KMOD_CTRL) && session.Emu)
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
            if (session.Emu)
                emuThread.Post([&, requested](MelonDSAndroid::MelonInstance& instance)
                {
                    session.Renderer = requested;
                    session.UpdateConfiguration(instance);
                });
            break;
        }
        case SDLK_F3:
        case SDLK_F4:
        {
            int step = key == SDLK_F3 ? -1 : 1;
            if (!session.Emu)
            {
                int value = std::clamp(settings.GetInt("video_internal_resolution", 4) + step, 1, 16);
                settings.Set("video_internal_resolution", picojson::value(std::to_string(value)));
                break;
            }
            emuThread.Post([&, step](MelonDSAndroid::MelonInstance& instance)
            {
                session.Scale = std::clamp(session.Scale + step, 1, 16);
                session.UpdateConfiguration(instance);
                // the settings are the UI thread's
                messenger->Post([&, value = session.Scale] { settings.Set("video_internal_resolution", picojson::value(std::to_string(value))); });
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
            session.PickLayout(all[(i + 1) % all.size()].Id());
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
        session.RefreshTouchRect();
    };

    // Hotkeys come from the input mapping; the defaults are in InputProfiles.cpp.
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
            if (session.Emu && !ui.IsOpen())
                ui.OpenPause();
            break;
        case Action::FastForwardHold:
            ffHold = down;
            session.UpdateFastForward();
            break;
        case Action::FastForward:
            if (!session.Emu || ui.IsOpen())
                break;
            luaSession.OnPlayerChanged(Frontend::LuaUiSetting::FastForward);
            session.FfToggle = !session.FfToggle;
            session.UpdateFastForward();
            ui.Toast(session.FfToggle ? "Fast forward on" : "Fast forward off");
            break;
        case Action::QuickSave:
        case Action::QuickLoad:
        {
            if (!session.Emu || ui.IsOpen() || quickBusy)
                break;
            bool save = action == Action::QuickSave;
            if (!save && host.HardcoreSession())
            {
                ui.Toast("Loading states is off in hardcore mode");
                break;
            }
            if (!save && !std::filesystem::exists(session.Slots.StatePath(0), ec))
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
            if (!session.Emu)
                break;
            if (screenshotDir.empty())
            {
                fprintf(stderr, "screenshot: no folder for it (no HOME)\n");
                break;
            }
            fs::create_directories(Frontend::PathFromUtf8(screenshotDir), ec);
            char name[64];
            snprintf(name, sizeof(name), "/frame%06u.bmp", session.CurrentFrame.load());
            screenshot(screenshotDir + name);
            break;
        }
        case Action::Rewind:
            if (session.Emu && !ui.IsOpen())
                ui.Toast("Rewind comes in a later version");
            break;
        case Action::WideCameraZoom:
            // the next zoom step, applied by the camera's next frame (none while it's off)
            if (session.Emu && !ui.IsOpen())
                session.Camera.OnZoomPress();
            break;
        default:
            // the DS buttons go through GameMask(), the touch tap through the cursor below
            break;
        }
        if (action >= Action::Pause)
            printf("hotkey: %s%s\n", Frontend::ActionKey(action), IsHeldAction(action) ? (down ? " down" : " up") : "");
        fflush(stdout);
        session.RefreshTouchRect();
    };

    // --ui-script's steps, one after each UI frame drawn
    Frontend::UiScriptRunner scriptRunner(std::move(script), session.Emu, session.PresentedThisGame, ui, library, metadata, emuThread, running,
        window, input, session.CurrentFrame, session.Paused, windowShot, screenshot);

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
        if (!session.Emu || ui.IsOpen() || !session.Camera.IsEnabled() || windowId != SDL_GetWindowID(windows.TopWindow()))
            return false;
        Frontend::Rect r = windows.TopRect();
        float sx, sy;
        drawableScale(windowId, sx, sy);
        float px = x * sx, py = y * sy;
        return r.W > 0 && r.H > 0 && px >= r.X && px < r.X + r.W && py >= r.Y && py < r.Y + r.H;
    };
    // draws left after a change (ImGui shows input a frame later), and the workers' last state, so the pass after it changes draws too
    int menuFrames = 0;
    bool menuWorkersBusy = false;
    uint64_t menuLibraryGeneration = 0;
    while (running)
    {
        SDL_Event ev;
        int events = 0;
        while (SDL_PollEvent(&ev))
        {
            events++;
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
                    session.Camera.ReleaseHeldInput();
                    session.CameraDragging = false;
                }
                // the main window on another monitor: the vsync thread waits on that one's output (Linux)
                if (ev.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED && ev.window.windowID == SDL_GetWindowID(window))
                    vsyncSource.OnDisplayChanged(window);
                if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || ev.window.event == SDL_WINDOWEVENT_EXPOSED
                    || ev.window.event == SDL_WINDOWEVENT_CLOSE)
                {
                    redraw = true;
                    session.RefreshTouchRect();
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
                if (!menus && ev.button.button == SDL_BUTTON_LEFT && !session.Touching
                    && cameraTakesMouse(ev.button.windowID, ev.button.x, ev.button.y))
                {
                    session.CameraDragging = true;
                    cameraDragX = ev.button.x;
                    cameraDragY = ev.button.y;
                    session.Camera.SetTouching(true);
                }
                break;
            case SDL_MOUSEMOTION:
                mouseX = ev.motion.x;
                mouseY = ev.motion.y;
                mouseWindow = ev.motion.windowID;
                if (!menus && session.Touching && ev.motion.windowID == SDL_GetWindowID(windows.BottomWindow()))
                    touchAt(ev.motion.x, ev.motion.y);
                if (session.CameraDragging)
                {
                    // as fractions of the drawn picture, so it follows the pointer
                    Frontend::Rect r = windows.TopRect();
                    float sx, sy;
                    drawableScale(ev.motion.windowID, sx, sy);
                    if (r.W > 0 && r.H > 0)
                        session.Camera.OnTouchMove((ev.motion.x - cameraDragX) * sx / r.W, 1.f, (ev.motion.y - cameraDragY) * sy / r.H);
                    cameraDragX = ev.motion.x;
                    cameraDragY = ev.motion.y;
                }
                break;
            case SDL_MOUSEBUTTONUP:
                if (ev.button.button == SDL_BUTTON_LEFT && session.Touching)
                {
                    session.Touching = false;
                    if (session.Emu)
                        session.Emu->releaseScreen();
                }
                if (ev.button.button == SDL_BUTTON_LEFT && session.CameraDragging)
                {
                    session.CameraDragging = false;
                    session.Camera.SetTouching(false);
                }
                break;
            case SDL_MOUSEWHEEL:
                // a wheel step on the top screen's picture zooms as a pinch would: away from you in, towards you out
                if (!menus && ev.wheel.windowID == mouseWindow && cameraTakesMouse(ev.wheel.windowID, mouseX, mouseY))
                {
                    float steps = ev.wheel.preciseY * (ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f);
                    session.Camera.OnTouchMove(0.f, std::pow(CAMERA_WHEEL_PINCH, std::clamp(steps, -10.f, 10.f)), 0.f);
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
                if (!menus && session.Emu && session.Camera.IsEnabled() && ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK)
                {
                    if (ev.type == SDL_CONTROLLERBUTTONDOWN)
                    {
                        session.RightStickCamera = !session.RightStickCamera;
                        input.RightStickMovesCursor = !session.RightStickCamera;
                        session.Camera.OnSticks(0.f, 0.f, false);
                        ui.Toast(session.RightStickCamera ? "Right stick: camera" : "Right stick: touch cursor");
                        printf("right stick: %s\n", session.RightStickCamera ? "camera" : "touch cursor");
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
        session.KeyMask = session.Emu && !ui.IsOpen() ? input.GameMask() : 0;
        // Camera sticks and D-pad input, not while a menu is up.
        if (session.Emu && !ui.IsOpen() && session.Camera.IsEnabled())
        {
            float rightX = 0.f, rightY = 0.f;
            bool isLeftStickPushed = false;
            input.CameraSticks(rightX, rightY, isLeftStickPushed, CAMERA_LEFT_STICK_MOVE_THRESHOLD);
            session.Camera.OnSticks(session.RightStickCamera ? rightX : 0.f, session.RightStickCamera ? rightY : 0.f, isLeftStickPushed);
        }
        {
            using Frontend::WideCameraDirection;
            const std::pair<Frontend::Action, WideCameraDirection> directions[] = {{Frontend::Action::Up, WideCameraDirection::Up},
                {Frontend::Action::Down, WideCameraDirection::Down}, {Frontend::Action::Left, WideCameraDirection::Left},
                {Frontend::Action::Right, WideCameraDirection::Right}};
            u32 held = session.KeyMask;
            for (const auto& [action, direction] : directions)
            {
                u32 bit = 1u << (int)action;
                if ((held & bit) != (cameraDirections & bit))
                    session.Camera.OnKey(direction, (held & bit) != 0);
            }
            cameraDirections = held;
        }
        {
            // the touch cursor taps where it is, as long as the tap is held
            Frontend::Input::Cursor cursor = input.GetCursor();
            if (session.Emu && !ui.IsOpen() && cursor.Pressed)
            {
                if (!session.PadTouching)
                    printf("touch cursor: tap at DS %d,%d\n", (int)cursor.X, (int)cursor.Y);
                session.Emu->touchScreen((u16)cursor.X, (u16)cursor.Y);
                session.PadTouching = true;
            }
            else if (session.PadTouching)
            {
                session.PadTouching = false;
                if (session.Emu && !session.Touching)
                    session.Emu->releaseScreen();
            }
            if (cursor.Visible != lastCursor.Visible || cursor.Pressed != lastCursor.Pressed
                || (cursor.Visible && (cursor.X != lastCursor.X || cursor.Y != lastCursor.Y)))
                redraw = true;
            lastCursor = cursor;
        }

        // Drain emulator events, emulator-thread waits and the menus' queued actions.
        bool drained = messenger->Drain();
        // the achievements' events, printed (a tracker's every change left out) and shown by the menus (popups, indicators, the list)
        achievements.DrainEvents(achievementEvents);
        for (const Frontend::AchievementEvent& event : achievementEvents)
        {
            using RaEvent = Frontend::AchievementEvent::Type;
            if (event.Kind != RaEvent::LeaderboardTrackerUpdate)
                printf("ra: %s\n", Frontend::DescribeEvent(event).c_str());
            if (event.Kind == RaEvent::GameLoaded || event.Kind == RaEvent::GameHasNoAchievements || event.Kind == RaEvent::GameLoadFailed)
                session.RaLoadSettled = true;
            ui.OnAchievementEvent(event);
        }
        if (!achievementEvents.empty())
            fflush(stdout);
        // a game from the menus that the core stopped: back to the library, with the app's toast for the reason
        if (running && session.Emu && session.StopRequested && emuThread.IsFinished())
        {
            printf("the core stopped the game (reason %d)\n", (int)stopReason);
            session.Stop();
            if (ui.TopId() != "library")
                ui.ShowStart();
            if (stopReason == Platform::StopReason::GBAModeNotSupported)
                ui.Toast("GBA mode is not supported");
            else if (stopReason == Platform::StopReason::BadExceptionRegion)
                ui.Toast("An error was encountered during the ROM's execution");
        }
        if (!running || (session.Emu && emuThread.IsFinished()))
            break;

        // --open and pause/achievements waits, for about ten seconds of frames at most.
        bool waitForRa = pendingOpen == "pause/achievements" && session.Emu && achievements.IsEnabled() && !session.RaLoadSettled
            && session.PresentedThisGame < 600;
        if (!pendingOpen.empty() && (!session.Emu || session.PresentedThisGame > 0) && !waitForRa)
        {
            if (!ui.OpenPath(pendingOpen))
            {
                fprintf(stderr, "--open %s: no such screen%s\n", pendingOpen.c_str(), session.Emu ? "" : " without a game");
                openFailed = true;
                running = false;
                break;
            }
            pendingOpen.clear();
        }

        // a menu opened over the game pauses it, with its held keys let go; closed, the game goes on
        bool overGame = session.Emu && ui.IsOpen();
        if (overGame != menuOverGame)
        {
            menuOverGame = overGame;
            if (overGame)
            {
                // the menus take the input from here: nothing stays held for the game
                input.ReleaseAll();
                session.KeyMask = 0;
                // and the camera's, whose releases the menus take (the app's onOverlaysPresent)
                session.Camera.ReleaseHeldInput();
                session.CameraDragging = false;
                if (session.Touching || session.PadTouching)
                {
                    session.Touching = session.PadTouching = false;
                    session.Emu->releaseScreen();
                }
                emuThread.Pause();
                audio.SetRunning(false);
            }
            else
            {
                session.Paused = false;
                emuThread.Resume();
                audio.SetRunning(true);
            }
            session.UpdateFastForward();
        }
        // no game or a paused one, and the sound faded out: the audio device pauses
        audio.PauseWhenSilent();

        // Unpaced draws the newest frame; paced makes one pass per vsync, presenting the due frame or the previous one.
        bool uiActive = ui.Active();
        bool gameIdle = !session.Emu || emuThread.IsParked();
        // idle menus and a minimized lone main window draw only on a change; --ui-script and --frames count UI frames, so they draw each pass
        bool scripted = opts.Frames || scriptRunner.WantsFrames();
        bool minimized = !scripted && !windows.IsDetached() && (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED);
        bool waitIdle = minimized && gameIdle;
        if (!scripted && !minimized && gameIdle && ui.IsOpen())
        {
            // what other threads change for the menus, polled; the pass after it stops draws its last result too
            bool workersBusy = library.Busy() || metadata.Busy() || badges.Pending() || ui.ArtPending() || input.Capturing();
            uint64_t libraryGeneration = library.Generation();
            Frame* shown = session.Emu ? AcquireFrame(*session.Emu, std::nullopt) : nullptr;
            // and every 10 s for the text that follows the clock ("Played 5 minutes ago")
            bool changed = events > 0 || redraw || drained || !achievementEvents.empty() || ui.NeedsFrames() || workersBusy
                || menuWorkersBusy || libraryGeneration != menuLibraryGeneration || (shown && shown->sequence != lastSequence)
                || presenter.TakeBackgroundDecoded() || std::chrono::steady_clock::now() - lastPresent >= std::chrono::seconds(10);
            menuWorkersBusy = workersBusy;
            menuLibraryGeneration = libraryGeneration;
            if (changed)
                menuFrames = 2;
            waitIdle = menuFrames == 0;
        }
        PresentVsync vsync = waitIdle ? PresentVsync() : waitForPresentVsync();
        Frame* frame = nullptr;
        if (session.Emu && vsync.On)
        {
            // Wait only while nothing due is queued and the emulating frame can still be due on this vsync.
            int64_t toleranceNs = vsync.PeriodNs / PRESENT_DUE_TOLERANCE_REFRESH_DENOMINATOR;
            int64_t deadlineNs = vsync.Ns + vsync.PeriodNs - 2 * renderTime.MeanNs;
            frame = AcquireFrame(*session.Emu, std::nullopt, vsync.Ns, toleranceNs);
            while (!gameIdle && !(frame && frame->sequence != acquiredSequence)
                && IsDueOn(emuThread.UpcomingFrameDueNs(), vsync.Ns, toleranceNs) && emuThread.WaitForFrame(deadlineNs))
                frame = AcquireFrame(*session.Emu, std::nullopt, vsync.Ns, toleranceNs);
        }
        else if (session.Emu && !waitIdle)
            frame = AcquireFrame(*session.Emu, std::chrono::steady_clock::now() + std::chrono::milliseconds(8));
        if (frame)
            acquiredSequence = frame->sequence;
        auto renderStart = std::chrono::steady_clock::now();
        bool newFrame = frame && frame->sequence != lastSequence;
        bool again = vsync.On && frame && !gameIdle;
        // Draw menus at about 60 fps when nothing else paces the loop.
        bool idleUi = uiActive && gameIdle && !opts.Unthrottled;
        bool skipVsync = idleUi && vsync.On && vsync.Ns - lastPresentVsyncNs < UI_FRAME_NS - vsync.PeriodNs / 2;
        if (!waitIdle && !minimized && !skipVsync && (newFrame || redraw || uiActive || again))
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
            if (menuFrames > 0)
                menuFrames--;
            if (gameIdle)
            {
                uiFrames++;
                if (opts.Frames && session.CurrentFrame + uiFrames >= opts.Frames)
                    running = false;
            }
        }
        else if (waitIdle)
        {
            // nothing to draw: wait for an event, or poll the rest again in 100 ms
            SDL_WaitEventTimeout(nullptr, 100);
            // the vsyncs passed meanwhile do not count as missed presents
            if (vsyncSource.IsRunning())
                presentVsyncCount = vsyncSource.Count();
        }
        else if (!session.Emu && !vsync.On)
            SDL_Delay(5);
        // after each pass of the loop (a UI frame when the menus are up), also while the game is held with nothing drawn
        scriptRunner.Tick();

        auto now = std::chrono::steady_clock::now();
        double secs = std::chrono::duration<double>(now - secondStart).count();
        if (secs >= 1.0)
        {
            std::lock_guard guard(titleStats.Lock);
            const std::vector<double>& work = titleStats.Second.WorkMs;
            double sum = 0;
            for (double ms : work)
                sum += ms;
            if (session.Emu)
            {
                char title[256];
                snprintf(title, sizeof(title), " - %s %dx - %.1f fps - %.2f ms%s", RendererName(titleStats.Renderer),
                    titleStats.Scale, work.size() / secs, work.empty() ? 0.0 : sum / work.size(), session.Paused || menuOverGame ? " (paused)" : "");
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
    if (session.Emu)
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
    bool reachedFrames = opts.Frames && session.CurrentFrame + uiFrames >= opts.Frames;
    if ((reachedFrames || scriptRunner.Ended()) && !opts.WindowShotPath.empty())
        windowShot(opts.WindowShotPath);
    if ((reachedFrames || scriptRunner.Ended()) && (!opts.DepthShotPath.empty() || !opts.DepthRawPath.empty()))
    {
        Frame* frame = session.Emu ? AcquireFrame(*session.Emu, std::nullopt) : nullptr;
        if (frame)
        {
            PrepareFrame(frame);
            DepthShot(*frame, opts.DepthShotPath, opts.DepthRawPath);
            ReleaseFrame(frame);
        }
        else
            fprintf(stderr, "--depth-shot: no frame\n");
    }

    session.Stats.Print(session.StatsLabel.c_str(), wall);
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
    if (!opts.ScreenshotPath.empty() && !session.StartFailed && session.Emu)
        screenshot(opts.ScreenshotPath);

    // The instance goes on the emulator thread with its context current; audio lets go of it first.
    audio.SetInstance(nullptr);
    input.StopRumble();
    emuThread.Stop();
    session.Emu = nullptr;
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
    return session.StartFailed || openFailed ? 1 : session.StateFailed ? 2 : 0;
}
