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
#include "GPU3D_Vulkan.h"
#include "OpenGLSupport.h"
#include "Platform.h"
#include "Savestate.h"

// the app's shared native code (app/src/main/cpp/SharedNative.cmake)
#include "FrontendContext.h"
#include "GbaCore.h"
#include "MelonInstance.h"
#include "gamestate/GameState.h"
#include "MonotonicClock.h"
#include "PlatformAndroid.h"
#include "renderer/FramePacing.h"
#include "renderer/FrameQueue.h"
#include "renderer/GpuFence.h"
#include "retroachievements/RetroAchievementsManager.h"

#include "achievements/Achievements.h"
#include "achievements/BadgeCache.h"
#include "Audio.h"
#include "cheats/CheatBindings.h"
#include "cheats/Cheats.h"
#include "cheats/SessionCheats.h"
#include "CommandLine.h"
#include "Controls.h"
#include "DebugDumps.h"
#include "DesktopEventMessenger.h"
#include "DisplayLoss.h"
#include "EmulatorThread.h"
#include "FileDialog.h"
#include "FileUtil.h"
#include "FirmwareProfile.h"
#include "Frontend.h"
#include "GameSession.h"
#include "Gamescope.h"
#include "GLProfile.h"
#include "HostBindings.h"
#include "ImageFile.h"
#include "Input.h"
#include "InputBindings.h"
#include "Library.h"
#include "MetadataSync.h"
#include "MicDevices.h"
#include "MicInput.h"
#include "MotionInput.h"
#include "Multiplayer.h"
#include "Secret.h"
#include "Presenter.h"
#include "layout/Layouts.h"
#include "render/Backgrounds.h"
#include "render/EffectBuildThread.h"
#include "RomFile.h"
#include "RunConfig.h"
#include "RunOptions.h"
#include "SaveBindings.h"
#include "SaveSlots.h"
#include "PosixCompat.h"
#include "ScreenWindows.h"
#include "Settings.h"
#include "SleepHold.h"
#include "SleepWatch.h"
#include "SystemBindings.h"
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
using Frontend::AcquireFrame;
using Frontend::PrepareFrame;
using Frontend::ReleaseFrame;
using Frontend::TitleStats;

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
#ifdef VKRENDERER_ENABLED
    case MelonDSAndroid::Renderer::Vulkan: return static_cast<VulkanRenderer&>(renderer).GetScaleFactor();
#endif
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
// Silence on top of the sound card's buffer before the computer may sleep: what the sound server still holds between us and the card.
constexpr int SOUND_SERVER_MS = 100;
// Once the display is gone: how long a game may take to finish its save, and the app to end whatever hangs.
constexpr int64_t MAX_LOST_DISPLAY_WAIT_MS = 5000;
constexpr std::chrono::seconds MAX_LOST_DISPLAY_EXIT(10);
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

// The UI thread's loop, step by step: one that takes long, with the picture standing still, is named in the log.
struct StepLog
{
    static constexpr int64_t SLOW_STEP_NS = 500000000;
    int64_t StartNs = monotonicNanos();

    void End(const char* step)
    {
        int64_t nowNs = monotonicNanos();
        if (nowNs - StartNs >= SLOW_STEP_NS)
            fprintf(stderr, "ui: %s took %.1f s\n", step, (double)(nowNs - StartNs) / 1e9);
        StartNs = nowNs;
    }
};

// Whether a frame due at [dueNs] (0: unpaced) is presented on the vsync at [vsyncNs].
bool IsDueOn(int64_t dueNs, int64_t vsyncNs, int64_t toleranceNs)
{
    // a frame due this much later than the vsync is presented anyway, as there
    constexpr int64_t MAX_PRESENT_HOLD_NS = 100000000;
    return dueNs == 0 || vsyncNs <= 0 || dueNs <= vsyncNs + toleranceNs || dueNs > vsyncNs + MAX_PRESENT_HOLD_NS;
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
    const bool steamDesktop = Frontend::IsSteamDesktopStart(SDL_getenv("SteamGameId"), Frontend::IsUnderGamescope());
#ifndef _WIN32
    // the Wayland app ID and the X11 window class are the menu entry's name (melonade-desktop.desktop), so the taskbar shows its icon
    // and name whatever the binary is called; SDL2 reads it from the environment (sdl2-compat makes it SDL3's SDL_APP_ID), one set outside wins
    SDL_setenv("SDL_VIDEO_X11_WMCLASS", "melonade-desktop", 0);
    // Steam Input seems to find the focused game through X11: with a Wayland window the pad stays on Steam's desktop layout, which types keys
    if (steamDesktop)
        SDL_SetHint(SDL_HINT_VIDEODRIVER, "x11,wayland"); // a driver set in the environment wins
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
        ~ProfileCleanup() { Remove(); }
        void Remove() { std::error_code ec; if (!Dir.empty()) fs::remove_all(Dir, ec); }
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
    // a scripted run has to repeat, and leaves none for the next one either
    bool isScripted = opts.Hidden || opts.Frames != 0 || opts.FixedTime;
    bool isNewProfile = !temporaryProfile && !isScripted && Frontend::IsNewProfile(profileDir);
    settings.Load(profileDir);
    Frontend::GiveNewProfileMacAddress(settings, isNewProfile);
#ifndef _WIN32
    // Linux keeps a profile's saved secrets in the keyring, outside its folder: a temporary profile's go with it, as on Windows
    struct TemporarySecrets
    {
        const fs::path& Dir;
        Frontend::Settings& Stored;
        bool Temporary;
        ~TemporarySecrets() { Forget(); }
        void Forget()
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

    // Steam draws its overlay over a desktop context only, but takes the pad for it over an ES one too
    bool desktopGL = Frontend::WantsDesktopGL(steamDesktop, SDL_GetCurrentVideoDriver(), opts.DesktopGL) && Frontend::CanUseDesktopGL();
    Frontend::SetGLAttributes(desktopGL);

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
    Frontend::GLContexts contexts;
    bool hasContexts = window && Frontend::MakeGLContexts(window, contexts);
    if (!hasContexts && desktopGL)
    {
        printf("GL: can't make the desktop OpenGL contexts (%s), back to OpenGL ES\n", SDL_GetError());
        desktopGL = false;
        Frontend::SetGLAttributes(false);
        // the window's pixel format can be the desktop context's, so it's made again too
        if (window)
            SDL_DestroyWindow(window);
        window = windows.CreateMain(settings, windowOptions);
        hasContexts = window && Frontend::MakeGLContexts(window, contexts);
    }
    if (!hasContexts)
    {
        fprintf(stderr, window ? "can't make the GLES 3.2 contexts: %s\n" : "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext uiContext = contexts.Ui, emuContext = contexts.Emu;
    SDL_Window* emuWindow = contexts.EmuWindow;
    int missing = PcGl_Load([](const char* name) { return SDL_GL_GetProcAddress(name); });
    printf("GL: %s | %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER), glGetString(GL_SHADING_LANGUAGE_VERSION));
    if (missing)
        printf("GL: %d GLES 3.2 functions missing\n", missing);
    // the swap interval, the main window's fullscreen and the second window
    windows.Start(uiContext);

    Frontend::EffectBuildThread effectBuilds(contexts.EffectBuildWindow, contexts.EffectBuild);
    Frontend::Presenter presenter(effectBuilds);
    if (!presenter.Init(desktopGL))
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
        Frontend::MakeFolders(Frontend::PathFromUtf8(cacheDir), ec);
    if (ec)
    {
        fprintf(stderr, "compute cache: can't make %s (%s)\n", cacheDir.c_str(), ec.message().c_str());
        cacheDir.clear();
    }
    if (cacheDir.empty())
        printf("compute cache: none on disk this run, the Compute programs are built at each start\n");
    OpenGL::SetShaderCachePath(cacheDir.empty() ? std::string() : cacheDir + "/compute_programs.bin");
#ifdef VKRENDERER_ENABLED
    VulkanRenderer::SetPipelineCachePath(cacheDir.empty() ? std::string() : cacheDir + "/vulkan_pipelines.bin");
#endif

    // What the shared code needs from this frontend (FrontendContext.h), before an instance is made
    auto messenger = std::make_shared<Frontend::DesktopEventMessenger>();
    MelonDSAndroid::frontendContext.internalFilesDir = Frontend::PathToUtf8(profileDir);
    MelonDSAndroid::frontendContext.eventMessenger = messenger;
    MelonDSAndroid::RetroAchievements::RetroAchievementsManager::EventMessenger = messenger;
    // OutputCapDeband is set before each frame from the presenter's report, or by --set.
    std::atomic_bool forcedOutputDeband = SetValue(opts.Sets, "OutputCapDeband", 0) != 0;
    MelonDSAndroid::setOutputDeband(forcedOutputDeband || presenter.DebandsOutput());

    // the game library (library.db in the profile), its scan on a worker thread once the library is first shown
    Frontend::Library library;
    library.PostToUi = [&](std::function<void()> task) { messenger->Post(std::move(task)); };
    library.SetFolders(settings.GetStringList("rom_search_dirs"), settings.IsOverridden("rom_search_dirs"));
    // the cheats (cheats.db in the profile)
    Frontend::Cheats cheats;
    cheats.PostToUi = library.PostToUi;
    cheats.Open(profileDir);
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
        if (!opts.GbaThumbnailsBaseUrl.empty())
            config.GbaThumbnailsBase = base(opts.GbaThumbnailsBaseUrl);
        if (!opts.GbaDatUrl.empty())
            config.GbaDatUrl = opts.GbaDatUrl;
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
        metadata.Open(library, config, key, Frontend::CoversAnswer(settings).value_or(false));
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

    // the microphone; a hidden run never opens a real one
    std::unique_ptr<Frontend::MicDevice> micDevice;
    if (!opts.MicWav.empty())
        micDevice = Frontend::MakeWavMic(opts.MicWav);
    else if (!opts.Hidden)
        micDevice = Frontend::MakeSystemMic();
    if (!opts.MicWav.empty() && !micDevice)
        return 1;
    Frontend::MicInput mic(std::move(micDevice));
    messenger->Mic = &mic;

    // the controllers there now (a hidden run opens only its virtual one: Input::OpenController); the rest come as they're plugged in
    Frontend::Input::LogDriverHints();
    for (int i = 0; i < SDL_NumJoysticks(); i++)
    {
        std::string name;
        input.DescribeJoystick(i, name);
        input.OpenController(i);
    }

    // the Motion Pak's sensors; a hidden run has only --ui-script's
    Frontend::MotionInput motion(input, opts.Hidden ? nullptr : std::make_unique<Frontend::BuiltInMotion>());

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
        hooks.PostToEmulator = [&](std::function<void()> task) { emuThread.Post([task](MelonDSAndroid::EmulatorCore&) { task(); }); };
        hooks.SaveToken = [&](const std::string& userName, const std::string& token)
        {
            std::string protectedToken = Frontend::ProtectSecret(profileDir, "desktop_ra_token", token);
            settings.SetStored("ra_username", picojson::value(userName));
            if (protectedToken.empty())
                fprintf(stderr, "ra: the login couldn't be stored safely; it's kept for this run only\n");
            else
                settings.SetStored("desktop_ra_token", picojson::value(protectedToken));
            settings.Save();
            printf("settings: ra_username and desktop_ra_token stored\n");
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
    // on the emulator thread, which only runs while Emu is set
    messenger->OnLuaStateLoadedNow = [&] { session.BackUpAfterStateLoad(*session.Emu); };
    luaSession.Hooks.OnWideCameraChanged = [&](const Frontend::WideCameraRequest& request) { session.Camera.SetScriptRequest(request); };
    // Test runs end the app when the core stops; otherwise the main loop ends the game.
    Platform::StopReason stopReason = Platform::StopReason::Unknown;
    messenger->OnStop = [&](Platform::StopReason reason)
    {
        session.StopRequested = true;
        stopReason = reason;
        if (opts.Hidden || opts.Frames != 0)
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
    // emulator thread: what the run's options ask of a DS game before its first frame
    auto setUpDs = [&](MelonDSAndroid::MelonInstance& instance)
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
        if (opts.WideLook)
            instance.setLookBand(*opts.WideLook);
        instance.setDebugViewShift(opts.WideShiftX, opts.WideShiftY);
        instance.setFrontendHiddenTextures(opts.HiddenTextures);
        instance.setFrontendLightTextures(opts.LightTextures);
        instance.setFrontendUiTextures(opts.UiTextures);
        instance.setFrontendFocusTextures(opts.FocusTextures);
    };
    callbacks.OnStart = [&](MelonDSAndroid::EmulatorCore& instance)
    {
        if (session.Ds)
            setUpDs(*session.Ds);
        // the savestates' achievement progress is rc_client's (a --state loads before the set has come, so its progress is dropped)
        if (achievements.IsEnabled())
            instance.setAchievementsProgressHandler(&achievements);
        if (session.CommandLineGame && !opts.StatePath.empty() && session.BootHardcore)
            fprintf(stderr, "ra: --state ignored in hardcore mode\n");
        else if (session.CommandLineGame && !opts.StatePath.empty() && !session.LoadState(instance, opts.StatePath))
        {
            session.StartFailed = true;
            return false;
        }
        if (session.Ds && session.CommandLineGame && opts.Lan.IsOn() &&
            !Frontend::StartLan(*session.Ds->getLanSession(), opts.Lan, Frontend::ReadFirmwareProfile(settings).Nickname))
        {
            session.StartFailed = true;
            return false;
        }
        return true;
    };
    Frontend::LanLog lanLog;
    bool lastWideField = false;
    std::vector<s16> audioBuf(2 * 1024);
    callbacks.BeforeFrame = [&](MelonDSAndroid::EmulatorCore& instance, u32 frame)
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
        if (session.Ds && session.CommandLineGame && !opts.Touches.empty())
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
                session.Ds->touchScreen((u16)tx, (u16)ty);
                held = true;
                break;
            }
            if (!held && session.ScriptTouching)
                session.Ds->releaseScreen();
            session.ScriptTouching = held;
        }

        for (const Options::At& at : opts.Ats)
        {
            if (!session.CommandLineGame || at.Frame != frame)
                continue;
            if (at.Action == "reset")
            {
                instance.reset();
                if (session.Ds)
                    SetDateTime(opts, *session.Ds->getNds());
            }
            else if (at.Action == "state")
            {
                if (opts.StatePath.empty())
                    fprintf(stderr, "--at %u:state: no state to load\n", at.Frame);
                else if (session.HardcoreNow())
                    fprintf(stderr, "ra: --at %u:state ignored in hardcore mode\n", at.Frame);
                else if (instance.isPlayingWithOthers())
                    fprintf(stderr, "multiplayer: --at %u:state ignored during multiplayer or online play\n", at.Frame);
                else if (!session.LoadState(instance, opts.StatePath))
                {
                    fprintf(stderr, "--at %u:state: the state didn't load, stopping\n", at.Frame);
                    session.StateFailed = true;
                    return false;
                }
            }
            else if (at.Action.rfind("save=", 0) == 0)
                session.SaveState(instance, Frontend::PathFromUtf8(at.Action.substr(5)));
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
            else if (!session.Ds)
                fprintf(stderr, "--at %u:%s: only for a DS game\n", at.Frame, at.Action.c_str());
            else if (at.Action.rfind("scale=", 0) == 0)
            {
                session.Scale = std::clamp(atoi(at.Action.c_str() + 6), 1, 16);
                session.UpdateConfiguration(*session.Ds);
            }
            else if (at.Action == "renderer=soft" || at.Action == "renderer=gl" || at.Action == "renderer=compute" || at.Action == "renderer=vulkan")
            {
                session.Renderer = at.Action == "renderer=gl" ? RendererType::OpenGL
                         : at.Action == "renderer=compute" ? RendererType::Compute
                         : at.Action == "renderer=vulkan" ? RendererType::Vulkan : RendererType::Software;
                session.UpdateConfiguration(*session.Ds);
            }
            else if (!ApplySet(session.Ds->getNds()->GPU, at.Action))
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
    // emulator thread, after a DS game's frame: the renderer line and stats, and what the debug options print
    auto reportDsFrame = [&](MelonDSAndroid::MelonInstance& instance, u32 frame)
    {
        NDS& nds = *instance.getNds();
        RendererType current = DesktopRenderer(instance.getCurrentRenderer());
        if (session.PrintRenderer)
        {
            printf("renderer: %s, scale %d, width %d, margin %d\n", RendererName(current), ActiveScale(instance), opts.WideWidth, opts.WideMargin);
            session.PrintRenderer = false;
        }
        session.StatsLabel = RendererName(current);
        {
            std::lock_guard guard(titleStats.Lock);
            titleStats.Renderer = current;
            titleStats.Scale = ActiveScale(instance);
        }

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
    };
    // emulator thread: the game's memory as the achievements read it, fetched each time as mGBA moves the save memory
    auto achievementsMemory = [&]() -> Frontend::ConsoleMemoryView
    {
        if (session.Ds)
            return AchievementsMemory(*session.Ds->getNds());
        return session.Gba->refreshMemoryView();
    };
    callbacks.AfterFrame = [&](MelonDSAndroid::EmulatorCore& instance, u32 frame, u32 lines, double workMs)
    {
        session.Stats.Add(workMs);
        {
            std::lock_guard guard(titleStats.Lock);
            titleStats.Second.Add(workMs);
        }
        session.CurrentFrame = frame + 1;
        if (session.Ds)
            reportDsFrame(*session.Ds, frame);
        if (session.Ds && session.CommandLineGame && opts.Lan.IsOn())
            lanLog.AfterFrame(*session.Ds->getLanSession());

        // the audio callback reads the core's audio itself; without sound it's dropped, so the ring doesn't sit full
        if (audio.IsOpen())
            audio.AfterFrame(instance);
        else
            while (instance.readAudioOutput(audioBuf.data(), (int)audioBuf.size() / 2) > 0) {}

        // the achievements' frame, on the memory this frame left
        achievements.DoFrame(achievementsMemory(), frame);
    };
    // rc_client's timers (an unlock's retry, the pings) while the game is paused; without RetroAchievements the parked thread just waits
    if (achievements.IsEnabled())
        callbacks.OnIdle = [&](MelonDSAndroid::EmulatorCore&) { achievements.Idle(achievementsMemory()); };
    callbacks.OnStop = [&](MelonDSAndroid::EmulatorCore& instance)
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
        if (r.W <= 0 || !session.Ds)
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
        session.Ds->touchScreen((u16)std::clamp(tx, 0, 255), (u16)std::clamp(ty, 0, 191));
    };

    // Menus draw over the game only when a screen, toast, keyboard or RA popup is up.
    // before the menus, whose page uses it until it closes
    Frontend::Multiplayer multiplayer;
    Ui::App ui;
    Ui::Host host;
    host.Play = &multiplayer;
    callbacks.OnLongSave = [&] { messenger->Post([&] { ui.Toast("The game is finishing its save"); }); };
    bool uiBuilt = false;
    windows.MainOverlay = [&]
    {
        ui.Performance.Render(Ui::LaunchDisplay::Main);
        if (uiBuilt)
            ui.Render();
    };
    windows.SecondOverlay = [&](int w, int h)
    {
        ui.Performance.Render(Ui::LaunchDisplay::Second);
        ui.RenderSecondLaunch(w, h);
    };
    ui.Performance.SetGame(&emuThread);
    auto shownScreen = [&](const Frontend::Rect& rect, SDL_Window* shownIn) -> std::optional<Ui::ShownScreen>
    {
        if (rect.W <= 0 || rect.H <= 0 || !shownIn)
            return std::nullopt;
        Ui::ShownScreen shown;
        shown.Display = shownIn == window ? Ui::LaunchDisplay::Main : Ui::LaunchDisplay::Second;
        SDL_GL_GetDrawableSize(shownIn, &shown.Window.Right, &shown.Window.Bottom);
        shown.Screen = {(int)std::lround(rect.X), (int)std::lround(rect.Y), (int)std::lround(rect.X + rect.W), (int)std::lround(rect.Y + rect.H)};
        return shown;
    };
    // where the game shows its screens, the top one's first: what the launch card opens toward; none before there's a game
    auto launchAreas = [&]
    {
        std::vector<Ui::LaunchArea> areas;
        auto add = [&](const Frontend::Rect& rect, SDL_Window* shownIn)
        {
            if (rect.W <= 0 || rect.H <= 0)
                return;
            Ui::LaunchRect pixels {(int)std::lround(rect.X), (int)std::lround(rect.Y), (int)std::lround(rect.X + rect.W), (int)std::lround(rect.Y + rect.H)};
            areas.push_back({shownIn == window ? Ui::LaunchDisplay::Main : Ui::LaunchDisplay::Second, pixels});
        };
        if (session.Emu)
        {
            add(windows.TopRect(), windows.TopWindow());
            add(windows.BottomRect(), windows.BottomWindow());
        }
        return areas;
    };
    // the touch cursor over the bottom screen, in whichever window shows it (not under a menu)
    windows.BottomOverlay = [&](Frontend::Presenter& p, const Frontend::Rect& r, int w, int h)
    {
        Frontend::Input::Cursor cursor = input.GetCursor();
        if (!session.Ds || ui.IsOpen() || !cursor.Visible)
            return;
        float px = r.X + (cursor.X + 0.5f) / 256 * r.W, py = r.Y + (cursor.Y + 0.5f) / 192 * r.H;
        p.DrawCursor(px, py, std::max(6.f, r.W / 256 * 6), cursor.Pressed, w, h);
    };
    session.UpdateFastForward = [&]
    {
        bool on = session.Emu && !ui.IsOpen() && (ffHold || session.FfToggle) && !session.IsPlayingWithOthers();
        emuThread.SetFastForwardSpeed(opts.FastForwardSpeed);
        emuThread.SetFastForward(on);
        audio.SetFastForward(on, opts.FastForwardSpeed);
    };
    // Each pass: the multiplayer session, and fast forward, which stops as others start to play along
    bool wasWithOthers = false;
    auto updateMultiplayer = [&]
    {
        if (std::string notice = multiplayer.Update(session.Ds ? session.Ds->getLanSession() : nullptr); !notice.empty())
            ui.Toast(notice);
        bool isWithOthers = session.IsPlayingWithOthers();
        if (isWithOthers == wasWithOthers)
            return;
        wasWithOthers = isWithOthers;
        if (isWithOthers && emuThread.IsFastForward())
            ui.Toast(Ui::NOT_WITH_OTHERS);
        if (isWithOthers)
            session.FfToggle = false;
        session.UpdateFastForward();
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
    luaSession.Hooks.LayoutExists = [&](const std::string& id) { return session.Ds && layouts.Find(id); };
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
        else if (setting == Frontend::LuaUiSetting::FastForward && value && session.IsPlayingWithOthers())
            ui.Toast(Ui::NOT_WITH_OTHERS);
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
    // MelonInstance logs why; in a hidden run that line is all there is
    messenger->OnVulkanFailed = [&](bool isOpenGlUsed)
    {
        ui.Toast(isOpenGlUsed ? "Vulkan failed, so this game uses OpenGL" : "Vulkan and OpenGL failed, so this game uses Software");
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
    session.OnAchievementSessionEnd = [&] { ui.EndAchievementSession(); };
    // the key in use: the command line's (for the run), the saved one, or none
    std::string raKeySource = !opts.RaWebApiKey.empty() ? "command line" : metadata.HasApiKey() ? "saved" : "";
    // Set while a menu game unpacks, so no other game starts meanwhile.
    bool menuBooting = false;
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
        if (session.Ds)
            session.PostDs([&, config](MelonDSAndroid::MelonInstance& instance)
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
    Frontend::BindHost(host, ui, session, opts, settings, library, metadata, luaSession, achievements, badges, layouts, backgrounds, windows,
        presenter, audio, emuThread, messenger, profileDir, window, running, redraw, titleStats, raKeySource, menuBooting,
        applyFramePacing, audioConfig, applyRendererConfig);
    // the BIOS, the console and what the core takes from the settings
    Frontend::BindSystem(host, ui, session, emuThread, *messenger, opts, settings);
    // the controllers and the microphone
    Frontend::BindInput(host, input, mic, settings);
    // the save backups
    Frontend::BindSaves(host, session, *messenger);
    // the cheats
    Frontend::SessionCheats sessionCheats(cheats, settings, session);
    Frontend::BindCheats(host, ui, cheats, sessionCheats, session);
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
    // The way out with a worker stuck on an offline ROM folder: it may still use this function's objects, so none of them are destroyed.
    auto exitLeavingWorker = [&](int exitCode)
    {
        for (auto* file : {&cameraDump, &textureList, &cameraShown})
            file->reset();
#ifndef _WIN32
        temporarySecrets.Forget();
#endif
        profileCleanup.Remove();
        fflush(stdout);
        std::_Exit(exitCode);
    };
    auto failStart = [&]
    {
        bool syncEnded = metadata.Close();
        if (!library.Close() || !syncEnded)
            exitLeavingWorker(1);
        return 1;
    };
    host.HasLaunchCard = (!testRun && !opts.Unthrottled) || SDL_getenv("MELONADE_TEST_LAUNCH_CARD");
    if (!ui.Init(window, uiContext, host, opts.Hidden))
    {
        fprintf(stderr, "can't set up the menus (ImGui)\n");
        return failStart();
    }

    // the command line's ROM, unless --open asks for the library
    bool openLibrary = opts.OpenScreen == "start" || opts.OpenScreen == "library" || opts.OpenScreen == "library/details"
        || opts.OpenScreen == "library/settings" || opts.OpenScreen == "library/settings/mods";
    if (!opts.RomPath.empty() && !openLibrary)
    {
        if (!session.Boot(opts.RomPath, true))
            return failStart();
        // the card for a game another program starts too, as the app has
        ui.StartLaunch(opts.RomPath);
        ui.LaunchBooted(true);
        // its GBA slot stayed empty
        if (!session.BootError.empty())
            ui.Toast(session.BootError);
    }
    else
        ui.ShowStart(opts.OpenScreen == "library/details" ? Ui::LibraryOpen::Details
                     : opts.OpenScreen == "library/settings" ? Ui::LibraryOpen::Settings
                     : opts.OpenScreen == "library/settings/mods" ? Ui::LibraryOpen::SettingsMods : Ui::LibraryOpen::None);
    // a visible start in a folder that can't be written to says so, once
    bool warnsReadOnly = !isScripted && opts.UiScriptPath.empty() && !Frontend::CanWriteIn(profileDir);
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
            // the camera's window as last presented, without moving it on (a frame drawn at another size or place draws without it)
            Frontend::FrameView view = Frontend::FrameView::Of(*frame);
            const std::optional<Frontend::WideWindow>& last = session.LastWideWindow;
            if (last && last->Margin() == view.UnguardedMargin() && last->FrameOffsetX == view.ViewOffsetX && last->FrameOffsetY == view.ViewOffsetY)
                view.Window = last;
            windows.WindowShot(presenter, view, path);
            ReleaseFrame(frame);
        }
        else
            windows.WindowShot(presenter, Frontend::FrameView(), path);
        presenter.SetRendererConfig(config);
    };

    StepLog steps;
    // draws [frame] (null: no game, black) into the windows, with the menus over the main one, and shows them
    auto present = [&](Frame* frame)
    {
        if (frame)
        {
            PrepareFrame(frame);
            Frontend::FrameView view = Frontend::FrameView::Of(*frame);
            // the WideMelon camera moves once per presented frame, here, so every window shows the same window (FrameRenderCoordinator)
            session.Camera.SetScreensSwapped(windows.IsBottomScreenWide());
            session.FollowWindowShape();
            view.Window = session.Camera.OnFrame(monotonicNanos(), view.TopWidth, view.TopMargin, view.TopWingLines, view.TopGuard,
                view.ViewOffsetX, view.ViewOffsetY);
            session.LastWideWindow = view.Window;
            if (cameraShown && view.Sequence != cameraShownSequence)
            {
                // the top screen's render size and the guard band in it too (left, right, top, bottom), following the sun's requests
                fprintf(cameraShown.get(), "{\"seq\":%llu,\"top\":[%d,%d,%d,%d,%d,%d],", (unsigned long long) view.Sequence, view.TopWidth,
                    view.TopMargin, view.TopGuard.left, view.TopGuard.right, view.TopGuard.top, view.TopGuard.bottom);
                PrintDepthCamera(cameraShown.get(), view.DepthTexture != 0, view.DepthCameraValid, view.DepthProjection, view.DepthViewport);
                // the camera's window of the shown frame: show width, frame width, x, width, frame height, y, height, the frame's x and y off center, and its wing lines
                if (view.Window)
                {
                    const Frontend::WideWindow& w = *view.Window;
                    fprintf(cameraShown.get(), ",\"wide\":[%d,%d,%.3f,%.3f,%d,%.3f,%.3f,%d,%d],\"wings\":%d", w.ShowWidth, w.FrameWidth, w.X, w.Width,
                        w.FrameHeight, w.Y, w.Height, w.FrameOffsetX, w.FrameOffsetY, view.TopWingLines);
                }
                fprintf(cameraShown.get(), "}\n");
                cameraShownSequence = view.Sequence;
            }
            auto presentStart = std::chrono::steady_clock::now();
            windows.Present(presenter, view, [&] { ReleaseFrame(frame); steps.End("drawing"); });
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
            windows.Present(presenter, Frontend::FrameView(), [&] { steps.End("drawing"); });
        steps.End("showing the picture (the window's swap)");
        // the main window's swap has returned: the vsync when no DRM output was found (Linux)
        vsyncSource.OnSwap(monotonicNanos());
        sendPresentation();
        presented++;
        session.RefreshTouchRect();
    };

    // the game goes on after a pause of any length
    auto resumeGame = [&]
    {
        session.PostDs(SyncClock);
        emuThread.Resume();
    };

    u64 lastSequence = 0;
    hotkey = [&](SDL_Keycode key, Uint16 mod, Uint32 windowId)
    {
        // the player's own binding takes a fixed key's place
        if (input.TakesKey(key, mod))
            return;
        // Alt+F4 closes the window, and must not raise the resolution on the way
        if (mod & KMOD_ALT)
            return;
        switch (key)
        {
        case SDLK_p:
            if (!session.Emu || ui.IsOpen())
                break;
            session.Paused = !session.Paused;
            session.Paused ? emuThread.Pause() : resumeGame();
            audio.SetRunning(!session.Paused);
            // the camera's sticks, keys and drag, whose releases may come while it's paused
            session.Camera.ReleaseHeldInput();
            session.CameraDragging = false;
            break;
        case SDLK_r:
            if ((mod & KMOD_CTRL) && session.Emu)
            {
                emuThread.PostAfterSave([&, ds = session.Ds](MelonDSAndroid::EmulatorCore& instance)
                {
                    instance.reset();
                    if (ds)
                        SetDateTime(opts, *ds->getNds());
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
            session.PostDs([&, requested](MelonDSAndroid::MelonInstance& instance)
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
            if (!session.Ds)
            {
                int value = std::clamp(settings.GetInt("video_internal_resolution", 4) + step, 1, 16);
                settings.Set("video_internal_resolution", picojson::value(std::to_string(value)));
                break;
            }
            session.PostDs([&, step](MelonDSAndroid::MelonInstance& instance)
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
        if (session.IsFirmware && !ui.IsOpen() && (action == Action::QuickSave || action == Action::QuickLoad || action == Action::Rewind))
        {
            ui.Toast("Save states are not supported while running the firmware");
            return;
        }
        if (host.IsGba())
        {
            // what a second screen, a lid or a microphone is needed for
            if (action == Action::SwapScreens || action == Action::DetachScreens
                || action == Action::ToggleLid || action == Action::ToggleMicrophone)
                return;
        }
        switch (action)
        {
        case Action::Pause:
            if (session.Emu && !ui.IsOpen())
                ui.OpenPause();
            break;
        case Action::FastForwardHold:
            ffHold = down;
            session.UpdateFastForward();
            if (down && !ui.IsOpen() && session.IsPlayingWithOthers())
                ui.Toast(Ui::NOT_WITH_OTHERS);
            break;
        case Action::FastForward:
            if (!session.Emu || ui.IsOpen())
                break;
            if (session.IsPlayingWithOthers())
            {
                ui.Toast(Ui::NOT_WITH_OTHERS);
                break;
            }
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
            if (!save && session.IsPlayingWithOthers())
            {
                ui.Toast(Ui::NOT_WITH_OTHERS);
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
            Frontend::MakeFolders(Frontend::PathFromUtf8(screenshotDir), ec);
            char name[64];
            snprintf(name, sizeof(name), "/frame%06u.bmp", session.CurrentFrame.load());
            screenshot(screenshotDir + name);
            break;
        }
        case Action::Rewind:
            if (!session.Emu || ui.IsOpen() || quickBusy)
                break;
            if (!settings.GetBool("enable_rewind", false))
                ui.Toast("Rewind is not enabled");
            else if (host.HardcoreSession())
                ui.Toast("Rewind is off in hardcore mode");
            else if (session.IsPlayingWithOthers())
                ui.Toast(Ui::NOT_WITH_OTHERS);
            else
                ui.Push(Ui::MakeRewindScreen());
            break;
        case Action::WideCameraZoom:
            // the next zoom step, applied by the camera's next frame (none while it's off)
            if (session.Emu && !ui.IsOpen())
                session.Camera.OnZoomPress();
            break;
        case Action::ToggleLid:
            if (!ui.IsOpen())
                session.PostDs([&](MelonDSAndroid::MelonInstance& instance)
                {
                    // from the console's own state, which a reset or a state load changes
                    constexpr u32 LID_KEY = 16 + 7;
                    bool isClosed = !instance.getNds()->IsLidClosed();
                    isClosed ? instance.pressKey(LID_KEY) : instance.releaseKey(LID_KEY);
                    printf("lid: %s\n", isClosed ? "closed" : "open");
                    messenger->Post([&ui, isClosed] { ui.Toast(isClosed ? "Lid closed" : "Lid open"); });
                });
            break;
        case Action::ToggleMicrophone:
            if (!session.Emu || ui.IsOpen())
                break;
            if (mic.GetSource() == Frontend::MicInput::NONE)
                ui.Toast("The microphone source is None");
            else
            {
                mic.SetEnabled(!mic.IsEnabled());
                ui.Toast(mic.IsEnabled() ? "Microphone on" : "Microphone off");
            }
            break;
        case Action::Reset:
            // as the pause menu's Reset, which doesn't ask
            if (session.Emu && !ui.IsOpen())
            {
                host.Reset();
                ui.Toast("Reset");
            }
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
    // one SDL event: the input setup's capture takes it first, then the menus, and what they leave goes to the game and the windows
    auto handleEvent = [&](const SDL_Event& ev)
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
            return;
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
                if (session.Ds)
                    session.Ds->releaseScreen();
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
        case SDL_AUDIODEVICEADDED:
            if (ev.adevice.iscapture)
                mic.OnDeviceAdded();
            break;
        case SDL_AUDIODEVICEREMOVED:
            if (ev.adevice.iscapture)
                mic.OnDeviceRemoved();
            break;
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
    };
    auto updateInput = [&]
    {
        // the right stick is the camera's while that is on, which one that only looks around is with some frames
        input.RightStickMovesCursor = !session.RightStickCamera || !session.Camera.IsEnabled();
        // combos held long enough, the touch cursor's move; then the DS buttons for the next frame (none under a menu)
        input.Tick();
        session.KeyMask = session.Emu && !ui.IsOpen() ? input.GameMask() : 0;
        if (session.Emu && !ui.IsOpen())
        {
            // for the Lua scripts
            std::array<float, 4> sticks = input.RawSticks();
            session.Emu->getLuaEngine().updateSticks(sticks[0], sticks[1], sticks[2], sticks[3]);
        }
        if (auto sample = motion.Update(session.Ds && session.HasMotionPak && !ui.IsOpen() && !emuThread.IsPaused()))
        {
            const auto& [ax, ay, az] = sample->Acceleration;
            const auto& [rx, ry, rz] = sample->Rotation;
            session.Ds->updateMotionData(ax, ay, az, rx, ry, rz);
        }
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
            if (session.Ds && !ui.IsOpen() && cursor.Pressed)
            {
                if (!session.PadTouching)
                    printf("touch cursor: tap at DS %d,%d\n", (int)cursor.X, (int)cursor.Y);
                session.Ds->touchScreen((u16)cursor.X, (u16)cursor.Y);
                session.PadTouching = true;
            }
            else if (session.PadTouching)
            {
                session.PadTouching = false;
                if (session.Ds && !session.Touching)
                    session.Ds->releaseScreen();
            }
            if (cursor.Visible != lastCursor.Visible || cursor.Pressed != lastCursor.Pressed
                || (cursor.Visible && (cursor.X != lastCursor.X || cursor.Y != lastCursor.Y)))
                redraw = true;
            lastCursor = cursor;
        }
    };
    // the game around the computer's sleep
    Frontend::SleepHold sleepHold;
    // [events] and [drained]: this pass took SDL events and messenger tasks, which wake idle menus
    auto presentPass = [&](int events, bool drained)
    {
        // a starting game's card, whose last picture is drawn over once it's gone
        if (ui.HasLaunch() && !ui.UpdateLaunch(launchAreas(), false))
            redraw = true;
        // an effect that a draw left out shows once its programs are built, also while paused
        if (presenter.IsEffectPending(windows.SurfaceCount()))
            redraw = true;
        // menus and a pause hide the performance overlay, and it reads nothing meanwhile
        bool isOverlayNew = ui.Performance.IsOn()
            && ui.Performance.Update(session.Emu && session.PresentedThisGame > 0 && !ui.IsOpen() && !session.Paused,
                shownScreen(windows.TopRect(), windows.TopWindow()), shownScreen(windows.BottomRect(), windows.BottomWindow()));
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
        steps.End("waiting for a vsync and the game's frame");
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
            uiBuilt = uiActive || ui.HasIndicators() || ui.HasLaunch() || isOverlayNew;
            if (uiBuilt)
                ui.BuildFrame();
            present(frame);
            // after it, as only the drawn frame says where the screens and the camera's window are
            if (frame && session.PresentedThisGame == 1 && ui.HasLaunch())
                ui.UpdateLaunch(launchAreas(), true);
            lastPresent = std::chrono::steady_clock::now();
            sleepHold.OnPresent(std::chrono::duration_cast<std::chrono::milliseconds>(lastPresent - renderStart).count());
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
            steps.End("waiting for an SDL event");
            // the vsyncs passed meanwhile do not count as missed presents
            if (vsyncSource.IsRunning())
                presentVsyncCount = vsyncSource.Count();
        }
        else if (!session.Emu && !vsync.On)
            SDL_Delay(5);
    };
    // a toast for each shader build that takes over a second, as the game stands still until it's done
    bool isShaderBuildShown = false;
    auto showShaderBuild = [&]
    {
        bool isBuilding = Platform::GetShownShaderBuild() != 0;
        if (isBuilding && !isShaderBuildShown)
            ui.Toast("Building shaders (first launch only)");
        isShaderBuildShown = isBuilding;
    };
    // a toast once a save can't be written, and once it's written after all
    bool isSaveFailureShown = false;
    auto showSaveFailure = [&]
    {
        bool hasFailed = !session.FailedSavePath().empty();
        if (session.Emu && hasFailed != isSaveFailureShown)
            ui.Toast(hasFailed ? "The game's save can't be written, trying again" : "The game's save is written now");
        isSaveFailureShown = hasFailed;
    };
    // the same for what a game changes in the firmware, also when its end writes it
    auto shownFirmwareResult = Frontend::FirmwareStore::Result::Fine;
    auto showFirmwareFailure = [&]
    {
        using Result = Frontend::FirmwareStore::Result;
        Result result = session.FirmwareResult();
        if (result == Result::Failed && shownFirmwareResult != Result::Failed)
            ui.Toast("The firmware's settings can't be written, the changes hold for this game only");
        else if (result == Result::Recovered && shownFirmwareResult == Result::Failed)
            ui.Toast("The firmware's settings are written now");
        shownFirmwareResult = result;
    };
    // UI thread, after the core stopped the game: back to the library, with the app's toast for the reason; the command line's game ends the app
    auto endStoppedGame = [&]
    {
        // (another game may have started since this was posted)
        if (!session.Emu || !session.StopRequested)
            return;
        printf("the core stopped the game (reason %d)\n", (int)stopReason);
        if (session.CommandLineGame)
        {
            running = false;
            return;
        }
        session.Stop();
        if (ui.TopId() != "library")
            ui.ShowStart();
        if (stopReason == Platform::StopReason::GBAModeNotSupported)
            ui.Toast("GBA mode is not supported");
        else if (stopReason == Platform::StopReason::BadExceptionRegion)
            ui.Toast("An error was encountered during the ROM's execution");
    };
    // the title's renderer, speed and work time, once a second, and --audio-log's line
    auto updateTitle = [&]
    {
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
                std::string renderer = session.Ds ? std::string(RendererName(titleStats.Renderer)) + " " + std::to_string(titleStats.Scale) + "x"
                                                  : Frontend::GBA_CORE_NAME;
                char title[256];
                snprintf(title, sizeof(title), " - %s - %.1f fps - %.2f ms%s", renderer.c_str(), work.size() / secs, work.empty() ? 0.0 : sum / work.size(), session.Paused || menuOverGame ? " (paused)" : "");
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
    };
    // The computer going to sleep: its sound card plays its last buffer over and over until it's off, so that's filled with silence first.
    std::atomic_bool isGameHeld = false; // nothing more to do before the sleep but play silence
    int silenceMs = 0;                   // the watch's thread
    auto nowMs = [] { return monotonicNanos() / 1000000; };
    auto takeSleepStep = [&](Frontend::SleepHold::Step step)
    {
        using Step = Frontend::SleepHold::Step;
        if (step == Step::Mute || step == Step::Hold)
            audio.SetRunning(false);
        if (step == Step::Mute && session.Emu)
            emuThread.Post([](MelonDSAndroid::EmulatorCore& instance) { instance.hurrySaves(); });
        if (step == Step::Hold && !session.Emu)
            isGameHeld = true;
        else if (step == Step::Hold)
        {
            emuThread.Pause(false);
            // after the frame that runs now, whose save writes are held back too
            emuThread.Post([&](MelonDSAndroid::EmulatorCore& instance)
            {
                instance.setSavesHeld(true);
                isGameHeld = true;
            });
        }
        else if ((step == Step::Release || step == Step::Resume) && session.Emu)
        {
            emuThread.Post([](MelonDSAndroid::EmulatorCore& instance) { instance.setSavesHeld(false); });
            if (step == Step::Resume)
            {
                resumeGame();
                audio.SetRunning(true);
            }
        }
    };
    auto isPlayerPaused = [&] { return !session.Emu || session.Paused || menuOverGame; };
    auto onSleep = [&] { takeSleepStep(sleepHold.OnSleep(nowMs())); };
    auto onWake = [&] { takeSleepStep(sleepHold.OnWake(isPlayerPaused(), nowMs())); };
    Frontend::SleepWatch sleepWatch;
    sleepWatch.Start({
        .OnSleep = [&]
        {
            isGameHeld = false;
            silenceMs = Frontend::LongestCardBufferMs() + SOUND_SERVER_MS;
            messenger->Post(onSleep);
        },
        .IsReady = [&] { return isGameHeld && audio.SilentForMs() >= silenceMs; },
        .OnWake = [&] { messenger->Post(onWake); },
        // the usual way out, but without a question
        .OnSessionEnd = [&] { messenger->Post([&] { running = false; }); },
    });
    // The usual way out would use the window and GL, so this one only ends the game's save and writes what's kept.
    Frontend::SetDisplayLostHandler([&, uiThread = std::this_thread::get_id()]
    {
        if (std::this_thread::get_id() != uiThread)
            return;
        fprintf(stderr, "the display is gone, so the app ends\n");
        std::thread([] { std::this_thread::sleep_for(MAX_LOST_DISPLAY_EXIT); std::_Exit(1); }).detach();
        session.EndPlayTime();
        // (a game that's only starting has no thread yet, and nothing to save)
        if (session.Emu && emuThread.IsRunning())
        {
            // a game that can't go on without the display leaves no half save
            session.Emu->setSavesHeld(true);
            emuThread.RequestFinish();
            for (int64_t until = nowMs() + MAX_LOST_DISPLAY_WAIT_MS; !emuThread.IsFinished() && nowMs() < until; SDL_Delay(1))
                messenger->Drain();
            if (emuThread.IsFinished())
                (void)session.WriteSaves(); // the log has a failure
        }
        session.CloseFirmware();
        settings.SaveIfChanged();
        (void)library.Close(std::chrono::seconds(1));
        exitLeavingWorker(1);
    });
    steps = {};
    while (running)
    {
        SDL_Event ev;
        int events = 0;
        while (SDL_PollEvent(&ev))
        {
            steps.End("reading SDL's events");
            events++;
            handleEvent(ev);
            steps.End("handling an SDL event");
        }
        steps.End("reading SDL's events");
        updateInput();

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
        // a game that the core stopped stays until its save is written or given up
        bool hasCoreStopped = running && session.Emu && session.StopRequested && emuThread.IsFinished();
        if (hasCoreStopped && !ui.HasScreen(Ui::SAVE_FAILED_ID))
            Frontend::LeaveGame(ui, session, [&] { messenger->Post(endStoppedGame); });
        if (!running || (session.Emu && emuThread.IsFinished() && !hasCoreStopped))
            break;
        sessionCheats.Update();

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
        if (warnsReadOnly && (!session.Emu || session.PresentedThisGame > 0))
        {
            warnsReadOnly = false;
            ui.Push(Ui::MakeReadOnlyScreen(Frontend::PathToUtf8(profileDir)));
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
                    session.Ds->releaseScreen();
                }
                emuThread.Pause();
                audio.SetRunning(false);
            }
            else
            {
                session.Paused = false;
                // picked in the menus, or its profile deleted there
                session.ApplyKeyMapping();
                resumeGame();
                audio.SetRunning(true);
            }
            session.UpdateFastForward();
        }
        session.StartRewindAfterHardcore();
        updateMultiplayer();
        takeSleepStep(sleepHold.OnPass(session.AreSavesPending(), isPlayerPaused(), nowMs()));
        redraw = redraw || sleepHold.WantsPresents();
        session.UpdatePlayTime();
        // no game or a paused one, and the sound faded out: the audio device pauses
        audio.PauseWhenSilent();
        // a pause, a menu and the sleep have paused the emulator thread by here
        mic.Update(session.Ds && !emuThread.IsParked(), nowMs());
        if (mic.TakeFailure())
            ui.Toast("Can't open the microphone");
        steps.End("the app's own tasks");

        presentPass(events, drained);
        // after each pass of the loop (a UI frame when the menus are up), also while the game is held with nothing drawn
        scriptRunner.Tick();

        showShaderBuild();
        showSaveFailure();
        showFirmwareFailure();
        updateTitle();
        steps.End("the rest of the pass");
    }

    mic.Update(false, nowMs());
    session.EndPlayTime();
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
    session.Ds = nullptr;
    session.Gba = nullptr;
    session.CloseFirmware();
    achievements.EndSession();
    // the scripts' last storage, which the instance's stop put in the outbox
    messenger->EndLuaSession();
    luaSession.End();
    // before the main window it watches goes
    vsyncSource.Stop();
    // what waited to be written (the library's last focused game)
    settings.SaveIfChanged();
    Frontend::SetDisplayLostHandler(nullptr);
    ui.Shutdown();
    // all told to stop at once: the sync's requests cancelled, a scan stopped between two files, a cheat import rolled back
    metadata.Stop();
    library.Stop();
    cheats.Stop();
    // then each gets 2 s at most and they share 3, so several stuck ones don't add up; a moment is left for one that only has to end
    using std::chrono::milliseconds;
    auto workersUntil = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    auto patience = [&]
    {
        return std::clamp(std::chrono::duration_cast<milliseconds>(workersUntil - std::chrono::steady_clock::now()), milliseconds(250), milliseconds(2000));
    };
    bool syncEnded = metadata.Close(patience());
    badges.Close();
    bool scanEnded = library.Close(patience()), backupsEnded = session.Backups.Close(patience());
    bool cheatsEnded = cheats.Close(patience());
    bool micEnded = mic.Close(patience());
    // RetroAchievements' last requests (an unlock on its way gets a moment), then its client, and its last events printed
    achievements.Close();
    achievements.DrainEvents(achievementEvents);
    for (const Frontend::AchievementEvent& event : achievementEvents)
        printf("ra: %s\n", Frontend::DescribeEvent(event).c_str());
    // now, as Windows may end the process at a shutdown once the watch lets go
    sleepWatch.Stop();
    MelonDSAndroid::frontendContext.eventMessenger = nullptr;
    presenter.Free();
    effectBuilds.Stop();
    // SDL's sound may be locked by a microphone that hangs as it opens
    if (micEnded)
        audio.Close();
    SDL_GL_DeleteContext(emuContext);
    SDL_DestroyWindow(emuWindow);
    if (contexts.EffectBuild)
    {
        SDL_GL_DeleteContext(contexts.EffectBuild);
        SDL_DestroyWindow(contexts.EffectBuildWindow);
    }
    // the window places saved, and the second window closed
    windows.Close();
    SDL_GL_DeleteContext(uiContext);
    SDL_DestroyWindow(window);
    if (micEnded)
        SDL_Quit();
#ifdef _WIN32
    CoUninitialize();
    timeEndPeriod(1);
#endif
    int exitCode = session.StartFailed || openFailed ? 1 : session.StateFailed ? 2 : 0;
    if (!syncEnded || !scanEnded || !backupsEnded || !cheatsEnded || !micEnded)
        exitLeavingWorker(exitCode);
    Frontend::CloseLogFile();
    fflush(stdout);
    return exitCode;
}
