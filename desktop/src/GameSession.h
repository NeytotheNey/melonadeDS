// The game that runs now: its instance, its boot and stop, its layout picks and its WideMelon camera; UI thread unless a member says so.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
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
#include "Library.h"
#include "PlayTime.h"
#include "RomConfig.h"
#include "SaveBackups.h"
#include "SaveSearch.h"
#include "SaveSlots.h"
#include "SaveWatch.h"
#include "camera/WideCameraController.h"
#include "camera/WidescreenLaunch.h"

struct Frame;
namespace MelonDSAndroid { class MelonInstance; }
namespace melonDS { struct NDSArgs; }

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

// Returns the frame to show or read, with fences set up as the app's presentFrame does.
Frame* AcquireFrame(MelonDSAndroid::MelonInstance& emu, std::optional<std::chrono::steady_clock::time_point> deadline, int64_t vsyncNs = 0,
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

    // What a start knows already: the saves that were found, and the player's pick between them.
    struct StartInput
    {
        std::shared_ptr<const SaveSearch> Search;
        std::optional<SaveAnswer> Answer;
    };
    // Boots [path] (UTF-8, it names the save and slots) from [romFile] if set, false on failure; the command line's game gets --state and --at
    bool Boot(const std::string& path, bool commandLine, std::string romFile = "", StartInput input = {});
    // Looks for the saves of the game at [path] off the UI thread, then calls [found] on it; at once when no save folder was ever set
    void FindSaves(const std::string& path, std::function<void(std::shared_ptr<const SaveSearch> search)> found);
    void Stop();
    const LayoutChoice& ResolveLayout(LayoutFrom* from, bool withScript = true) const
    {
        return ResolveLayout(Picks, layouts, settings, from, withScript);
    }
    // A layout picked while playing is stored where the active one came from; --layout stays run-only.
    void PickLayout(const std::string& id);
    // the windows on the layout ResolveLayout picks now
    void ApplyLayout();
    // Recompute --touch's rect after anything that moves the bottom screen.
    void RefreshTouchRect();
    // emulator thread: a new configuration for the renderer and scale (applied at the next frame), and the renderer line printed after it
    void UpdateConfiguration(MelonDSAndroid::MelonInstance& instance);
    // each pass: a game that booted in hardcore and fell back to softcore keeps rewind states from then on
    void StartRewindAfterHardcore();
    // Emulator thread: a savestate file into the running game, and its save's backup if that's on
    bool LoadState(MelonDSAndroid::MelonInstance& instance, const std::string& file);
    // Emulator thread, right after a state load and before the game runs on, so the save's writer is idle; a failed backup is only logged
    void BackUpAfterStateLoad(MelonDSAndroid::MelonInstance& instance);
    // the save backup settings as they are now, for the emulator thread's state loads: at each boot and change
    void ApplySaveBackupSettings();
    // UI thread: the "Backups to keep per game" setting
    int SaveBackupsToKeep() const;
    // Finds the save whose backups the game at [path] (UTF-8) has, none when it can't be reached; made on the UI thread, runs on any
    std::function<std::optional<std::filesystem::path>()> BackedUpSaveFinder(const std::string& path) const;
    bool IsRunning(const std::string& path) const;
    // the save the game at [path] used last, none when that isn't known
    std::optional<SaveRecord> SaveRecordOf(const std::string& path) const { return HasUntouchedSaves() ? std::nullopt : SaveQueryOf(path).Own; }
    // the records of the saves in [folders] end, as the player had them forgotten
    void ForgetSavesIn(const std::vector<SaveFolder>& folders);
    // each pass of the main loop: the drive of the running game's save, whose writes wait while it's gone
    void WatchSave(int64_t nowMs);
    // the running game saved something that isn't on the disk, and its folder is gone
    bool IsProgressAtRisk() const;
    bool IsSaveFolderLost() const { return Emu && SaveFolderWatch.IsLost(); }
    // The running game's save into a folder of its own in the profile, where the next start finds it; [done] comes on the UI thread.
    void KeepSave(std::function<void(bool isKept)> done);
    const std::string& SaveInUse() const { return RunningSave; }
    // each pass of the main loop: the play time, on while the game runs unpaused
    void UpdatePlayTime() { PlayTime.Update(Emu && !emuThread.IsParked()); }
    // the running game's last play time, stored without waiting
    void EndPlayTime() { PlayTime.Stop(); }
    // Hardcore state on any thread: the session's once begun, else what the game booted with.
    bool HardcoreNow();

    // The game running now (none on the start screen); only the command line's ROM gets --state, --at and the like.
    MelonDSAndroid::MelonInstance* Emu = nullptr;
    std::string RomPath;
    bool CommandLineGame = false;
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
    // the right stick pans the camera (true) or moves the touch cursor; R3 switches, and each boot starts on the camera
    bool RightStickCamera = true;
    // the mouse's left button dragging the top screen's camera window
    bool CameraDragging = false;
    WideCameraController Camera;

    LayoutPicks Picks;
    std::string GameConfigKey;

    // the game stopped (Stop): the menus drop its indicators and popups; set once the menus are there
    std::function<void()> OnAchievementSessionEnd = [] {};
    // Emu is set, from the ROM in [romFile], and hasn't run a frame yet (the cheats)
    std::function<void(const std::string& romFile)> OnGameReady = [](const std::string&) {};
    // the session's game got its answer (loaded, none, failed), which --open pause/achievements waits for
    bool RaLoadSettled = false;
    // Why the last boot failed, in words for the player, and the question it waits for if the player has to pick a save.
    std::string BootError;
    struct SaveQuestion
    {
        std::shared_ptr<const SaveSearch> Search;
        SaveDecision Decision;
    };
    std::optional<SaveQuestion> Question;
    SaveBackups Backups;
    FolderProbe Probe;
    // UI thread: the game (Library::NormalizePath) whose save is being restored, which doesn't start meanwhile
    std::string RestoringGame;
    // a game starts with a save or a new one that the player should know about; in words for a toast
    std::function<void(const std::string& text)> OnSaveNotice = [](const std::string&) {};
    // the running game's save folder is gone (true) or back
    std::function<void(bool isLost)> OnSaveFolder = [](bool) {};
    // the running game's new states go to the player's save folder, whose place on its drive this is
    bool HasStatesInSaveFolder = false;
    std::string StatesPlace;

private:
    SaveQuery SaveQueryOf(const std::string& path) const;
    std::map<std::string, SaveRecord> SaveRecords() const;
    // sram_dir and use_rom_dir of this run only (--setting) aren't remembered
    bool HasOwnSaveFolder() const;
    // no folder was ever set and nothing is kept in the profile, so the save is beside the ROM as it always was
    bool HasUntouchedSaves() const;
    void StoreRecord(const std::string& path, const SaveRecord& record);
    // a test run's copy of the game's save in its temporary profile
    std::filesystem::path TestSaveOf(const std::string& path) const;
    // the plan for this start; false, with BootError or Question set and logged, when it can't go on
    bool Plan(const std::string& path, bool commandLine, const StartInput& input);
    bool IsSaveRestoring(const std::string& path);
    WideCameraCallbacks CameraCallbacks();
    // Makes a camera session for the booting game from its settings, with command-line flags over them.
    void StartWidescreen(const RomConfig& game);
    // Scripts for a boot: --lua-script files, else the game's enabled scripts from its linked folder.
    LuaLaunch MakeLuaLaunch(bool commandLine, MelonDSAndroid::MelonInstance& instance);
    // The game's camera and layout undone: when it stops, or when its boot fails after it set them.
    void ResetGameView();
    // the game's settings with --rom-config over them, and the console it boots as (opts.ConsoleType)
    RomConfig ResolveConsole(const Library::Identity& identity, const RomConfig& stored);
    // The console, as before the shared code: FreeBIOS and a generated firmware unless --bios says otherwise; null on failure
    std::unique_ptr<melonDS::NDSArgs> BuildArgs();
    // the command line's --gba for its game, else the game's own setting
    RomConfig::GbaSlot GbaSlotOf(const RomConfig& game, bool commandLine) const;
    // the ROM with its save; false when the ROM doesn't load
    bool LoadCartAndSave(MelonDSAndroid::MelonInstance& instance, const std::string& path, const std::string& romFile, bool commandLine);
    // what's in the GBA slot; a GBA ROM that doesn't load leaves it empty
    void LoadGbaSlot(MelonDSAndroid::MelonInstance& instance, const RomConfig& game, bool commandLine);
    // [instance] becomes the game running now, on the emulator thread, with its slots, Lua scripts and achievements' session
    void StartSession(std::unique_ptr<MelonDSAndroid::MelonInstance> instance, const std::string& path, const std::string& romFile,
        bool commandLine, const std::string& raHash);

    // the game booted in hardcore, which keeps rewind off
    bool IsRewindHeld = false;
    PlayTimeTracker PlayTime;
    // the running game's .sav, set before the emulator thread starts
    std::string RunningSave;
    SaveWatch SaveFolderWatch;
    int64_t HeldAt = 0;
    // the start under way, from the checks to the session
    StartPlan Starting;
    // the running game's record, for its first data; records the database couldn't take, for this run
    std::optional<SaveRecord> RunningRecord;
    std::map<std::string, SaveRecord> UnstoredRecords;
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
