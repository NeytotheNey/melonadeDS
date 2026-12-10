// melonadeDS for PC: runs a ROM with the same core and OpenGL/Compute renderers as the Android app, in an SDL2 window with a GLES 3.2
// context, with the menus (ui/) drawn over it. Started without a ROM it opens the game library. See desktop/README.md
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
#include "Controls.h"
#include "DesktopEventMessenger.h"
#include "EmulatorThread.h"
#include "FileDialog.h"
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

enum class RendererType { Software, OpenGL, Compute };

// The console's memory as RetroAchievements reads it (Achievements::DoFrame): main RAM wrapped by its mask (4 MB on a DS, 16 MB on a DSi)
// and the ARM9's data TCM by its size, as RetroAchievementsManager::PeekMemory reads them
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

struct Options
{
    std::string RomPath;
    std::string GbaRomPath;
    std::string BiosDir;       // bios9.bin, bios7.bin and firmware.bin; FreeBIOS and a generated firmware without
    std::string SavePath;      // the ROM's path with .sav by default
    std::string ScreenshotPath;
    std::string WindowShotPath;
    bool WindowShotLinear = false; // the window shot drawn with linear filtering, whatever --linear says
    std::string DepthShotPath;     // --depth-shot: the last frame's depth as a PNG, with its stats printed
    std::string DepthRawPath;      // --depth-raw: the last frame's depth texture as it is, for scripts
    std::string CameraDumpPath;    // --camera-dump: each 3D scene's projections and viewports, a JSON line per scene
    std::string CameraShownPath;   // --camera-shown: the depth camera each presented frame came with, a JSON line per frame
    std::string ListTexturesPath;  // --list-textures: each drawn frame's textures with their content hashes, a line per texture
    std::vector<u32> HiddenTextures; // --hide-textures: the content hashes the OpenGL renderer leaves out
    std::vector<u32> LightTextures;  // --light-textures: the content hashes it flags as lights in the depth (flag 32)
    std::vector<u32> UiTextures;     // --ui-textures: the content hashes whose pixels the depth hands over as 2D (flags 1 and 64)
    std::vector<u32> FocusTextures;  // --focus-textures: the content hashes whose biggest polygon the depth of field focuses on
    std::string LogPath;
    std::string CacheDir;      // the Compute program cache, next to the exe by default
    RendererType Renderer = RendererType::Compute;
    int Scale = 4;
    // the width and margin the booted game renders at (WidescreenLaunch, from --wide and the flags below or the game's own settings), set
    // at each boot
    int WideWidth = 256;
    int WideMargin = 0;        // WideMelon camera stage 2: 3D rows above and below the top screen
    // the command line's widescreen for the run, over the game's settings: --wide (none: the game's), --wide-margin (with no camera),
    // --wide-camera, --wide-camera-max, --wide-camera-zoom
    std::optional<int> WideWidthArg;
    int WideMarginArg = 0;
    std::optional<bool> WideCameraArg;
    std::optional<int> WideCameraMaxArg;
    std::optional<float> WideCameraZoomArg;
    int WideShiftX = 0;        // --wide-shift: the OpenGL view shift (MelonInstance::setDebugViewShift)
    int WideShiftY = 0;
    // both off: in this core the x86-64 JIT runs slower than the interpreter, with or without
    // fast memory (see README), where the app runs the ARM64 one with fast memory
    bool Jit = false;
    bool FastMem = false;
    int LdmDirect = -1;        // debug.melonade.ldmdirect (ARMJIT::SetDirectBlockTransfers), -1 keeps the core's default
    bool BetterPolygons = false;
    bool HighResCoordinates = true;
    bool ColorDither = false;
    // the renderer settings the app has (video_hires_capture, video_filter_2d, ...), from the settings (ApplySettings); the emulator
    // thread's once a game runs, which a change in the menus sets there
    struct RenderToggles
    {
        bool HiresCapture = false;
        int Filter2D = 0;      // GPU::Filter2D: 0 off, 1 on, 2 the 2x map only, 3 identity (--filter2d-mode)
        bool SharperRotated2D = false;
        bool EdgeMarking = true;
        bool PreciseDepth = false; // GPU::PreciseDepth, the app's "Precise depth" setting
        bool GlSeams = false;
        bool Smooth30Fps = false;  // frame_pacing_smooth_30fps, the app's "Frame interpolation" (--smooth30 for the run)
        bool LuaDrawingsInScreenshots = false; // LuaDrawingsInStatePictures
    } Toggles;
    int Filter2DMode = -1;     // --filter2d-mode: 2 or 3, the debug modes without a setting
    int Gpu2D = 0;             // the GPU 2D shadow renderer (GPU::SetShadow2D): 0 off, 1, 2 all, 3 all + log, 4 check
    int Gpu2DWide = 0;         // debug.melonade.gpu2dwide: 1 lets every layer draw past the edge
    int Gpu2DAffine = 0;       // debug.melonade.gpu2daffine: 1-2 draw rotated BGs with the plain composite, -1 lifts the 6x cap
    bool Threaded2D = true;
    bool ThreadedSoft3D = true;
    int HalfCameraMode = 0;    // debug.melonade.halfcam (GPU3D::SetHalfCamera), replaces --smooth30
    bool BootScreen = false;
    std::string DsiBiosDir;    // dsi_bios_dir, for console_type dsi
    // the files of a DSi boot (console_type dsi), which the configuration points at while the game runs
    struct DsiFiles { std::string Bios9, Bios7, Firmware, Nand, DsBios9, DsBios7; } Dsi;
    int ConsoleType = 0;       // console_type: 0 DS, 1 DSi
    float FastForwardSpeed = 0; // fast_forward_speed_multiplier, 0 for unlimited
    bool FixedTime = false;    // the RTC starts at FixedDateTime instead of now
    // --fixed-time's start: year, month, day, hour, minute, second
    std::array<int, 6> FixedDateTime = {2026, 1, 1, 12, 0, 0};
    // frame pacing (frame_pacing_vsync, frame_pacing_buffer): the main window waits for vsync and the game's frames are paced to it, never in a
    // hidden or unthrottled run (FramePacingOn)
    bool VSync = true;
    bool FrameBuffer = true;
    bool Unthrottled = false;
    bool Audio = true;
    std::string AudioWav;      // --audio-wav: what the audio callback plays, as a WAV
    bool AudioLog = false;     // --audio-log: the ring's fill and the ratio once a second
    std::string AudioTrace;    // --audio-trace: every callback and frame's ring fill, as a CSV
    std::string VirtualPad;    // --virtual-pad: an SDL virtual controller for tests
    // the screens' look (video_filtering, video_deband, video_ds_screen_colors, video_screen_shadow), from the settings (ApplySettings); the
    // emulator thread's once a game runs (deband also dithers on Compute), the presenter keeps its own copy
    Frontend::RendererConfig Render;
    // --tilt-shift: the Lua tilt-shift's passes over the top screen, for tests until the scripts drive it (phase 4)
    std::optional<Frontend::TiltShift> TiltShift;
    // --bloom, --bloom-all and --haze: the Lua bloom's, vignette's and haze's passes over the top screen, the same way
    std::optional<Frontend::Bloom> Bloom;
    // --dof: the Lua depth of field's passes the same way, with the frames' depth asked of the core (MelonInstance::setDepthWanted)
    std::optional<Frontend::DepthOfField> DepthOfField;
    // --shade: the Lua shading's passes the same way, with the frames' depth asked of the core too
    std::optional<Frontend::Shade> Shade;
    // --sun: the Lua sun shadows' passes the same way, with the frames' depth asked of the core too
    std::optional<Frontend::Sun> Sun;
    // --sun-guard: --sun's guard band, as melon.screen.sun's guard asks for it (MelonInstance::setFrontendSunGuard); 0 for none.
    // --sun-guard-sides all: any sun's band on all four sides, not only the ones its march can leave the screen through
    int SunGuard = 0;
    bool SunGuardOnAllSides = false;
    // --lua-script (repeatable): Lua scripts the command line's game runs instead of its own for the run, and --lua-option's KEY=VALUE
    // values for every one of them whose header declares the key (run-only, never stored)
    std::vector<std::string> LuaScriptPaths;
    std::map<std::string, std::string> LuaOptions;
    // --output-cap: the windows' output scale need goes to the core (GPU::OutputCap) after each present, as the app's surfaces send theirs
    bool OutputCap = false;
    bool Hidden = false;
    bool GpuSync = false;      // glFinish after each frame, so the work time includes the GPU's
    bool GameState = false;    // print the app's game state scene (app/src/main/cpp/gamestate) when it changes
    bool WideBattles = true;   // the app's WideMelon Gen 4 battles (GameState::applyWideBattle), with --wide on gl/compute
    bool WideField = true;     // the app's field edge carry on the Pokemon overworld (GameState::updateWideField), with --wide on gl/compute
    int WindowScale = 2;
    u32 Frames = 0;            // 0 runs until the window is closed
    std::vector<std::string> Sets;
    bool WideDrops = false;    // the WIDEDROPS log line (GPU3D::SetWideDropLogging)
    std::string StatePath;     // a savestate (.mln/.ml1...) loaded after the reset
    using Press = Frontend::KeyPress;
    std::vector<Press> Presses; // --press: keys held over frame ranges, for scripted runs
    struct At { u32 Frame; std::string Action; };
    std::vector<At> Ats;       // --at: a reset, a state load or save, a switch change or a hotkey before a frame
    // --touch: the mouse held at a point of the window that shows the bottom screen over frame ranges, for scripted runs
    struct Touch { u32 From, To; float X, Y; };
    std::vector<Touch> Touches;

    std::string ProfileDir;    // --profile; see Frontend::ResolveProfileDir
    // the settings the command line gives (--renderer, --scale, --setting, ...), for this run only and never written. The fields above
    // that have a setting (Renderer, Scale, Render, Audio, VSync) are filled from the settings once they're read (ApplySettings)
    std::vector<std::pair<std::string, picojson::value>> SettingOverrides;
    std::optional<Frontend::WindowPlace> Window, Window2; // --window, --window2
    bool SaveHiddenPlaces = false;
    // --layout, --background and --background-mode: the run's layout and background over the game's and the settings', never stored
    std::string LayoutArg, BackgroundArg;
    std::optional<Frontend::BackgroundMode> BackgroundMode;
    std::string ExportLayouts; // --export-layouts FILE: the profile's layouts.json written again to FILE, then quit

    std::string OpenScreen;    // --open: a menu screen opened at the start
    std::string UiScriptPath;  // --ui-script
    std::string StateDir;      // --state-dir: the savestate slots' folder instead of the ROM's
    std::vector<std::string> RomFolders; // --rom-folder: the library's folders for this run (rom_search_dirs)
    // --rom-config KEY=VALUE: over the booted game's own settings (RomConfig) for this run, never stored
    std::vector<std::pair<std::string, std::string>> RomConfigOverrides;
    bool PretendTitleArt = false; // --pretend-title-art: every game counts as having title art (the mosaic's wide tiles)
    int PretendWideOneIn = 0;     // --pretend-wide-tiles N: one in N of them wide, by path
    // the metadata sync (MetadataSync.h): --no-sync, --sync-now, the test servers, and a Web API key for the run only
    bool NoSync = false, SyncNow = false;
    std::string MetadataBaseUrl, ThumbnailsBaseUrl, DatUrl, RaWebApiKey;
    int SyncBackoffMs = 0;     // --sync-backoff S: the first wait after a sync stopped early (tests; 15 minutes otherwise)
    // RetroAchievements (achievements/Achievements.h), all for the run only: --no-ra, --ra-hardcore over ra_hardcore_enabled, --ra-host (a
    // test server), and --ra-user with --ra-token to log in with (never saved)
    bool NoRa = false;
    std::optional<bool> RaHardcore;
    std::string RaHost, RaUser, RaToken;
};

void Usage()
{
    printf(
        "melonadeDS for PC " MELONADE_VERSION_NAME "\n"
        "usage: melonade-desktop [options] [game.nds|.dsi|.zip|.7z]\n"
        "\n"
        "  Without a ROM the game library opens. With one the game boots (a zip or 7z unpacked first), and Esc or\n"
        "  a controller's Start or Guide opens the pause menu. The options below are for testing and scripted runs.\n"
        "\n"
        "  --renderer soft|gl|compute  3D renderer (default compute)\n"
        "  --scale N                   internal resolution for gl/compute, 1-16 (default 4)\n"
        "  --wide W                    WideMelon top screen width, even, 256-768 (256: off), over the game's own\n"
        "                              widescreen setting for the run\n"
        "  --wide-margin M             with --wide and no camera, M more 3D rows above and below the top screen (0-128)\n"
        "  --wide-camera on|off        the WideMelon camera for the run, over the game's setting (needs --wide or the\n"
        "                              game's widescreen)\n"
        "  --wide-camera-max W|max     the camera's widest view for the run (even, 256-768; max is 768)\n"
        "  --wide-camera-zoom Z        the zoom the camera starts at for the run (1 = native), not stored\n"
        "  --wide-shift X,Y            debug, OpenGL: shift the native 256x192 X columns right and Y rows down in the\n"
        "                              rendered view (within --wide and --wide-margin); the frame isn't cropped for it\n"
        "  --better-polygons           OpenGL: better polygon splitting\n"
        "  --precise-depth             3D depth at full precision, not the DS's 0x200 steps (GPU::PreciseDepth)\n"
        "  --no-high-res-coords        Compute: native-resolution vertex coordinates\n"
        "  --dither                    Compute: smooth gradients (color dithering)\n"
        "  --hires-capture             upscaled display capture (gl/compute)\n"
        "  --filter2d                  MMPX-filtered 2D (gl/compute, scale 2+)\n"
        "  --filter2d-mode N           filtered 2D as debug.melonade.filter2d: 2 the 2x map only, 3 identity\n"
        "  --gpu2d N                   GPU 2D shadow renderer: 0 off, 1 lines that gain, 2 all, 3 all with the\n"
        "                              GPU2D log line, 4 check (gl/compute)\n"
        "  --gpu2d-wide                with --gpu2d, every 2D layer draws past the edge (debug.melonade.gpu2dwide 1)\n"
        "  --gpu2d-affine N            with --gpu2d, rotated BGs drawn with the plain composite: 1 with the affine\n"
        "                              stack still written, 2 without it, -1 lifts the 6x cap on sharp rotated\n"
        "                              BGs (debug.melonade.gpu2daffine)\n"
        "  --smooth30                  gl/compute: in-between frames for 30 fps games (half camera), the app's Frame\n"
        "                              interpolation (frame_pacing_smooth_30fps) for the run\n"
        "  --halfcam N                 debug.melonade.halfcam N, 1-5 (3 and up log HALFCAM lines), replaces --smooth30\n"
        "  --no-threaded2d             2D on the emulator thread\n"
        "  --no-threaded-soft          software 3D on the emulator thread\n"
        "  --jit                       x86-64 JIT (off by default: slower than the interpreter here)\n"
        "  --fastmem                   JIT with fast memory, as the app runs it\n"
        "  --ldmdirect 0|1             JIT: slow block transfers in one plain region straight in host memory (default 1)\n"
        "  --bios DIR                  official bios9.bin, bios7.bin (and firmware.bin) in DIR\n"
        "  --gba ROM                   GBA ROM for slot 2\n"
        "  --sav FILE                  the command line's game's save file (default: the ROM's path with .sav, or\n"
        "                              in a test run a copy of it in the profile); games opened from the menus\n"
        "                              use their own the same way\n"
        "  --state FILE                load a savestate after the reset; it replaces the save in\n"
        "                              memory, which gets flushed to --sav, so point that at a copy\n"
        "  --press F[-L]:KEYS          hold keys (a b x y l r start select up down left right, joined\n"
        "                              by +) over frames F..L (6 frames without L), for scripted runs\n"
        "  --boot-screen               boot through the firmware instead of directly\n"
        "  --fixed-time [DATE]         the RTC starts at DATE, YYYY-MM-DD[THH:MM[:SS]] (2000-2099; without it\n"
        "                              2026-01-01T12:00), for runs to compare\n"
        "  --set NAME=VALUE            a core debug switch, e.g. --set LateBlit=0 (see --list-sets)\n"
        "  --at F:reset|state|save=FILE|scale=N|renderer=R|shot=FILE|key=KEY|NAME=VALUE\n"
        "                              before frame F: a reset, the --state loaded again, a savestate\n"
        "                              written to FILE, the scale or renderer (soft, gl, compute) changed, the last\n"
        "                              frame saved as FILE.bmp (as --screenshot), a hotkey pressed (key=F9,\n"
        "                              key=ctrl+r: what it changes is saved as when typed), or a --set\n"
        "  --touch F[-L]:X,Y           touch at X,Y in the drawable pixels of the window that shows the bottom\n"
        "                              screen over frames F..L (6 frames without L); off the screen does nothing\n"
        "  --state-dir DIR             the command line's game's savestate slots (.ml0-.ml8) in DIR instead of\n"
        "                              next to the ROM (without it, a test run keeps them in its profile)\n"
        "  --list-sets                 list the switches --set knows\n"
        "  --widedrops                 log a WIDEDROPS line once a second (WideMelon's dropped polygons)\n"
        "\n"
        "  --profile DIR               settings.json in DIR instead of %%APPDATA%%\\melonadeDS (or the exe's folder with a\n"
        "                              portable.txt there); a scripted run (--hidden or --frames) without it\n"
        "                              gets a fresh temporary one, so it never reads or writes your settings\n"
        "  --setting KEY=VALUE         a setting for this run only, e.g. desktop_fit_bottom=integer (README lists them)\n"
        "  (the options that change a setting, --renderer, --scale, --filter, --linear, --deband, --ds-colors,\n"
        "  --screen-shadow, --vsync, --frame-buffer, --smooth30, --no-audio, --layout, --background, --detach and --rom-folder,\n"
        "  are for the run only too: none of them is written to settings.json)\n"
        "\n"
        "  --layout NAME|ID            the layout for this run, over the game's and the settings': a layout's name (any\n"
        "                              case) or id from layouts.json, default (the app's Default), or the desktop's\n"
        "                              vertical, horizontal, top, bottom; the screens together in one window (with\n"
        "                              --detach: the layout for when they're together again, and its detached ones)\n"
        "  --background FILE|NAME      the background for this run, over the layout's: an image or SVG file, a\n"
        "                              background's name (crimson, pearl-tech, ...) or id, or none\n"
        "  --background-mode MODE      how it's placed: stretch, fit-center, fit-top, fit-left, fit-bottom, fit-right\n"
        "  --export-layouts FILE       write the profile's layouts.json again to FILE (the app's format) and quit\n"
        "  --detach                    the screens detached: the top and bottom screens in two windows\n"
        "  --window W,H[,X,Y]          the main window's size in pixels (and desktop position) for this run\n"
        "  --window2 W,H[,X,Y]         the same for the second window when detached\n"
        "  --window-scale N            default window size in DS screens (default 2), times the monitor's\n"
        "                              scale (150%%: 3 screens) unless --hidden\n"
        "  --filter NAME               the screen filter for this run, the app's video_filtering: none, linear, xbr2,\n"
        "                              hq2x, hq4x, quilez, lcd, scanlines, scale2x, fxaa, sharp, mmpx (any case)\n"
        "  --linear                    the same as --filter linear\n"
        "  --deband on|off             smooth gradients (video_deband; also Compute's color dithering, as in the app)\n"
        "  --ds-colors on|off          the DS screen's colors (video_ds_screen_colors)\n"
        "  --screen-shadow on|off      a soft shadow around the screens (video_screen_shadow)\n"
        "  --tilt-shift TOP,BOTTOM,CENTER,WIDTH,RADIUS[,SATURATION,CONTRAST[,COLOR]]\n"
        "                              the Lua tilt-shift's passes over the top screen, for tests: the blur's strength\n"
        "                              above and below (0-1), the sharp band's center and width (0-1 of the screen), the\n"
        "                              radius in DS pixels, the color boost and what it follows (0-1)\n"
        "  --bloom STRENGTH[,THRESHOLD,RADIUS[,VIGNETTE,SIZE]]\n"
        "                              the Lua bloom's and vignette's passes over the top screen, for tests: the glow's\n"
        "                              strength (0-2), the luma it starts at (0-1, 0.7) and its radius in DS pixels (0-8,\n"
        "                              3), the vignette's strength (0-1) and where it starts (0-1 of the half-diagonal, 0.6);\n"
        "                              only the 3D glows when the frame has its depth (OpenGL), as Lua's only_3d\n"
        "  --bloom-all                 with --bloom, every bright pixel glows, 2D such as text boxes too (only_3d off)\n"
        "  --bloom-lights [THRESHOLD[,STRENGTH]]\n"
        "                              with --bloom, the light textures (--light-textures) glow by their brightest channel\n"
        "                              from THRESHOLD (0-1, 0.65) at STRENGTH times the rest (0-4, 1), and those that\n"
        "                              bright stay lit under --shade and --sun, as Lua's lights (OpenGL only)\n"
        "  --haze STRENGTH[,START,FALLOFF[,RRGGBB]]\n"
        "                              the Lua haze over the top screen's 3D, for tests (OpenGL only): how far the far 3D\n"
        "                              goes towards the color (0-1), the depth it starts at and how far past that it's full\n"
        "                              (0-1, 0.9968 and 0.0008), and the color in hex (DCE6F0)\n"
        "  --dof STRENGTH,RADIUS[,RANGE,FALLOFF[,FOCUS_X,FOCUS_Y[,FOCUS_DEPTH]]]\n"
        "                              the Lua depth of field's passes over the top screen, for tests (OpenGL only): its\n"
        "                              strength (0-1) and radius in DS pixels (0-12), the sharp range around the focus and\n"
        "                              the falloff past it relative to the focus's distance (0-1, 0.045 and 0.33), the\n"
        "                              focus point in DS pixels (128,96) or a focus depth (0-1); with --focus-textures and\n"
        "                              no focus depth, the biggest polygon of those textures\n"
        "  --shade STRENGTH[,RADIUS,RANGE[,RRGGBB]]\n"
        "                              the Lua shading over the top screen's 3D, for tests (OpenGL only): how far the most\n"
        "                              shaded pixels go towards the tint (0-1), the depth blur's radius in DS pixels (1-16,\n"
        "                              8), how much farther than the blurred depth a pixel is when fully shaded (0-1,\n"
        "                              0.0008), and the tint in hex (33384F)\n"
        "  --sun STRENGTH[,LENGTH,STEPS,BIAS[,SOFTNESS[,RRGGBB[,DX,DY,DZ[,UX,UY,UZ[,NEAR]]]]]]\n"
        "                              the Lua sun shadows over the top screen's 3D, for tests (OpenGL only): how far the\n"
        "                              shadows go towards the tint (0-1), how far the march reaches in view-space units\n"
        "                              (1-1024, 96) in how many steps (1-128, 64), the bias in units (0-64, 1), the softness\n"
        "                              in DS pixels (0-8, 1.5), the tint in hex (33384F), the direction towards the sun\n"
        "                              (0.50,0.83,0.26) and up (0.0006,0.607,0.794) in view space, and how near the camera\n"
        "                              3D can be and still cast, in units (0-1024, 0: all of it)\n"
        "  --sun-guard G               --sun's guard band, as melon.screen.sun's guard: while the sun is on, OpenGL renders\n"
        "                              G more DS pixels past the sides of the top screen its march can leave through\n"
        "                              (0-128, kept within WideMelon's 768 and 128), which the filters and the sun's march\n"
        "                              take in but the window doesn't show, so casters just off screen still cast\n"
        "  --sun-guard-sides auto|all  which sides any sun's guard band goes on: the ones its march can leave the screen\n"
        "                              through, by the last scene's camera (auto, the default), or all four (all)\n"
        "  --lua-script FILE.lua       run this Lua script with the command line's game instead of its own scripts, for\n"
        "                              the run (repeatable; the first one's folder gives require() and melon.image.load)\n"
        "  --lua-option KEY=VALUE      melon.options' KEY for every --lua-script whose header declares it, checked as a\n"
        "                              stored value is (one that doesn't fit gets the default; repeatable)\n"
        "  --output-cap                send the windows' screen size to the core (GPU::OutputCap), as the app does: the\n"
        "                              frame is drawn no bigger than the screens are shown\n"
        "  --vsync on|off              frame pacing (frame_pacing_vsync): the main window waits for vsync and the game's\n"
        "                              frames are paced to its monitor's refresh when it's near a multiple of 60 Hz;\n"
        "                              off, the timer runs them at 60 fps. Never in --hidden or --unthrottled runs\n"
        "  --frame-buffer on|off       with --vsync, frames are due a refresh later (frame_pacing_buffer, Triple buffering)\n"
        "  --unthrottled               run as fast as possible (benchmarks)\n"
        "  --no-audio\n"
        "  --frames N                  quit after N frames (prints timing stats): the game's frames, plus the UI's\n"
        "                              while no game frame runs (the start screen, a menu over the paused game)\n"
        "  --game-state                print the app's Pokemon game state scene whenever it changes, and the\n"
        "                              GPU 2D shadow's mode, which a Gen 4 game's battles turn on and off, and\n"
        "                              the field edge carry, which the overworld turns on and off\n"
        "  --no-wide-battles           with --wide, Gen 4 Pokemon battles stop at the edge as in other games\n"
        "  --no-wide-field             with --wide, the Pokemon field's wings don't carry its edge, as in other games\n"
        "  --screenshot FILE.bmp       save the last frame at the internal resolution when quitting\n"
        "  --window-shot FILE.bmp      save the window as drawn, menus included, when --frames or --ui-script ends\n"
        "                              the run; detached: the windows as FILE_top.bmp and FILE_bottom.bmp\n"
        "  --window-shot-linear        draw the window shot with the linear filter (the run keeps its own)\n"
        "  --depth-shot FILE.png       save the last frame's top screen depth (OpenGL only) when --frames or --ui-script\n"
        "                              ends the run, near dark to far light, and print how many depth values it has\n"
        "  --depth-raw FILE.png        the same frame's depth texture as it is (RGB the 24-bit depth, A the flags)\n"
        "  --camera-dump FILE          debug: a JSON line per 3D scene with the projection matrices (20.12) and\n"
        "                              viewports its polygons were built under, how many polygons each, and the pick\n"
        "  --camera-shown FILE         debug: a JSON line per presented frame with the depth camera it came with,\n"
        "                              and the WideMelon camera's window while the camera is on\n"
        "  --list-textures FILE        debug: a line per texture of each frame OpenGL draws, with its content hash\n"
        "  --hide-textures HASH,...    OpenGL leaves out the polygons of these textures (hex content hashes)\n"
        "  --light-textures HASH,...   OpenGL flags these textures' pixels as lights in the depth (flag 32)\n"
        "  --ui-textures HASH,...      the depth hands these textures' pixels over as 2D on top (flags 1 and 64)\n"
        "  --focus-textures HASH,...   --dof focuses on the biggest polygon of these textures (hex content hashes)\n"
        "  --hidden                   no visible window (with --frames); never fullscreen, saves no window places\n"
        "  --save-window-places        save the window places with --hidden too (tests)\n"
        "  --log FILE                  core log file (default melonade.log next to the exe)\n"
        "  --cache-dir DIR             Compute program cache directory\n"
        "  --verbose                   debug log lines on the console too\n"
        "\n"
        "  --open SCREEN               open a menu screen at the start: library (or start), library/details or\n"
        "                              library/settings (the first game's details or game settings, once the scan\n"
        "                              is done), library/settings/mods (at its Lua scripts), pause, pause/save,\n"
        "                              pause/load, pause/layout, pause/mods, pause/mods/options/ID (a script's\n"
        "                              options by its id, from 0), layouts,\n"
        "                              layout-editor (the layout in use), layout-editor/new, layout-editor/ID,\n"
        "                              settings, settings/video (display, emulation, audio, controls, library),\n"
        "                              input, keyboard (a text field and the on-screen keyboard); with a\n"
        "                              game, once its first frame is shown\n"
        "  --rom-folder DIR            a folder for the game library (repeat it for more), for this run only:\n"
        "                              in place of the saved ones (rom_search_dirs), never written\n"
        "  --rom-config KEY=VALUE      over the game's own settings (library.db's rom_config) for this run, for\n"
        "                              whichever game boots (repeat it for more): console=default|ds|dsi,\n"
        "                              gba-slot=none|gba-rom|rumble-pak|memory-expansion, gba-rom=FILE.gba,\n"
        "                              name=TEXT, layout=ID|global, and the app's widescreen fields:\n"
        "                              wideViewWidth=W|off, wideCamera=on|off, wideCameraMaxWidth=W|default,\n"
        "                              wideCameraReturnToCenter=on|off, wideCameraZoom=Z|default,\n"
        "                              wideCameraZoomOnText=on|off; never stored. --console, --gba and the --wide\n"
        "                              flags beat the stored ones too\n"
        "  --pretend-title-art         every game counts as having title-screen art, so the Mosaic view gives one in\n"
        "                              six of them a wide tile (without downloaded art)\n"
        "  --pretend-wide-tiles N      one in N games with title-screen art (downloaded, or with --pretend-title-art)\n"
        "                              is wide, picked by path instead of the ROM hash (a library of copies of a few\n"
        "                              ROMs has a few hashes), to check the packing with many wide tiles\n"
        "  --no-sync                   no network at all for this run: the metadata and art sync makes no requests\n"
        "                              (the art already downloaded still shows, and ROM hashes are still computed)\n"
        "  --sync-now                  scan the library and sync its metadata at the start, without opening the\n"
        "                              library, with RetroAchievements' hash library fetched whatever its age\n"
        "  --ra-web-api-key KEY        a RetroAchievements Web API key for this run only, never stored\n"
        "  --no-ra                     no RetroAchievements this run: no login, no requests, no achievements\n"
        "  --ra-hardcore on|off        RetroAchievements hardcore for this run's games, over ra_hardcore_enabled\n"
        "                              (a game is hardcore only when its session starts logged in)\n"
        "  --ra-host URL               RetroAchievements' server for this run (a test server,\n"
        "                              tools/fake-ra-server.py): URL/dorequest.php in place of retroachievements.org\n"
        "  --ra-user NAME --ra-token TOKEN\n"
        "                              log in to RetroAchievements as NAME with TOKEN for this run, over the saved\n"
        "                              login; never saved\n"
        "  --metadata-base-url URL     RetroAchievements' hosts for this run (a test server): URL/dorequest.php,\n"
        "                              URL/API/API_GetGame.php and URL/Images/... in place of retroachievements.org\n"
        "                              and media.retroachievements.org\n"
        "  --thumbnails-base-url URL   the libretro thumbnails' host for this run: URL/Named_Boxarts/<name>.png and\n"
        "                              URL/Named_Titles/<name>.png\n"
        "  --dat-url URL               the No-Intro DS DAT's address for this run (default: libretro-database's)\n"
        "  --sync-backoff S            a sync that stopped early tries again after S seconds, then twice that, ...\n"
        "                              (default 900, the app's 15 minutes), for tests\n"
        "  --ui-script FILE            drive the menus from FILE, one step a line: up, down, left, right, confirm,\n"
        "                              back, tab-next, tab-prev, menu, text STRING, key NAME, pad NAME, wait N,\n"
        "                              wait-scan (until the library's scan is done), wait-sync (until the metadata\n"
        "                              sync is idle and its art drawn), frame N (the game held at its\n"
        "                              frame N), shot FILE.bmp, screenshot FILE.bmp, quit. It starts on the library\n"
        "                              or once the game's first frame is shown, and the run ends after its last line\n"
        "                              (README: UI scripts)\n"
        "\n"
        "  --virtual-pad xbox|switch|ps|generic  an SDL virtual controller (generic: one with no mapping), for --ui-script's\n"
        "                              pad and axis steps\n"
        "  --audio-log                 the sound's buffer fill and ratio once a second\n"
        "  --audio-wav FILE.wav        what the audio callback plays, before the volume\n"
        "  --audio-trace FILE.csv      every callback's and frame's buffer fill, with the times\n"
        "  --console ds|dsi            the console (DSi needs --bios and --dsi-bios: bios9/7, firmware, nand.bin)\n"
        "  --dsi-bios DIR              the DSi BIOS folder\n"
        "  --sharper-rotated-2d, --gl-seams, --no-edge-marking   the app's renderer settings\n"
        "  --gba rumble                the Rumble Pak in the GBA slot\n"
        "\n"
        "keys (the input mapping's defaults; Settings > Controls changes them, input.json keeps them):\n"
        "      arrows = D-pad, X = A, Z = B, S = X, A = Y, Q = L, W = R, Enter = Start, Right Shift = Select,\n"
        "      Esc = pause menu, Tab (hold) or ` = fast forward, Ctrl+S / Ctrl+L = quick save / load,\n"
        "      F1 = swap screens, F9 = screens together/detached, F11 = fullscreen of the focused window,\n"
        "      F12 = screenshot, mouse on the bottom screen = touch\n"
        "      fixed: P = pause, Ctrl+R = reset, F5/F6/F7 = software/OpenGL/Compute, F3/F4 = scale down/up,\n"
        "      F2 = next layout, F8 = linear filter on/off, F10 = fit of the focused detached window\n"
        "      menus: arrows move, Enter chooses, Esc or Backspace goes back, Delete clears, Q/W switch tabs\n"
        "      controllers: Guide or Select+Start held = pause menu, the right stick moves a touch cursor and the\n"
        "      right trigger taps; face buttons by the pad's layout (Nintendo: east = A, others: south = A)\n"
        "      the wide camera (on): the right stick pans it and its click (R3) switches it to the touch cursor and\n"
        "      back; the mouse drags it and the wheel zooms on the top screen; Wide camera zoom (unbound) steps\n");
}

using Frontend::ApplySet;
using Frontend::ReadFile;

// [vector] normalized, false if it's too short to have a direction
bool NormalizeDirection(std::array<float, 3>& vector)
{
    float length = std::sqrt(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);
    if (!(length > 1e-6f) || !std::isfinite(length))
        return false;
    for (float& v : vector)
        v /= length;
    return true;
}

// --sun's [count] fields read into [sun] (and [color]), held to what a script could ask for (melon.screen.sun); false if it isn't a whole
// group of them or a vector has no direction
// --hide-textures, --light-textures, --ui-textures and --focus-textures: comma-separated hex hashes (0x optional), each 1 to FFFFFFFF, at
// most [maxHashes]
bool ParseTextureHashes(const std::string& spec, u32 maxHashes, std::vector<u32>& hashes)
{
    hashes.clear();
    size_t start = 0;
    while (start <= spec.size())
    {
        size_t end = std::min(spec.find(',', start), spec.size());
        std::string part = spec.substr(start, end - start);
        char* rest = nullptr;
        unsigned long long hash = strtoull(part.c_str(), &rest, 16);
        if (part.empty() || *rest != 0 || hash == 0 || hash > 0xFFFFFFFFull || hashes.size() == maxHashes)
            return false;
        hashes.push_back((u32) hash);
        start = end + 1;
    }
    return true;
}

// --fixed-time's YYYY-MM-DD[THH:MM[:SS]], with the DS RTC's year range (2000-2099) and the month's own days
bool ParseDateTime(const char* spec, std::array<int, 6>& out)
{
    std::array<int, 6> t = {0, 0, 0, 0, 0, 0};
    int length = 0;
    int count = sscanf(spec, "%4d-%2d-%2d%n", &t[0], &t[1], &t[2], &length);
    if (count != 3)
        return false;
    if (spec[length] != 0)
    {
        int timeLength = 0;
        count = sscanf(spec + length, "T%2d:%2d%n", &t[3], &t[4], &timeLength);
        if (count != 2)
            return false;
        length += timeLength;
        if (spec[length] != 0)
        {
            timeLength = 0;
            if (sscanf(spec + length, ":%2d%n", &t[5], &timeLength) != 1)
                return false;
            length += timeLength;
        }
        if (spec[length] != 0)
            return false;
    }
    static constexpr int MONTH_DAYS[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (t[0] < 2000 || t[0] > 2099 || t[1] < 1 || t[1] > 12 || t[2] < 1 || t[2] > MONTH_DAYS[t[1] - 1]
        || (t[1] == 2 && t[2] == 29 && (t[0] & 3)) || t[3] > 23 || t[4] > 59 || t[5] > 59 || t[3] < 0 || t[4] < 0 || t[5] < 0)
        return false;
    out = t;
    return true;
}

bool ParseSun(int count, unsigned int color, Frontend::Sun& sun)
{
    if (count != 1 && count != 4 && count != 5 && count != 6 && count != 9 && count != 12 && count != 13)
        return false;
    if (!NormalizeDirection(sun.Direction) || !NormalizeDirection(sun.Up))
        return false;
    sun.Strength = std::clamp(sun.Strength, 0.f, 1.f);
    sun.Length = std::clamp(sun.Length, 1.f, 1024.f);
    sun.Steps = std::clamp(sun.Steps, 1, 128);
    sun.Bias = std::clamp(sun.Bias, 0.f, 64.f);
    sun.Softness = std::clamp(sun.Softness, 0.f, 8.f);
    sun.Near = std::clamp(sun.Near, 0.f, 1024.f);
    sun.Color = color & 0xFFFFFF;
    return true;
}

bool ParseArgs(int argc, char** argv, Options& opts)
{
    bool layoutGiven = false, detachGiven = false;
    // --bloom's glow and vignette, --bloom-all and --haze each set their part, in any order
    Frontend::Bloom bloom;
    for (int i = 1; i < argc; i++)
    {
        std::string arg = argv[i];
        auto next = [&]() -> std::string
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "%s needs a value\n", arg.c_str());
                exit(1);
            }
            return argv[++i];
        };

        // a setting for this run (see Options::SettingOverrides)
        auto setting = [&](const char* key, const picojson::value& value) { opts.SettingOverrides.emplace_back(key, value); };
        auto text = [](const char* value) { return picojson::value(std::string(value)); };

        if (arg == "--renderer")
        {
            std::string r = next();
            if (r == "soft" || r == "software") setting("video_renderer", text("software"));
            else if (r == "gl" || r == "opengl") setting("video_renderer", text("opengl"));
            else if (r == "compute") setting("video_renderer", text("compute"));
            else { fprintf(stderr, "unknown renderer %s\n", r.c_str()); return false; }
        }
        else if (arg == "--scale") setting("video_internal_resolution", text(std::to_string(std::clamp(atoi(next().c_str()), 1, 16)).c_str()));
        else if (arg == "--setting")
        {
            std::string spec = next();
            size_t eq = spec.find('=');
            if (eq == std::string::npos || eq == 0) { fprintf(stderr, "bad --setting %s (KEY=VALUE)\n", spec.c_str()); return false; }
            opts.SettingOverrides.emplace_back(spec.substr(0, eq), Frontend::Settings::ParseValue(spec.substr(eq + 1)));
        }
        else if (arg == "--profile") opts.ProfileDir = next();
        else if (arg == "--detach") { setting("desktop_screens", text("detached")); detachGiven = true; }
        else if (arg == "--window" || arg == "--window2")
        {
            std::string spec = next();
            Frontend::WindowPlace place;
            if (!Frontend::ParseWindowSpec(spec, place)) { fprintf(stderr, "bad %s %s (W,H or W,H,X,Y)\n", arg.c_str(), spec.c_str()); return false; }
            (arg == "--window" ? opts.Window : opts.Window2) = place;
        }
        else if (arg == "--save-window-places") opts.SaveHiddenPlaces = true;
        else if (arg == "--touch")
        {
            std::string spec = next();
            Options::Touch touch {};
            unsigned from = 0, to = 0;
            float x = 0, y = 0;
            if (sscanf(spec.c_str(), "%u-%u:%f,%f", &from, &to, &x, &y) == 4) {}
            else if (sscanf(spec.c_str(), "%u:%f,%f", &from, &x, &y) == 3) to = from + 5;
            else { fprintf(stderr, "bad --touch %s (F[-L]:X,Y)\n", spec.c_str()); return false; }
            touch = {from, to, x, y};
            if (to < from) { fprintf(stderr, "bad --touch %s\n", spec.c_str()); return false; }
            opts.Touches.push_back(touch);
        }
        else if (arg == "--wide")
        {
            int width = atoi(next().c_str());
            if (width < 256 || width > 768 || (width & 1))
            {
                fprintf(stderr, "--wide needs an even width 256-768\n");
                return false;
            }
            opts.WideWidthArg = width;
        }
        else if (arg == "--wide-margin") opts.WideMarginArg = std::clamp(atoi(next().c_str()), 0, 128);
        else if (arg == "--wide-camera")
        {
            std::string value = next();
            if (value != "on" && value != "off")
            {
                fprintf(stderr, "--wide-camera is on or off\n");
                return false;
            }
            opts.WideCameraArg = value == "on";
        }
        else if (arg == "--wide-camera-max")
        {
            std::string value = next();
            int width = value == "max" ? Frontend::MAX_WIDE_VIEW_WIDTH : atoi(value.c_str());
            if (!Frontend::ValidWideViewWidth(width))
            {
                fprintf(stderr, "--wide-camera-max needs an even width 256-768, or max\n");
                return false;
            }
            opts.WideCameraMaxArg = width;
        }
        else if (arg == "--wide-camera-zoom")
        {
            float zoom = (float)atof(next().c_str());
            if (!std::isfinite(zoom) || zoom < 1.f || zoom > 3.f)
            {
                fprintf(stderr, "--wide-camera-zoom needs a zoom from 1 (native) to 3\n");
                return false;
            }
            opts.WideCameraZoomArg = zoom;
        }
        else if (arg == "--wide-shift")
        {
            std::string spec = next();
            if (sscanf(spec.c_str(), "%d,%d", &opts.WideShiftX, &opts.WideShiftY) != 2)
            {
                fprintf(stderr, "--wide-shift needs X,Y\n");
                return false;
            }
            opts.WideShiftX = std::clamp(opts.WideShiftX, -256, 256);
            opts.WideShiftY = std::clamp(opts.WideShiftY, -128, 128);
        }
        else if (arg == "--better-polygons") opts.BetterPolygons = true;
        else if (arg == "--precise-depth") setting("video_precise_depth", picojson::value(true));
        else if (arg == "--no-high-res-coords") opts.HighResCoordinates = false;
        else if (arg == "--dither") opts.ColorDither = true;
        else if (arg == "--hires-capture") setting("video_hires_capture", picojson::value(true));
        else if (arg == "--filter2d") setting("video_filter_2d", picojson::value(true));
        else if (arg == "--filter2d-mode")
        {
            int mode = std::clamp(atoi(next().c_str()), 0, 3);
            setting("video_filter_2d", picojson::value(mode != 0));
            opts.Filter2DMode = mode >= 2 ? mode : -1;
        }
        else if (arg == "--sharper-rotated-2d") setting("video_sharper_rotated_2d", picojson::value(true));
        else if (arg == "--gl-seams") setting("video_gl_seams", picojson::value(true));
        else if (arg == "--no-edge-marking") setting("video_edge_marking", picojson::value(false));
        else if (arg == "--gpu2d") opts.Gpu2D = std::clamp(atoi(next().c_str()), 0, 4);
        else if (arg == "--gpu2d-wide") opts.Gpu2DWide = 1;
        else if (arg == "--gpu2d-affine") opts.Gpu2DAffine = std::clamp(atoi(next().c_str()), -1, 2);
        else if (arg == "--smooth30") setting("frame_pacing_smooth_30fps", picojson::value(true));
        else if (arg == "--halfcam") opts.HalfCameraMode = std::clamp(atoi(next().c_str()), 0, 5);
        else if (arg == "--no-threaded2d") opts.Threaded2D = false;
        else if (arg == "--no-threaded-soft") opts.ThreadedSoft3D = false;
        else if (arg == "--jit") setting("enable_jit", picojson::value(true));
        else if (arg == "--no-jit") setting("enable_jit", picojson::value(false));
        else if (arg == "--fastmem") { setting("enable_jit", picojson::value(true)); opts.FastMem = true; }
        else if (arg == "--ldmdirect") opts.LdmDirect = atoi(next().c_str()) ? 1 : 0;
        else if (arg == "--bios") { setting("bios_dir", text(next().c_str())); setting("use_custom_bios", picojson::value(true)); }
        else if (arg == "--console") setting("console_type", text(next().c_str()));
        else if (arg == "--dsi-bios") setting("dsi_bios_dir", text(next().c_str()));
        else if (arg == "--gba") opts.GbaRomPath = next();
        else if (arg == "--sav") opts.SavePath = next();
        else if (arg == "--state") opts.StatePath = next();
        else if (arg == "--press")
        {
            Options::Press press;
            std::string spec = next();
            if (!Frontend::ParsePress(spec, press)) { fprintf(stderr, "bad --press %s\n", spec.c_str()); return false; }
            opts.Presses.push_back(press);
        }
        else if (arg == "--boot-screen") setting("show_bios", picojson::value(true));
        else if (arg == "--fixed-time")
        {
            opts.FixedTime = true;
            // the date is optional, so a next argument that doesn't start like one (YYYY-, not the ROM or another option)
            // is left alone
            const char* date = i + 1 < argc ? argv[i + 1] : "";
            bool looksLikeDate = strlen(date) > 4 && date[4] == '-'
                && std::all_of(date, date + 4, [](char c) { return isdigit((unsigned char) c) != 0; });
            if (looksLikeDate)
            {
                if (!ParseDateTime(argv[i + 1], opts.FixedDateTime))
                {
                    fprintf(stderr, "bad --fixed-time %s (YYYY-MM-DD[THH:MM[:SS]], 2000-2099)\n", argv[i + 1]);
                    return false;
                }
                i++;
            }
        }
        else if (arg == "--set") opts.Sets.push_back(next());
        else if (arg == "--widedrops") opts.WideDrops = true;
        else if (arg == "--at")
        {
            std::string spec = next();
            size_t colon = spec.find(':');
            if (colon == std::string::npos || colon == 0) { fprintf(stderr, "bad --at %s\n", spec.c_str()); return false; }
            opts.Ats.push_back({(u32)strtoul(spec.c_str(), nullptr, 10), spec.substr(colon + 1)});
        }
        else if (arg == "--list-sets")
        {
            Frontend::ListSets();
            exit(0);
        }
        else if (arg == "--layout")
        {
            // checked against the layouts once the profile is read
            opts.LayoutArg = next();
            layoutGiven = true;
        }
        else if (arg == "--background") opts.BackgroundArg = next();
        else if (arg == "--background-mode")
        {
            std::string mode = next();
            opts.BackgroundMode = Frontend::ParseBackgroundMode(mode);
            if (!opts.BackgroundMode)
            {
                fprintf(stderr, "unknown background mode %s (stretch, fit-center, fit-top, fit-left, fit-bottom, fit-right)\n", mode.c_str());
                return false;
            }
        }
        else if (arg == "--export-layouts") opts.ExportLayouts = next();
        else if (arg == "--window-scale") opts.WindowScale = std::clamp(atoi(next().c_str()), 1, 8);
        else if (arg == "--linear") setting("video_filtering", text("linear"));
        else if (arg == "--filter")
        {
            std::string name = next();
            Frontend::VideoFiltering filtering = Frontend::VideoFiltering::None;
            if (!Frontend::ParseVideoFiltering(name, filtering)) { fprintf(stderr, "unknown filter %s (--help lists them)\n", name.c_str()); return false; }
            // stored as the app stores it, the enum's name in lower case
            std::string value = Frontend::VideoFilteringName(filtering);
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return (char)tolower(c); });
            setting("video_filtering", picojson::value(value));
        }
        else if (arg == "--deband" || arg == "--ds-colors" || arg == "--screen-shadow")
        {
            std::string value = next();
            if (value != "on" && value != "off") { fprintf(stderr, "%s needs on or off\n", arg.c_str()); return false; }
            setting(arg == "--deband" ? "video_deband" : arg == "--ds-colors" ? "video_ds_screen_colors" : "video_screen_shadow",
                picojson::value(value == "on"));
        }
        else if (arg == "--tilt-shift")
        {
            std::string spec = next();
            Frontend::TiltShift tilt;
            float color = -1;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f", &tilt.Top, &tilt.Bottom, &tilt.Center, &tilt.Width, &tilt.Radius,
                &tilt.Saturation, &tilt.Contrast, &color);
            if (count != 5 && count != 7 && count != 8)
            {
                fprintf(stderr, "bad --tilt-shift %s (TOP,BOTTOM,CENTER,WIDTH,RADIUS[,SATURATION,CONTRAST[,COLOR]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for: the fades, the band and the color in 0-1, the radius to a test-sized 64 DS pixels
            tilt.Top = std::clamp(tilt.Top, 0.f, 1.f);
            tilt.Bottom = std::clamp(tilt.Bottom, 0.f, 1.f);
            tilt.Center = std::clamp(tilt.Center, 0.f, 1.f);
            tilt.Width = std::clamp(tilt.Width, 0.f, 1.f);
            tilt.Radius = std::clamp(tilt.Radius, 0.f, 64.f);
            tilt.Saturation = std::clamp(tilt.Saturation, 0.f, 4.f);
            tilt.Contrast = std::clamp(tilt.Contrast, 0.f, 4.f);
            if (count == 8)
                tilt.Color = std::clamp(color, 0.f, 1.f);
            opts.TiltShift = tilt;
        }
        else if (arg == "--bloom")
        {
            std::string spec = next();
            Frontend::Bloom given;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%f,%f", &given.Strength, &given.Threshold, &given.Radius, &given.Vignette,
                &given.VignetteSize);
            if (count != 1 && count != 3 && count != 5)
            {
                fprintf(stderr, "bad --bloom %s (STRENGTH[,THRESHOLD,RADIUS[,VIGNETTE,SIZE]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for (melon.screen.bloom and vignette)
            bloom.Strength = std::clamp(given.Strength, 0.f, 2.f);
            bloom.Threshold = std::clamp(given.Threshold, 0.f, 1.f);
            bloom.Radius = std::clamp(given.Radius, 0.f, 8.f);
            bloom.Vignette = std::clamp(given.Vignette, 0.f, 1.f);
            bloom.VignetteSize = std::clamp(given.VignetteSize, 0.f, 1.f);
        }
        else if (arg == "--bloom-all") bloom.OnlyThreeD = false;
        else if (arg == "--bloom-lights")
        {
            bloom.Lights = true;
            // its value is optional, so the next argument is only taken when it's a whole THRESHOLD[,STRENGTH]
            float threshold = bloom.LightThreshold, strength = bloom.LightStrength;
            int length = 0;
            if (i + 1 < argc)
            {
                const char* spec = argv[i + 1];
                int count = sscanf(spec, "%f%n,%f%n", &threshold, &length, &strength, &length);
                if (count >= 1 && spec[length] == 0)
                {
                    i++;
                    // held to what a script could ask for (melon.screen.bloom's light_threshold and light_strength)
                    bloom.LightThreshold = std::clamp(threshold, 0.f, 1.f);
                    if (count == 2)
                        bloom.LightStrength = std::clamp(strength, 0.f, 4.f);
                }
            }
        }
        else if (arg == "--haze")
        {
            std::string spec = next();
            Frontend::Bloom given;
            unsigned int color = given.HazeColor;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%x", &given.Haze, &given.HazeStart, &given.HazeFalloff, &color);
            if (count != 1 && count != 3 && count != 4)
            {
                fprintf(stderr, "bad --haze %s (STRENGTH[,START,FALLOFF[,RRGGBB]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for (melon.screen.haze)
            bloom.Haze = std::clamp(given.Haze, 0.f, 1.f);
            bloom.HazeStart = std::clamp(given.HazeStart, 0.f, 1.f);
            bloom.HazeFalloff = std::clamp(given.HazeFalloff, 0.f, 1.f);
            bloom.HazeColor = color & 0xFFFFFF;
        }
        else if (arg == "--dof")
        {
            std::string spec = next();
            Frontend::DepthOfField dof;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%f,%f,%f,%f", &dof.Strength, &dof.Radius, &dof.Range, &dof.Falloff, &dof.FocusX, &dof.FocusY,
                &dof.FocusDepth);
            if (count != 2 && count != 4 && count != 6 && count != 7)
            {
                fprintf(stderr, "bad --dof %s (STRENGTH,RADIUS[,RANGE,FALLOFF[,FOCUS_X,FOCUS_Y[,FOCUS_DEPTH]]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for (melon.screen.depth_of_field)
            dof.Strength = std::clamp(dof.Strength, 0.f, 1.f);
            dof.Radius = std::clamp(dof.Radius, 0.f, 12.f);
            dof.Range = std::clamp(dof.Range, 0.f, 1.f);
            dof.Falloff = std::clamp(dof.Falloff, 0.f, 1.f);
            dof.FocusX = std::clamp(dof.FocusX, -256.f, 512.f);
            dof.FocusY = std::clamp(dof.FocusY, -192.f, 384.f);
            dof.FocusDepth = count == 7 ? std::clamp(dof.FocusDepth, 0.f, 1.f) : -1.f;
            opts.DepthOfField = dof.IsOff() ? std::nullopt : std::optional<Frontend::DepthOfField>(dof);
        }
        else if (arg == "--shade")
        {
            std::string spec = next();
            Frontend::Shade shade;
            unsigned int color = shade.Color;
            int count = sscanf(spec.c_str(), "%f,%f,%f,%x", &shade.Strength, &shade.Radius, &shade.Range, &color);
            if (count != 1 && count != 3 && count != 4)
            {
                fprintf(stderr, "bad --shade %s (STRENGTH[,RADIUS,RANGE[,RRGGBB]])\n", spec.c_str());
                return false;
            }
            // held to what a script could ask for (melon.screen.shade)
            shade.Strength = std::clamp(shade.Strength, 0.f, 1.f);
            shade.Radius = std::clamp(shade.Radius, 1.f, 16.f);
            shade.Range = std::clamp(shade.Range, 0.f, 1.f);
            shade.Color = color & 0xFFFFFF;
            opts.Shade = shade.IsOff() ? std::nullopt : std::optional<Frontend::Shade>(shade);
        }
        else if (arg == "--sun")
        {
            std::string spec = next();
            Frontend::Sun sun;
            unsigned int color = sun.Color;
            std::array<float, 3>& d = sun.Direction;
            std::array<float, 3>& u = sun.Up;
            int count = sscanf(spec.c_str(), "%f,%f,%d,%f,%f,%x,%f,%f,%f,%f,%f,%f,%f", &sun.Strength, &sun.Length, &sun.Steps, &sun.Bias,
                &sun.Softness, &color, &d[0], &d[1], &d[2], &u[0], &u[1], &u[2], &sun.Near);
            if (!ParseSun(count, color, sun))
            {
                fprintf(stderr, "bad --sun %s (STRENGTH[,LENGTH,STEPS,BIAS[,SOFTNESS[,RRGGBB[,DX,DY,DZ[,UX,UY,UZ[,NEAR]]]]]])\n", spec.c_str());
                return false;
            }
            opts.Sun = sun.IsOff() ? std::nullopt : std::optional<Frontend::Sun>(sun);
        }
        else if (arg == "--sun-guard") opts.SunGuard = std::clamp(atoi(next().c_str()), 0, 128);
        else if (arg == "--sun-guard-sides")
        {
            std::string sides = next();
            if (sides != "auto" && sides != "all")
            {
                fprintf(stderr, "--sun-guard-sides needs auto or all\n");
                return false;
            }
            opts.SunGuardOnAllSides = sides == "all";
        }
        else if (arg == "--lua-script") opts.LuaScriptPaths.push_back(next());
        else if (arg == "--lua-option")
        {
            std::string spec = next();
            size_t eq = spec.find('=');
            if (eq == std::string::npos || eq == 0)
            {
                fprintf(stderr, "bad --lua-option %s (KEY=VALUE)\n", spec.c_str());
                return false;
            }
            opts.LuaOptions[spec.substr(0, eq)] = spec.substr(eq + 1);
        }
        else if (arg == "--output-cap") opts.OutputCap = true;
        else if (arg == "--vsync" || arg == "--frame-buffer")
        {
            std::string value = next();
            if (value != "on" && value != "off") { fprintf(stderr, "%s needs on or off\n", arg.c_str()); return false; }
            setting(arg == "--vsync" ? "frame_pacing_vsync" : "frame_pacing_buffer", picojson::value(value == "on"));
        }
        else if (arg == "--unthrottled") opts.Unthrottled = true;
        else if (arg == "--no-audio") setting("sound_enabled", picojson::value(false));
        else if (arg == "--audio-wav") opts.AudioWav = next();
        else if (arg == "--audio-log") opts.AudioLog = true;
        else if (arg == "--audio-trace") opts.AudioTrace = next();
        else if (arg == "--virtual-pad") opts.VirtualPad = next();
        else if (arg == "--frames") opts.Frames = strtoul(next().c_str(), nullptr, 0);
        else if (arg == "--game-state") opts.GameState = true;
        else if (arg == "--no-wide-battles") opts.WideBattles = false;
        else if (arg == "--no-wide-field") opts.WideField = false;
        else if (arg == "--screenshot") opts.ScreenshotPath = next();
        else if (arg == "--window-shot") opts.WindowShotPath = next();
        else if (arg == "--window-shot-linear") opts.WindowShotLinear = true;
        else if (arg == "--depth-shot") opts.DepthShotPath = next();
        else if (arg == "--depth-raw") opts.DepthRawPath = next();
        else if (arg == "--camera-dump") opts.CameraDumpPath = next();
        else if (arg == "--camera-shown") opts.CameraShownPath = next();
        else if (arg == "--list-textures") opts.ListTexturesPath = next();
        else if (arg == "--hide-textures")
        {
            std::string spec = next();
            if (!ParseTextureHashes(spec, MaxHiddenTextures, opts.HiddenTextures))
            {
                fprintf(stderr, "bad --hide-textures %s (HASH,... in hex, at most %u, none 0)\n", spec.c_str(), MaxHiddenTextures);
                return false;
            }
        }
        else if (arg == "--light-textures")
        {
            std::string spec = next();
            if (!ParseTextureHashes(spec, MaxLightTextures, opts.LightTextures))
            {
                fprintf(stderr, "bad --light-textures %s (HASH,... in hex, at most %u, none 0)\n", spec.c_str(), MaxLightTextures);
                return false;
            }
        }
        else if (arg == "--ui-textures")
        {
            std::string spec = next();
            if (!ParseTextureHashes(spec, MaxUiTextures, opts.UiTextures))
            {
                fprintf(stderr, "bad --ui-textures %s (HASH,... in hex, at most %u, none 0)\n", spec.c_str(), MaxUiTextures);
                return false;
            }
        }
        else if (arg == "--focus-textures")
        {
            std::string spec = next();
            if (!ParseTextureHashes(spec, MaxFocusTextures, opts.FocusTextures))
            {
                fprintf(stderr, "bad --focus-textures %s (HASH,... in hex, at most %u, none 0)\n", spec.c_str(), MaxFocusTextures);
                return false;
            }
        }
        else if (arg == "--hidden") opts.Hidden = true;
        else if (arg == "--gpu-sync") opts.GpuSync = true;
        else if (arg == "--log") opts.LogPath = next();
        else if (arg == "--cache-dir") opts.CacheDir = next();
        else if (arg == "--verbose") Frontend::VerboseLog = true;
        else if (arg == "--open") opts.OpenScreen = next();
        else if (arg == "--ui-script") opts.UiScriptPath = next();
        else if (arg == "--state-dir") opts.StateDir = next();
        else if (arg == "--rom-folder") opts.RomFolders.push_back(next());
        else if (arg == "--rom-config")
        {
            std::string spec = next();
            size_t eq = spec.find('=');
            std::string error;
            Frontend::RomConfig check;
            if (eq == std::string::npos || !check.Apply(spec.substr(0, eq), spec.substr(eq + 1), error))
            {
                fprintf(stderr, "bad --rom-config %s (KEY=VALUE: %s)\n", spec.c_str(), error.empty() ? "no =" : error.c_str());
                return false;
            }
            opts.RomConfigOverrides.emplace_back(spec.substr(0, eq), spec.substr(eq + 1));
        }
        else if (arg == "--pretend-title-art") opts.PretendTitleArt = true;
        else if (arg == "--no-sync") opts.NoSync = true;
        else if (arg == "--sync-now") opts.SyncNow = true;
        else if (arg == "--metadata-base-url") opts.MetadataBaseUrl = next();
        else if (arg == "--thumbnails-base-url") opts.ThumbnailsBaseUrl = next();
        else if (arg == "--dat-url") opts.DatUrl = next();
        else if (arg == "--ra-web-api-key") opts.RaWebApiKey = next();
        else if (arg == "--no-ra") opts.NoRa = true;
        else if (arg == "--ra-hardcore")
        {
            std::string value = next();
            if (value != "on" && value != "off")
            {
                fprintf(stderr, "bad --ra-hardcore %s (on or off)\n", value.c_str());
                return false;
            }
            opts.RaHardcore = value == "on";
        }
        else if (arg == "--ra-host") opts.RaHost = next();
        else if (arg == "--ra-user") opts.RaUser = next();
        else if (arg == "--ra-token") opts.RaToken = next();
        else if (arg == "--sync-backoff") opts.SyncBackoffMs = std::max(1, atoi(next().c_str())) * 1000;
        else if (arg == "--pretend-wide-tiles")
        {
            opts.PretendWideOneIn = std::max(1, atoi(next().c_str()));
        }
        else if (arg == "-h" || arg == "--help") { Usage(); exit(0); }
        else if (arg[0] == '-') { fprintf(stderr, "unknown option %s\n", arg.c_str()); return false; }
        else opts.RomPath = arg;
    }
    if (opts.RaUser.empty() != opts.RaToken.empty())
    {
        fprintf(stderr, "--ra-user and --ra-token go together\n");
        return false;
    }
    // as the app's LuaBloomRequests, which drops a request for none of them
    opts.Bloom = bloom.IsOff() ? std::nullopt : std::optional<Frontend::Bloom>(bloom);
    // a --layout is the screens together, unless --detach asks for them detached
    if (layoutGiven && !detachGiven)
        opts.SettingOverrides.emplace_back("desktop_screens", picojson::value(std::string("together")));
    // the library's folders for the run, in place of the saved ones
    if (!opts.RomFolders.empty())
    {
        picojson::array folders;
        for (const std::string& folder : opts.RomFolders)
            folders.emplace_back(Frontend::Library::NormalizePath(folder));
        opts.SettingOverrides.emplace_back("rom_search_dirs", picojson::value(folders));
    }
    return true;
}

// the app's "Show script drawings in save state pictures" (video_lua_drawings_in_state_pictures, off by default), which also has them in
// --screenshot and the F12 screenshots here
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

// the screens' look from the settings, with the app's keys and defaults. The app took its DS screen colors switch out and reads it as off
// whatever is stored; here it's a setting of its own still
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

// the options that are settings, from the settings (with the command line's overrides in them). The desktop's defaults stay the test
// frontend's (Compute at 4x, no hi-res capture, no JIT), not the app's
void ApplySettings(Options& opts, const Frontend::Settings& settings)
{
    std::string renderer = settings.GetString("video_renderer", "compute");
    opts.Renderer = renderer == "software" ? RendererType::Software : renderer == "opengl" ? RendererType::OpenGL : RendererType::Compute;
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

// frame_pacing_vsync as the run has it: a hidden run's window shows nothing to pace to and an unthrottled one is a benchmark, so both swap
// with interval 0 and leave the frames unpaced, as before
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

// the command line as the shared code's settings (EmulatorConfiguration, which MelonInstance::updateRenderer applies), for the renderer and
// scale the run has now. what has no setting in the app goes through the switches (Switches) instead
std::shared_ptr<MelonDSAndroid::EmulatorConfiguration> MakeConfiguration(const Options& opts, RendererType renderer, int scale)
{
    using namespace MelonDSAndroid;
    static char empty[] = "";
    auto config = std::make_shared<EmulatorConfiguration>();
    config->userInternalFirmwareAndBios = false;
    config->dsBios7Path = config->dsBios9Path = config->dsFirmwarePath = empty;
    config->dsiBios7Path = config->dsiBios9Path = config->dsiFirmwarePath = config->dsiNandPath = empty;
    config->internalFilesDir = empty;
    config->fastForwardSpeedMultiplier = opts.FastForwardSpeed > 0 ? opts.FastForwardSpeed : -1.0f;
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

// what the app's debug builds read from the debug.melonade.* switches (DebugProperties::apply), from the command line: the core's switches
// are applied to [nds] (as DebugProperties::apply does, after the instance reset the console and before the game starts), and the ones
// over the settings come back for MelonInstance::setDebugOverrides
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
    // MelonInstance's load backs up the state before and goes back to it if the load fails partway. The save it holds is only taken
    // into memory (SaveManager::SyncFromState), so the .sav on disk stays as it is until the game saves again
    Savestate state(const_cast<u8*>(data.data()), (u32)data.size(), false);
    bool loaded = emu.loadState(&state);
    if (!loaded)
    {
        // a state without the RetroAchievements section MelonInstance::saveState writes first (the app's and this frontend's states have
        // it), as the desktop saved them before the shared code: the core's part alone. Only then: a state that has the section failed in
        // its core part, and loadState already put the game back as it was, which a second try would undo. The core doesn't stop at the
        // first error either, so this load gets a backup of its own to go back to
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

// a slot's state, as the app writes one: the file only opened once the state is made, so a failed save keeps the slot's old state (and
// through a temporary file here, so a failed write does too)
bool SaveStateToPath(MelonDSAndroid::MelonInstance& emu, const fs::path& path)
{
    Savestate state;
    if (state.Error || !emu.saveState(&state) || state.Error)
    {
        fprintf(stderr, "can't make a savestate\n");
        return false;
    }
    fs::path temp = path;
    temp += ".tmp";
    bool ok;
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        ok = out && out.write((const char*)state.Buffer(), state.Length()) && out.flush();
    }
    std::error_code ec;
    if (ok)
        fs::rename(temp, path, ec);
    if (!ok || ec)
    {
        fs::remove(temp, ec);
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

// Frame pacing's present (the app's presentFrame and FrameRenderCoordinator): a paced frame is due a fixed offset after a vsync, and half a
// refresh of tolerance takes that offset and any phase error in
constexpr int64_t PRESENT_DUE_TOLERANCE_REFRESH_DENOMINATOR = 2;
// the longest the UI thread waits for the next vsync before it does a pass the old way
constexpr int PRESENT_VSYNC_TIMEOUT_MS = 50;
// the menus' pace when nothing else paces them: about 60 per second
constexpr int64_t UI_FRAME_NS = 16666667;
// the WideMelon camera: the pinch a mouse wheel notch stands for (a modest step; the hotkey's steps are 0.25 zoom), and how far the left stick
// has to be pushed to count as the player moving (the app's LEFT_STICK_MOVE_THRESHOLD)
constexpr float CAMERA_WHEEL_PINCH = 1.08f;
constexpr float CAMERA_LEFT_STICK_MOVE_THRESHOLD = 0.3f;

// the vsync a pass of the UI thread presents for: its time and the refresh period, when the vsync thread gave one (On)
struct PresentVsync
{
    bool On = false;
    int64_t Ns = 0, PeriodNs = 0;
};

// the app's RenderStatistics: the mean time a present takes (the menus built, the windows drawn and swapped, as the app's includes
// eglSwapBuffers), over about the last 60, for the deadline of the wait for a frame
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

// The frame to show or read on the UI thread, ready for its context the way the app's presentFrame (MelonDSAndroidJNI.cpp) makes it: its
// last present fence dropped and a GPU wait on its render fence queued. ReleaseFrame() puts a new present fence on it after the draw or read,
// which the emulator thread waits on before it renders into the frame again. With frame pacing, the newest frame due on the vsync at
// [vsyncNs] (within [dueToleranceNs]) or the previous one again, waiting until [deadline] only while [upcomingDueNs] (the frame being
// emulated) can still be due on it; without (all 0), the newest frame
Frame* AcquireFrame(MelonDSAndroid::MelonInstance& emu, std::optional<std::chrono::steady_clock::time_point> deadline, int64_t vsyncNs = 0,
    int64_t dueToleranceNs = 0, int64_t upcomingDueNs = 0)
{
    Frame* frame = emu.getPresentationFrame(deadline, vsyncNs, dueToleranceNs, upcomingDueNs);
    if (!frame || !frame->frameTexture)
        return nullptr;
    return frame;
}

// FrameQueue::isDue, which is private there: whether a frame due at [dueNs] (0: unpaced) is presented on the vsync at [vsyncNs], so a present
// waits for the frame being emulated only when it can be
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

// a frame's depth camera (Frame::depthProjection and the rest, as FrameView has them) as JSON members, for --camera-shown and
// --depth-raw: whether the frame has depth, whether the camera is valid, the projection's 16 floats column-major and the viewport's
// left, top, width and height. %.9g gives a float back exactly
void PrintDepthCamera(FILE* file, bool hasDepth, bool valid, const std::array<float, 16>& proj, const std::array<float, 4>& viewport)
{
    fprintf(file, "\"depth\":%d,\"valid\":%d,\"proj\":[", hasDepth ? 1 : 0, valid ? 1 : 0);
    for (int i = 0; i < 16; i++)
        fprintf(file, "%s%.9g", i ? "," : "", proj[i]);
    fprintf(file, "],\"vp\":[%.9g,%.9g,%.9g,%.9g]", viewport[0], viewport[1], viewport[2], viewport[3]);
}

// --depth-shot: [frame]'s top screen depth (GLCompositor::RenderDepth's 24-bit values and flags) into a grayscale PNG at [path], the 3D
// from near (dark) to far (light) over the range it covers, 2D on top black and transparent 3D white, and its stats printed: how many
// distinct depth values the 3D has, and how many of them the old 16-bit depth could tell apart. With [rawPath] (--depth-raw) the texture
// as it is too, top row first, for scripts; an empty [path] writes only that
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

// --camera-dump: the 3D scene the core latched last (GPU3D::CameraLog), as a JSON line into [file], once per swap: the frame, the
// scene's polygons, every projection matrix (raw 20.12) and viewport (x0, y0, x1, y1, width, height) they were built under with their
// polygon counts, the polygons past the table's room, and which of those the core picked for the depth (-1 none) and whether it's valid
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

// --list-textures: the textures of the frame the OpenGL renderer drew last, a line each into [file]: the emulated frame, the content
// hash, TexParam (but its repeat, flip and transform bits) and TexPalette, the format and size, how many polygons used it and how many
// of them were translucent, the first one's alpha and polygon ID, their box in the frame's 3D pixels, and whether it was hidden, a light,
// UI or a focus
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

// The exe is a GUI program, so it has no console of its own. Started from one (PowerShell, cmd, bash) it writes there: to the handles it
// was given when they're redirected or piped (a file, mintty's pipe), else to the parent's console, attached. A double-clicked exe has
// neither, and its output goes nowhere, as before. True when it attached; [outConsole] and [errConsole] say which streams it reopened
// to that console (a redirected one keeps its file or pipe)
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

// A run to play (not a test, nor --help): the parent's console attached above goes again, so Ctrl+C typed there, or the console closing,
// can't end the game (PowerShell doesn't wait for a GUI program, so its prompt is back and takes keys meanwhile). What's printed from here
// on to the console goes nowhere, as for a double-clicked exe; a redirected stream (a file, a pipe) keeps going there, also when the other
// one was the console (game.nds > log.txt)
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
    // Windows 11 slows down processes whose window isn't in front (EcoQoS) and ignores their timer
    // requests, which costs 2/3 of the frame rate: opt out of both, then ask for 1 ms sleeps for
    // the frame pacing instead of the default 15.6 ms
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
    // per-monitor DPI aware (v2): windows are sized in real pixels on every monitor, and Windows doesn't blur them up on a scaled one.
    // A window keeps its size in pixels when it moves to a monitor with another scale
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    // the windows' close buttons are handled as events (the main window quits, the second one goes back to together)
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    // the controllers' face buttons by position (the input mapping's face layout decides where the DS's A is), Nintendo pads too
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    // a hidden window never has the focus, and its virtual pad (--virtual-pad) has to be heard anyway
    if (opts.Hidden)
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0)
    {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    std::string exeDir = ExeDir();
    Frontend::LogFile = fopen((opts.LogPath.empty() ? exeDir + "melonade.log" : opts.LogPath).c_str(), "w");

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
    Frontend::Settings settings;
    settings.Load(profileDir);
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
    // The layout the windows show, as the app picks it (EmulatorViewModel.startObservingLayoutForRom): the run's (--layout), else a Lua
    // script's, else the game's own while one runs (RomConfig.LayoutId), else the settings' (input_layout_id, the app's key), else the app's Default. Before a profile
    // had input_layout_id, the desktop kept its arrangement in desktop_layout, which then still picks it. One that's gone (a game's layout
    // removed from layouts.json) falls through to the next, as the app's falls back to the global layout. A game's layout from --rom-config
    // (layout=ID, or layout=global, the global one whatever the game's own is) is the run's like --layout: a pick then stays in the run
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
        // a Lua script's layout: over the game's (--rom-config layout= too, which stands in for it) and the settings', under the run's
        // --layout; a layout the player picks by hand ends it, as the app's LuaLayoutRequests has it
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
    for (const fs::path& db : {Frontend::PathFromUtf8(exeDir) / "gamecontrollerdb.txt", profileDir / "gamecontrollerdb.txt"})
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

    // the emulator thread's context, in the UI one's share group (frame textures and fences), on a hidden window of its own with the same
    // pixel format, so the two threads never share a window's device context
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

    std::string cacheDir = opts.CacheDir.empty() ? exeDir + "cache" : opts.CacheDir;
    std::error_code ec;
    fs::create_directories(cacheDir, ec);
    OpenGL::SetShaderCachePath(cacheDir + "/compute_programs.bin");

    // What the shared code needs from this frontend (FrontendContext.h), before an instance is made
    auto messenger = std::make_shared<Frontend::DesktopEventMessenger>();
    MelonDSAndroid::frontendContext.internalFilesDir = exeDir;
    MelonDSAndroid::frontendContext.eventMessenger = messenger;
    MelonDSAndroid::RetroAchievements::RetroAchievementsManager::EventMessenger = messenger;
    // GPU::OutputCapDeband, which MelonInstance sets before each frame from what the presenter says (once it held for 30 frames, as on the
    // phone): the deband setting, or --set OutputCapDeband (and --at) on top of it. Sent again after each present (sendPresentation)
    std::atomic_bool forcedOutputDeband = SetValue(opts.Sets, "OutputCapDeband", 0) != 0;
    MelonDSAndroid::setOutputDeband(forcedOutputDeband || presenter.DebandsOutput());

    // the game library (library.db in the profile), its scan on a worker thread once the library is first shown
    Frontend::Library library;
    library.PostToUi = [&](std::function<void()> task) { messenger->Post(std::move(task)); };
    library.SetFolders(settings.GetStringList("rom_search_dirs"), settings.IsOverridden("rom_search_dirs"));
    library.PretendTitleArt = opts.PretendTitleArt;
    library.PretendWideOneIn = opts.PretendWideOneIn;
    // the badges and game icons the menus' popups, indicators and achievement list show (achievements/BadgeCache.h), in the media
    // folder, so Clear downloaded art forgets them too; opened once RetroAchievements is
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
        // the key: the command line's for the run, else the one saved (DPAPI, settings.json's desktop_ra_web_api_key)
        std::string key = opts.RaWebApiKey;
        if (key.empty())
        {
            std::string stored = settings.GetString("desktop_ra_web_api_key", "");
            if (!stored.empty() && !Frontend::UnprotectSecret(stored, key))
                fprintf(stderr, "metadata: the saved Web API key can't be read (another Windows account's?); it's ignored\n");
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

    // The game running now (none on the start screen). The command line's ROM is booted with its --state, --at, --press, --touch and --gba;
    // a game opened from the menus gets none of those
    MelonDSAndroid::MelonInstance* emu = nullptr;
    std::string romPath;
    bool commandLineGame = false;
    Frontend::SaveSlots slots;

    // The input the UI thread reads, which the emulator thread applies before each frame along with --press, so scripted runs are frame exact
    // (the input mapping's DS buttons, Input::GameMask)
    std::atomic<u32> keyMask = 0;
    std::atomic_bool stopRequested = false; // the core asked to stop (SignalStop)
    std::atomic_bool stateFailed = false;   // an --at state load failed: the run stops
    std::atomic_bool startFailed = false;   // the --state didn't load: nothing ran
    // the game started in RetroAchievements hardcore (Achievements::WouldStartHardcore as it boots): set by the UI thread before the
    // emulator thread starts, read there until its session has begun (BeginSession runs after the thread started)
    std::atomic_bool bootHardcore = false;
    std::atomic<u32> currentFrame = 0;
    // UI frames while no game frame runs (the start screen, a menu over the paused game), which --frames counts too
    std::atomic<u32> uiFrames = 0;
    bool touching = false, paused = false, running = true;
    // the right stick's touch cursor is tapping; fast forward held and toggled (the input mapping's)
    bool padTouching = false, ffHold = false, ffToggle = false;
    // the windows want drawing again (a layout, fit or filter change)
    bool redraw = false;
    // fast forward on when it's held or toggled and the game runs with no menu over it, at fast_forward_speed_multiplier; set once the
    // menus are there
    std::function<void()> updateFastForward = [] {};
    // where the bottom screen is in the drawable of the window that shows it, for --touch on the emulator thread: as planned for the
    // first frame (from the run's top screen size), then as each present drew it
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

    // The WideMelon camera, as the app's EmulatorActivity and EmulatorViewModel wire it (UI thread, which presents): the booted game's
    // launch (WidescreenLaunch) and the width it's shown at, the camera session (one per boot), the zoom it starts at, the render width and
    // margin last sent to the core and the last window presented (for window shots); what the scripts ask of it comes from luaSession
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
    // the zoom a Wide camera zoom press picked: the camera starts there next time, and the game's settings remember it (the app's
    // onWideCameraZoomPicked); one from an earlier session is dropped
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
    // the core renders as wide as the camera's player zoom needs (the app's onWideCameraRenderZoomNeeded and startObservingWideViewWidth);
    // setWideView takes it from any thread and applies it before the next frame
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
    // The game's Lua scripts (lua/LuaSession.h): set up at each boot, their requests from the messenger routed to its arbiters here, on the
    // UI thread, and what those pick applied through its Hooks (set once the menus are there, below)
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
    // a new session for the game booting with [game]'s settings (--rom-config's on them): its widescreen and camera as the app's
    // getWidescreenLaunch resolves them, with the command line's flags over them for the run, and the width and margin the core starts at
    // (opts.WideWidth and WideMargin, which MakeConfiguration hands it)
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

    messenger->OnStop = [&](Platform::StopReason)
    {
        stopRequested = true;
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
        if (!stored.empty() && !Frontend::UnprotectSecret(stored, config.Token))
            fprintf(stderr, "ra: the saved login can't be read (another Windows account's?); logged out\n");
        config.RunUserName = opts.RaUser;
        config.RunToken = opts.RaToken;
        config.HardcoreRun = opts.RaHardcore;
        config.RichPresence = settings.GetBool("ra_rich_presence", true);
        Frontend::Achievements::Hooks hooks;
        hooks.PostToUi = [&](std::function<void()> task) { messenger->Post(std::move(task)); };
        hooks.PostToEmulator = [&](std::function<void()> task) { emuThread.Post([task](MelonDSAndroid::MelonInstance&) { task(); }); };
        hooks.SaveToken = [&](const std::string& userName, const std::string& token)
        {
            std::string protectedToken = Frontend::ProtectSecret(token);
            settings.SetStored("ra_username", picojson::value(userName));
            if (protectedToken.empty())
                fprintf(stderr, "ra: Windows couldn't encrypt the login; it's kept for this run only\n");
            else
                settings.SetStored("desktop_ra_token", picojson::value(protectedToken));
            settings.Save();
            printf("settings: ra_username = %s, desktop_ra_token = (encrypted)\n", userName.c_str());
        };
        hooks.ClearToken = [&]
        {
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
    // Frame pacing as the run has it (FramePacingOn, frame_pacing_buffer): the vsync thread on the main window's monitor, the main window's
    // swap interval and the emulator thread's pacing, at the start and when the settings change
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
        // as LuaEngine::wantsDepth: the depth of field, the shading, the sun shadows, the haze, a 3D-only glow and the lights read the depth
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
    // hardcore now, on any thread: the session's once it has begun, before that what the game booted with (the two agree, see
    // Achievements::WouldStartHardcore)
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

        // the keys held this frame, all of them sent every frame (the instance's pressKey and releaseKey), as the desktop set the whole mask
        // before the shared code: a reset (Ctrl+R, --at reset) releases every key in the core and a state load brings its own, behind the
        // instance's back, so sending only the changes would leave a key held through them released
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

    // --touch's rect again, after anything that moves the bottom screen: a present (a new frame shape), a window resize, a hotkey (F9,
    // F1, F2, F10), so a touch right after one uses the right window and rect. Stored even when the screen isn't shown (W 0: no touch)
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
    // a layout picked while playing (F2, the pause menu): stored where the one in use came from, so the run's --layout stays the run's
    // (never written), a game with its own layout gets this one as its own, and otherwise it's the settings' global layout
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

    // The scripts a boot runs, as the app's EmulatorViewModel.launchRom picks them: the command line's --lua-script files for its game
    // (with the first one's folder for require and melon.image.load, and --lua-option's values), else the game's enabled scripts from its
    // linked folder, after its script list is brought in step with the folder and stored if that changed (getSyncedLuaScripts)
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

    // Boots [path] (UTF-8): the instance made and its ROM loaded with its save, then the emulator thread started. The command line's
    // game (commandLine) also gets its --gba, --state, --at, --press and --touch. False, with the reason on stderr, when the ROM doesn't load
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
        // the camera off, its session over (a pick or a resize still on its way is dropped), and the scripts' requests with it
        wideSession++;
        camera.SetState({wideSession, std::nullopt, 1.f});
        lastWideWindow.reset();
        cameraDragging = false;
        input.RightStickMovesCursor = true;
        windows.UpdateTitles("");
        gameLayoutId.clear();
        gameRunLayoutId.reset();
        applyLayout();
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
    // [romFile]: the file to load, when it isn't [path] itself (a zip or 7z's ROM, unpacked); [path] names the game (its save, slots,
    // last-played time). A zip or 7z given without one is unpacked here
    // why the last boot failed, in words for a toast, when there's more to say than "Couldn't open" (a DSi boot without its files)
    std::string bootError;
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

        // The game's own settings (library.db, by its RetroAchievements hash: from the library, or read from the ROM for a game outside
        // it), with --rom-config's on top: the console here, the GBA slot below. The command line beats them: --rom-config console=, then
        // --console (console_type given for the run), then a DSiWare title's DSi (the app's RomConfig.forDsiWareTitle), then the game's own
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
        // its own layout while it runs (the run's --layout still over it)
        // the stored one, and --rom-config's for the run apart from it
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

        // The console, as before the shared code: FreeBIOS and a generated firmware unless --bios says otherwise
        std::unique_ptr<NDSArgs> args;
        if (opts.ConsoleType == 1)
        {
            // a DSi, as the app boots one (EmulatorArgsBuilder): its BIOS, firmware and NAND from the DSi folder, the DS BIOS from the DS one
            if (opts.DsiBiosDir.empty() || !settings.GetBool("use_custom_bios", false) || settings.GetString("bios_dir", "").empty())
            {
                fprintf(stderr, "DSi mode needs the custom BIOS on, with the DS BIOS folder and the DSi BIOS folder (bios9.bin, bios7.bin, "
                    "firmware.bin, nand.bin) set\n");
                bootError = "DSi mode needs the custom BIOS and the DSi BIOS folder (Settings > Emulation)";
                return false;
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
                return false;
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
            return false;
        if (!haveFirmware)
            args->Firmware = Firmware(0);
        if (!haveFirmware && opts.BootScreen)
        {
            fprintf(stderr, "--boot-screen needs the official BIOS and firmware (--bios)\n");
            opts.BootScreen = false;
        }

        // GPU::Comp1x: the presenter draws a screen at 1x only with no filter, deband or Lua effect, as the app's surfaces tell the emulator
        // after presenting; set before the first frame here, so a run's frames don't depend on when the UI thread first presents
        MelonDSAndroid::setHalvesAt1xSupported(presenter.CanDrawHalvesAt1x(windows.SurfaceCount()));
        auto instance = std::make_unique<MelonDSAndroid::MelonInstance>(0, MakeConfiguration(opts, renderer, scale), std::move(args),
            std::make_shared<Net>(), std::make_unique<MelonDSAndroid::ScreenshotRenderer>(screenshotBuffer.data()), opts.ConsoleType);
        instance->setDebugOverrides(ApplySwitches(opts, *instance->getNds()));

        // the save: --sav for the command line's game only; otherwise the one next to the ROM, or in a test run (a temporary profile) a
        // copy of it in the profile, so a test never writes a real save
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
            return false;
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

    // The menus. They draw into the main window after the game, only when a screen, toast, the keyboard or a RetroAchievements popup or
    // indicator is up (uiBuilt)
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

    // what the scripts' arbiters pick, applied as the app's EmulatorActivity applies it. A screen effect given for the run (--tilt-shift,
    // --bloom and --haze, --dof, --shade, --sun) wins over the scripts' one of that kind, so a test shows what it asked for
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
        std::string stored = Frontend::ProtectSecret(key);
        if (stored.empty())
        {
            ui.Toast("Windows couldn't encrypt the key; it's used for this run only");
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
        // the state on the emulator thread (between frames, the game paused under the menu), then the slot's screenshot here from the
        // frame it's at, which is the newest one the emulator pushed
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
    // the main window closed, or SDL_QUIT (Ctrl+C in the console, a test harness): a hidden run quits without asking, as it can't show
    // the question and would never quit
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
    // a game from the menus: [file] is the ROM to load (a zip or 7z's, unpacked), or empty with [error] when it couldn't be
    // a game from the menus that's being unpacked: no other one starts meanwhile
    bool menuBooting = false;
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
    // UI thread, after each present and when the screens' look changes: what the windows can show, for the emulator's next frame, as the
    // app's FrameRenderCoordinator sends it after its surfaces drew. The output need only with --output-cap, so the frame keeps the
    // internal scale in every other run (the scripted renderer comparisons)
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
            RendererType requested = r == "software" ? RendererType::Software : r == "opengl" ? RendererType::OpenGL : RendererType::Compute;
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
                // the top screen's render size and the guard band in it too (left, right, top, bottom), as the guard follows the sun's requests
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

    // the input mapping's hotkeys (F1 swap, F9 detach, F11 fullscreen, F12 screenshot, Esc the pause menu, Tab fast forward, ... by
    // default; Input.cpp has the tables)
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
            fs::create_directories(exeDir + "screenshots", ec);
            char name[64];
            snprintf(name, sizeof(name), "screenshots/frame%06u.bmp", currentFrame.load());
            screenshot(exeDir + name);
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
            // the pointer moved there first: the menus (ImGui) take a click where the mouse last moved, and a hidden window has no
            // mouse position of its own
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
    // frame pacing's present: the vsyncs passed so far, the last one presented on, and the present's time; for the summary, the passes on
    // a vsync and the vsyncs that went by while a pass was still busy
    uint64_t presentVsyncCount = 0;
    uint64_t presentVsyncPasses = 0, presentVsyncsMissed = 0;
    int64_t lastPresentVsyncNs = 0;
    RenderTimeMean renderTime;
    // the sequence of the frame the frame queue handed out last, to tell a new one from the previous one again
    u64 acquiredSequence = 0;
    // the next vsync of the main window's monitor after the last pass's, while the vsync thread gives them (none for a while: a pass the
    // old way, so the loop never waits on a display that stopped)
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
    // the DS's D-pad as the camera was last told it (the app's MelonTouchHandler sends it the directions), and where the mouse was last
    // (window points, its window), which a wheel step zooms at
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
    // whether the camera takes the mouse at x,y of [windowId]: it's on, the game runs with no menu over it, and the point is on the DS top
    // screen's picture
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
            // "press a button" in the input setup takes every key, button and stick first
            // the device each press comes from, menus or game, for the input setup's first page
            if (ev.type == SDL_KEYDOWN && !ev.key.repeat)
                input.NoteDevice(Frontend::Input::kKeyboard);
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN)
                input.NoteDevice(ev.cbutton.which);
            else if (ev.type == SDL_CONTROLLERAXISMOTION && std::abs(ev.caxis.value) > Frontend::kStickDeadZone)
                input.NoteDevice(ev.caxis.which);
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
                // with the camera on, the right stick's click switches the stick between the camera and the touch cursor, and goes
                // nowhere else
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
        // the camera's sticks (the right one while it's the camera's, the left one as the player moving) and the D-pad, not while a menu
        // is over the game (the app's dispatchGenericMotionEvent and MelonTouchHandler)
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

        // the emulator's events (its stop), what the emulator thread waits for (--at shot, --at key), and the menus' queued actions (a
        // game booted or stopped)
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
        if (!running || (emu && emuThread.IsFinished()))
            break;

        // --open, once there's something to open it over; pause/achievements once the game's achievements have loaded (or not), for about
        // ten seconds of frames at most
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

        // Without frame pacing: the newest frame, waiting a little for one when nothing new is queued, drawn once (or again when the window
        // needs it); every time while the menus are up. With it, a pass per vsync as the app's Choreographer callback: the frame due on that
        // vsync, waited for until the next vsync less twice the mean present (none while the game is parked, which sends none), or the
        // previous one again, so a running game's frame goes to every vsync. A swap that waits for the vblank makes the mean a refresh, and
        // then nothing is waited for: each pass presents right after its vsync
        bool uiActive = ui.Active();
        bool gameIdle = !emu || emuThread.IsParked();
        PresentVsync vsync = waitForPresentVsync();
        Frame* frame = nullptr;
        if (emu && vsync.On)
        {
            // FrameQueue::getPresentFrame's wait, with the emulator thread's (EmulatorThread::WaitForFrame says why): only while nothing
            // due was queued and the frame being emulated can still be due on this vsync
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
        // the menus at about 60 per second when nothing else paces the loop (the game paused or not there): paced, the vsyncs closer than
        // that to the last one drawn are left out; otherwise a sleep, unless the swap waits for vsync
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

    // the instance goes on the emulator thread, with its context current; its saves are written as their SaveManagers go. The audio
    // callback lets go of it first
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
