// The command line: the run's options and their parser.
#pragma once

#include <array>
#include <atomic>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "picojson/picojson.h"
#include "types.h"

#include "CoreSettings.h"
#include "LanRun.h"
#include "RewindSettings.h"
#include "RunOptions.h"
#include "ScreenWindows.h"
#include "layout/LayoutModel.h"
#include "render/PresentFrame.h"
#include "render/ScreenRenderer.h"

enum class RendererType { Software, OpenGL, Compute, Vulkan };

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
    std::vector<melonDS::u32> HiddenTextures; // --hide-textures: the content hashes the OpenGL and Vulkan renderers leave out
    std::vector<melonDS::u32> LightTextures;  // --light-textures: the content hashes it flags as lights in the depth (flag 32)
    std::vector<melonDS::u32> UiTextures;     // --ui-textures: the content hashes whose pixels the depth hands over as 2D (flags 1 and 64)
    std::vector<melonDS::u32> FocusTextures;  // --focus-textures: the content hashes whose biggest polygon the depth of field focuses on
    std::string LogPath;
    std::string CacheDir;      // the Compute program cache, next to the exe by default
    RendererType Renderer = RendererType::Compute;
    int Scale = 4;
    // Width and margin the booted game renders at, set at each boot.
    int WideWidth = 256;
    int WideMargin = 0;        // WideMelon camera stage 2: 3D rows above and below the top screen
    // The command line's widescreen options for the run, over the game's settings.
    std::optional<int> WideWidthArg;
    int WideMarginArg = 0;
    std::optional<bool> WideCameraArg;
    std::optional<int> WideCameraMaxArg;
    std::optional<float> WideCameraZoomArg;
    std::optional<MelonDSAndroid::LookBand> WideLook; // --wide-look: what the camera would ask for (MelonInstance::setLookBand)
    int WideShiftX = 0;        // --wide-shift: the view shift (MelonInstance::setDebugViewShift)
    int WideShiftY = 0;
    bool Jit = true;
    bool FastMem = false;      // --fastmem: the JIT with fast memory, which the app always uses
    int LdmDirect = -1;        // debug.melonade.ldmdirect (ARMJIT::SetDirectBlockTransfers), -1 keeps the core's default
    bool BetterPolygons = false;
    bool HighResCoordinates = true;
    bool ColorDither = false;
    // Renderer settings from ApplySettings; the emulator thread's copy is set when a game runs.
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
    int TexUpscale = 0;        // GPU::TexUpscale from desktop_smooth_textures, set as a game boots
    // from the settings, which the emulator thread's copy follows as Toggles does
    Frontend::RewindSettings Rewind;
    Frontend::CoreSettings Core; // the same way
    // the booted game's GBA slot, for the size of its rewind states; set at each boot
    bool HasMemoryExpansion = false;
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
    bool DoubleArm9Arg = false; // --arm9-double, over the games' own settings
    bool DoubleArm9Clock = false; // what the booted game runs with, set at each boot
    // fast_forward_speed_multiplier, 0 for unlimited; the UI thread writes it while the emulator thread reads it (MakeConfiguration)
    std::atomic<float> FastForwardSpeed = 0;
    bool FixedTime = false;    // the RTC starts at FixedDateTime instead of now
    // --fixed-time's start: year, month, day, hour, minute, second
    std::array<int, 6> FixedDateTime = {2026, 1, 1, 12, 0, 0};
    // Frame pacing: the main window waits for vsync; never in a hidden or unthrottled run.
    bool VSync = true;
    bool FrameBuffer = true;
    bool Unthrottled = false;
    bool Audio = true;
    std::string AudioWav;      // --audio-wav: what the audio callback plays, as a WAV
    bool AudioLog = false;     // --audio-log: the ring's fill and the ratio once a second
    std::string AudioTrace;    // --audio-trace: every callback and frame's ring fill, as a CSV
    std::string MicWav;        // --mic-wav: a WAV in place of the recording device
    Frontend::LanOptions Lan;  // --lan-host and --lan-join
    std::string VirtualPad;    // --virtual-pad: an SDL virtual controller for tests
    // Screen look settings from ApplySettings; the presenter keeps its own copy.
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
    // --sun-guard sets the sun's guard band; --sun-guard-sides all applies it to all four sides.
    int SunGuard = 0;
    bool SunGuardOnAllSides = false;
    // Repeatable --lua-script and --lua-option values, for this run only.
    std::vector<std::string> LuaScriptPaths;
    std::map<std::string, std::string> LuaOptions;
    // --output-cap: the windows' output scale need goes to the core (GPU::OutputCap) after each present, as the app's surfaces send theirs
    bool OutputCap = false;
    bool Hidden = false;
    bool DesktopGL = false;    // --desktop-gl: the context a start from Steam gets (GLProfile.h), for tests
    bool GpuSync = false;      // glFinish after each frame, so the work time includes the GPU's
    bool GameState = false;    // print the app's game state scene (app/src/main/cpp/gamestate) when it changes
    bool WideBattles = true;   // the app's WideMelon Gen 4 battles (GameState::applyWideBattle), with --wide on gl/compute
    bool WideField = true;     // the field edge carry on the Pokemon overworld (GameState::updateWideField), with --wide on gl/compute
    int WindowScale = 2;
    melonDS::u32 Frames = 0;            // 0 runs until the window is closed
    std::vector<std::string> Sets;
    bool WideDrops = false;    // the WIDEDROPS log line (GPU3D::SetWideDropLogging)
    std::string StatePath;     // a savestate (.mln/.ml1...) loaded after the reset
    using Press = Frontend::KeyPress;
    std::vector<Press> Presses; // --press: keys held over frame ranges, for scripted runs
    struct At { melonDS::u32 Frame; std::string Action; };
    std::vector<At> Ats;       // --at: a reset, a state load or save, a switch change or a hotkey before a frame
    // --touch: the mouse held at a point of the window that shows the bottom screen over frame ranges, for scripted runs
    struct Touch { melonDS::u32 From, To; float X, Y; };
    std::vector<Touch> Touches;

    std::string ProfileDir;    // --profile; see Frontend::ResolveProfileDir
    // Command-line settings for this run only, never written; ApplySettings fills the rest.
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
    // the metadata sync (MetadataSync.h): --no-sync, --sync-now, the test servers, and a Web API key for the run only
    bool NoSync = false, SyncNow = false;
    std::string MetadataBaseUrl, ThumbnailsBaseUrl, DatUrl, GbaThumbnailsBaseUrl, GbaDatUrl, RaWebApiKey;
    int SyncBackoffMs = 0;     // --sync-backoff S: the first wait after a sync stopped early (tests; a minute otherwise)
    // RetroAchievements options for this run only: --no-ra, --ra-hardcore, --ra-host, --ra-user and --ra-token.
    bool NoRa = false;
    std::optional<bool> RaHardcore;
    std::string RaHost, RaUser, RaToken;
};

void Usage();
bool ParseArgs(int argc, char** argv, Options& opts);
