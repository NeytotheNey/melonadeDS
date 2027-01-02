// The game that runs now: its instance, its boot and stop, its layout picks and its WideMelon camera; UI thread unless a member says so.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <SDL.h>

#include "types.h"

#include "CommandLine.h"
#include "DebugDumps.h"
#include "EmulatorThread.h"
#include "FirmwareStore.h"
#include "Library.h"
#include "PlayTime.h"
#include "RomConfig.h"
#include "SaveBackups.h"
#include "SaveSlots.h"
#include "camera/GbaExpand.h"
#include "camera/WideCameraController.h"
#include "camera/WidescreenLaunch.h"

struct Frame;
namespace MelonDSAndroid { class EmulatorCore; class GbaCore; class LuaHost; class MelonInstance; }
namespace melonDS { class Net; struct NDSArgs; }

namespace Frontend
{

class Achievements;
class AudioOutput;
class DesktopEventMessenger;
class Input;
class Layouts;
class LuaSession;
class MetadataSync;
class Presenter;
class ScreenWindows;
class Settings;
struct LayoutChoice;
struct LuaLaunch;

// the recent games in the settings (desktop_recent_roms), newest first
std::vector<std::string> RecentRoms(const Settings& settings);

// what the emulator thread shows in the title, once a second
struct TitleStats
{
    std::mutex Lock;
    FrameStats Second;
    RendererType Renderer = RendererType::Software;
    int Scale = 1;
};

// what stands where a DS game's renderer does, in the title, the menus and the summary
constexpr const char* GBA_CORE_NAME = "mGBA";

// Returns the frame to show or read, with fences set up as the app's presentFrame does.
Frame* AcquireFrame(MelonDSAndroid::EmulatorCore& emu, std::optional<std::chrono::steady_clock::time_point> deadline, int64_t vsyncNs = 0,
    int64_t dueToleranceNs = 0, int64_t upcomingDueNs = 0);
void PrepareFrame(Frame* frame);
void ReleaseFrame(Frame* frame);

class GameSession
{
public:
    enum class LayoutFrom { Run, Script, Game, Global, Default };
    // Layout priority: run's --layout, Lua script's, game's own, settings', then Default; a missing one falls through.
    struct LayoutPicks
    {
        const LayoutChoice* RunLayout = nullptr;
        // its id too, to find it again after layouts.json changes (the layout editor, the list's copy and delete rebuild the list)
        std::string RunLayoutId;
        std::string GameLayoutId;
        std::optional<std::string> GameRunLayoutId;
        // the layout a Lua script holds (LuaSession's LuaLayoutRequests), none for the player's
        std::optional<std::string> LuaLayoutId;
    };
    // [withScript] false: the player's layout, as a pick of theirs would change it; static, as the windows need it before the session is made
    static const LayoutChoice& ResolveLayout(const LayoutPicks& picks, const Layouts& layouts, const Settings& settings, LayoutFrom* from,
        bool withScript = true);

    // main()'s objects, which all outlive the session; [callbacks] are the emulator thread's for each boot
    GameSession(Options& opts, Settings& settings, Layouts& layouts, Library& library, ScreenWindows& windows, Presenter& presenter,
        AudioOutput& audio, Input& input, EmulatorThread& emuThread, Achievements& achievements, LuaSession& luaSession, MetadataSync& metadata,
        DesktopEventMessenger& messenger, const std::filesystem::path& profileDir, bool temporaryProfile, SDL_Window* emuWindow,
        SDL_GLContext emuContext, const EmulatorThread::Callbacks& callbacks, LayoutPicks picks);

    // Why the game at [path] (UTF-8) can't start beside the other files of its folder, for a toast; empty when it can.
    std::string SaveClashOf(const std::string& path, bool commandLine) const;
    // Boots [path] (UTF-8, it names the save and slots) from [romFile] if set, false on failure; the command line's game gets --state and --at
    bool Boot(const std::string& path, bool commandLine, std::string romFile = "");
    // Boots the player's own DS or DSi firmware without a game; no save, slot, cheat, play time or recent entry goes with it. False on failure
    bool BootFirmware(bool isDsi);
    void Stop();
    const LayoutChoice& ResolveLayout(LayoutFrom* from, bool withScript = true) const
    {
        return ResolveLayout(Picks, layouts, settings, from, withScript);
    }
    // A layout picked while playing is stored where the active one came from; --layout stays run-only.
    void PickLayout(const std::string& id);
    // The running game's own key mapping, a MappingSet's id, or empty for Default; --rom-config's comes first and stays in the run.
    std::string KeyMapping() const;
    // stores it in the game's settings, to play once the menus close; false when it couldn't be stored
    bool PickKeyMapping(const std::string& id);
    // the input takes it, with nothing held across a change: at a boot and when the menus close
    void ApplyKeyMapping();
    // the windows on the layout ResolveLayout picks now
    void ApplyLayout();
    // Recompute --touch's rect after anything that moves the bottom screen.
    void RefreshTouchRect();
    // emulator thread: a new configuration for the renderer and scale (applied at the next frame), and the renderer line printed after it
    void UpdateConfiguration(MelonDSAndroid::MelonInstance& instance);
    // UI thread: [command] on the emulator thread between frames in a DS game; dropped without one, so nothing may wait for it
    void PostDs(std::function<void(MelonDSAndroid::MelonInstance&)> command);
    // UI thread: the rewind settings for the running game and the next ones
    void SetRewind(const RewindSettings& rewind);
    // Emulator thread: back to the rewind state of [frame]; a GBA game's save gets a backup, as after a state load
    bool LoadRewind(MelonDSAndroid::EmulatorCore& core, int frame);
    // each pass: a game that booted in hardcore and fell back to softcore keeps rewind states from then on
    void StartRewindAfterHardcore();
    // Emulator thread: a savestate file into the running game, and its save's backup if that's on
    bool LoadState(MelonDSAndroid::EmulatorCore& core, const std::string& file);
    // Emulator thread: the running game's state to [file]; a failure keeps the state that was there
    bool SaveState(MelonDSAndroid::EmulatorCore& core, const std::filesystem::path& file);
    // Emulator thread, right after a state load and before the game runs on, so the save's writer is idle; a failed backup is only logged
    void BackUpAfterStateLoad(MelonDSAndroid::EmulatorCore& core);
    // the save backup settings as they are now, for the emulator thread's state loads: at each boot and change
    void ApplySaveBackupSettings();
    // UI thread: the "Backups to keep per game" setting
    int SaveBackupsToKeep() const;
    // the .sav of the game at [path] (UTF-8), without the command line's --sav
    std::string SavePathOf(const std::string& path) const;
    // each present: EXPAND's view takes the shape of the window
    void FollowWindowShape();
    // each pass of the main loop: the play time, on while the game runs unpaused
    void UpdatePlayTime() { PlayTime.Update(Emu && !emuThread.IsParked()); }
    // the running game's last play time, stored without waiting
    void EndPlayTime() { PlayTime.Stop(); }
    // Hardcore state on any thread: the session's once begun, else what the game booted with.
    bool HardcoreNow();
    // UI thread: a multiplayer session or online play is on, which fast forward, a rewind or a state load would break
    bool IsPlayingWithOthers() const;
    // UI thread, before anything waits for the emulator thread: a frame that waits for a paused player only ends with the session
    void LeaveMultiplayer();

    // Any thread: something the game saved, in its save or the firmware, is about to be written
    bool AreSavesPending();
    // UI thread: the file of a save whose last write failed (UTF-8), empty when there is none
    std::string FailedSavePath() const;
    // Any thread: whether what the game saved in the firmware reached its file
    FirmwareStore::Result FirmwareResult() { return FirmwareChanges.LastResult(); }
    // UI thread: calls [then] there once the game has finished a save it's in the middle of; a later call takes the place of one that waits, and the game's stop drops it.
    void AfterSave(std::function<void()> then);
    // UI thread, before the game ends: pauses it at once and writes what it saved; false when that failed, and the game goes on
    bool WriteSaves();
    // UI thread, once the emulator thread ended without Stop: what the game changed in the firmware is written
    void CloseFirmware() { FirmwareChanges.Close(); }

    // The game running now (none on the start screen); only the command line's ROM gets --state, --at and the like.
    MelonDSAndroid::EmulatorCore* Emu = nullptr;
    // Emu in a DS game, null for a GBA game's core; it changes only while no emulator thread runs, so that thread may read it too
    MelonDSAndroid::MelonInstance* Ds = nullptr;
    // the same for a GBA game, null in a DS game
    MelonDSAndroid::GbaCore* Gba = nullptr;
    std::string RomPath;
    bool CommandLineGame = false;
    // set before the emulator thread starts: BootFirmware's runs now, so Emu has no game
    bool IsFirmware = false;
    SaveSlots Slots;
    // Input the emulator thread applies before each frame, so scripted runs are frame exact.
    std::atomic<melonDS::u32> KeyMask = 0;
    std::atomic_bool StopRequested = false; // the core asked to stop (SignalStop)
    std::atomic_bool StateFailed = false;   // an --at state load failed: the run stops
    std::atomic_bool StartFailed = false;   // the --state didn't load: nothing ran
    // Set by the UI thread before the emulator thread starts; read there until BeginSession runs.
    std::atomic_bool BootHardcore = false;
    std::atomic<melonDS::u32> CurrentFrame = 0;
    bool Touching = false, Paused = false;
    // the right stick's touch cursor is tapping; fast forward toggled (the input mapping's)
    bool PadTouching = false, FfToggle = false;
    // Fast forward on while held or toggled with no menu up, at fast_forward_speed_multiplier.
    std::function<void()> UpdateFastForward = [] {};
    // Bottom screen rect in its window's drawable, for --touch on the emulator thread.
    std::mutex TouchLock;
    Rect TouchRect;
    bool ScriptTouching = false; // emulator thread
    melonDS::u32 PresentedThisGame = 0;
    FrameStats Stats;
    std::string StatsLabel;
    // the renderer and scale of the game, which hotkeys, --at and the settings change; emulator thread (set before it starts)
    RendererType Renderer;
    int Scale;
    std::vector<melonDS::u32> ScreenshotBuffer = std::vector<melonDS::u32>(256 * 384);
    // emulator thread: the renderer line is printed after the next frame
    bool PrintRenderer = true;
    int LastShadowMode = 0, LastScene = -2;

    // WideMelon camera state wired as the app does (UI thread): launch, session, zoom, last render size.
    WidescreenLaunch WideLaunch;
    int WideShowWidth = 0;
    int WideSession = 0;
    float WideStartZoom = 1.f;
    int WideRenderWidth = 256, WideRenderMargin = 0;
    std::optional<WideWindow> LastWideWindow;
    // the booted game's GBA slot holds a Motion Pak, whose values main() keeps up to date
    bool HasMotionPak = false;
    // the right stick pans the camera (true) or moves the touch cursor; R3 switches, and each boot starts on the camera
    bool RightStickCamera = true;
    // the mouse's left button dragging the top screen's camera window
    bool CameraDragging = false;
    WideCameraController Camera;

    LayoutPicks Picks;
    std::string GameConfigKey;
    // --rom-config key-mapping, for the run
    std::optional<std::string> RunKeyMapping;

    // the game stopped (Stop): the menus drop its indicators and popups; set once the menus are there
    std::function<void()> OnAchievementSessionEnd = [] {};
    // Emu is set, from the ROM in [romFile], and hasn't run a frame yet (the cheats)
    std::function<void(const std::string& romFile)> OnGameReady = [](const std::string&) {};
    // the session's game got its answer (loaded, none, failed), which --open pause/achievements waits for
    bool RaLoadSettled = false;
    // Why the last boot failed, or why the started game's GBA slot stayed empty, in words for a toast.
    std::string BootError;
    SaveBackups Backups;

private:
    WideCameraCallbacks CameraCallbacks();
    // the settings as they are now (the menus may have changed them), with the command line's on top
    void TakeSettings();
    std::unique_ptr<MelonDSAndroid::MelonInstance> MakeInstance(std::unique_ptr<melonDS::NDSArgs> args);
    // hardcore for the game that boots, as BeginSession will decide it once the thread runs: no rewind, scripts, cheats or state loads then
    void DecideHardcore();
    // a GBA game's boot from its unpacked ROM, once Boot has stopped the last game; false on failure
    bool BootGba(const std::string& path, const std::string& romFile, bool commandLine);
    // undoes what a boot set before it failed, as a stop does; returns false for it
    bool FailBoot();
    // the counters and the frame's shape for the next run
    void ResetRun();
    // [instance], which is Emu, on the emulator thread
    void RunInstance(std::unique_ptr<MelonDSAndroid::EmulatorCore> instance);
    // Makes a camera session for the booting game from its settings, with command-line flags over them.
    void StartWidescreen(const RomConfig& game);
    // Makes EXPAND's view and camera session for the GBA game that boots, from its settings with command-line flags over them.
    void StartExpand(MelonDSAndroid::GbaCore& core);
    // EXPAND's view for a window of [width] x [height] pixels, or 1x of it without a camera
    void SetExpandView(MelonDSAndroid::GbaCore& core, int width, int height);
    // what the core draws from its next frame on
    void SetExpandArea(MelonDSAndroid::GbaCore& core, const Frontend::GbaExpandArea& area);
    // the camera's settings for EXPAND's view, none while it's off
    std::optional<WideCameraSettings> ExpandCameraSettings() const;
    // Scripts for a boot: --lua-script files, else the game's enabled scripts from its linked folder.
    LuaLaunch MakeLuaLaunch(bool commandLine, MelonDSAndroid::LuaHost& host);
    // --rom-config's key mapping for the game that boots
    void TakeRunKeyMapping();
    // The game's camera, layout and key mapping undone: when it stops, or when its boot fails after it set them.
    void ResetGameView();
    // the game's settings with --rom-config over them, and the console it boots as (opts.ConsoleType)
    RomConfig ResolveConsole(const Library::Identity& identity, const RomConfig& stored);
    // The console, as before the shared code: FreeBIOS and a generated firmware unless --bios says otherwise; null on failure
    std::unique_ptr<melonDS::NDSArgs> BuildArgs();
    // the firmware [args] has, or a generated one without [isDump], as the player set it up and the last game left it
    void SetUpFirmware(melonDS::NDSArgs& args, bool isDump);
    // the command line's --gba for its game, else the game's own setting
    RomConfig::GbaSlot GbaSlotOf(const RomConfig& game, bool commandLine) const;
    // The game's save, marked as running and backed up before any core has it; none while a restore writes it.
    std::optional<std::string> PrepareSave(const std::string& path, RomSystem system, bool commandLine);
    // the ROM with its save; false when the ROM doesn't load
    bool LoadCartAndSave(MelonDSAndroid::MelonInstance& instance, const std::string& path, const std::string& romFile, bool commandLine);
    // what's in the GBA slot; a GBA ROM that doesn't load leaves it empty
    void LoadGbaSlot(MelonDSAndroid::MelonInstance& instance, const RomConfig& game, bool commandLine);
    // where the game's savestate slots are; Ds is set by now in a DS game
    void SetSlots(const std::string& path, bool commandLine);
    // [instance] becomes the game running now, on the emulator thread; [ds] or [gba] is the same one, the other is null
    void StartSession(std::unique_ptr<MelonDSAndroid::EmulatorCore> instance, MelonDSAndroid::MelonInstance* ds, MelonDSAndroid::GbaCore* gba, const std::string& path,
        const std::string& romFile, bool commandLine, const std::string& raHash);

    // EXPAND in the running GBA game (UI thread): on, its camera's settings, the window it was made for, and what the core draws
    bool IsExpandOn = false;
    RomConfig ExpandConfig;
    int ExpandWindowW = 0, ExpandWindowH = 0;
    GbaExpandView ExpandView;
    GbaExpandArea ExpandArea;
    // the game booted in hardcore, which keeps rewind off
    bool IsRewindHeld = false;
    PlayTimeTracker PlayTime;
    FirmwareStore FirmwareChanges;
    // the last made DS instance's, none in a GBA game
    std::shared_ptr<melonDS::Net> GameNet;
    // the running game's .sav, set before the emulator thread starts
    std::string RunningSave;
    std::atomic_bool BacksUpOnStateLoad = true;
    std::atomic<int> KeptOnStateLoad = SAVE_BACKUPS_KEPT;

    Options& opts;
    Settings& settings;
    Layouts& layouts;
    Library& library;
    ScreenWindows& windows;
    Presenter& presenter;
    AudioOutput& audio;
    Input& input;
    EmulatorThread& emuThread;
    // AfterSave's, UI thread only
    std::function<void()> OnSaveFinished;
    Achievements& achievements;
    LuaSession& luaSession;
    MetadataSync& metadata;
    DesktopEventMessenger& messenger;
    const std::filesystem::path& profileDir;
    bool temporaryProfile;
    SDL_Window* emuWindow;
    SDL_GLContext emuContext;
    const EmulatorThread::Callbacks& callbacks;
};

}
