#include "GameSession.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

#include "NDS.h"
#include "NDSCart.h"
#include "OpenGLSupport.h"
#include "Args.h"
#include "SPI_Firmware.h"
#include "net/Net.h"

#include "FrontendContext.h"
#include "EmulatorArgsBuilder.h"
#include "MelonInstance.h"
#include "renderer/FrameQueue.h"
#include "renderer/GpuFence.h"
#include "renderer/ScreenshotRenderer.h"

#include "achievements/Achievements.h"
#include "Audio.h"
#include "DesktopEventMessenger.h"
#include "FileUtil.h"
#include "Input.h"
#include "Library.h"
#include "MetadataSync.h"
#include "PosixCompat.h"
#include "Presenter.h"
#include "RomConfig.h"
#include "RunConfig.h"
#include "RunOptions.h"
#include "ScreenWindows.h"
#include "Settings.h"
#include "StateFiles.h"
#include "layout/Layouts.h"
#include "lua/LuaScriptDataStore.h"
#include "lua/LuaScriptStorage.h"
#include "lua/LuaSession.h"

using namespace melonDS;
namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// the recent games the settings keep
constexpr size_t kMaxRecent = 10;
constexpr const char* RESTORING_TEXT = "Its save is being restored, try again in a moment";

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

// MakeConfiguration for a game, which keeps no rewind states in hardcore
std::shared_ptr<MelonDSAndroid::EmulatorConfiguration> MakeSessionConfiguration(const Options& opts, RendererType renderer, int scale,
    bool isHardcore)
{
    auto config = MakeConfiguration(opts, renderer, scale);
    if (isHardcore)
        config->rewindEnabled = 0;
    return config;
}

}

Frame* AcquireFrame(MelonDSAndroid::MelonInstance& emu, std::optional<std::chrono::steady_clock::time_point> deadline, int64_t vsyncNs,
    int64_t dueToleranceNs, int64_t upcomingDueNs)
{
    Frame* frame = emu.getPresentationFrame(deadline, vsyncNs, dueToleranceNs, upcomingDueNs);
    if (!frame || !frame->frameTexture)
        return nullptr;
    return frame;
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

const LayoutChoice& GameSession::ResolveLayout(const LayoutPicks& picks, const Layouts& layouts, const Settings& settings, LayoutFrom* from,
    bool withScript)
{
    LayoutFrom source = LayoutFrom::Default;
    const Frontend::LayoutChoice* choice = picks.RunLayout;
    if (choice)
        source = LayoutFrom::Run;
    // A Lua layout beats the game's and settings' but not --layout; a manual pick ends it.
    if (!choice && withScript && picks.LuaLayoutId && (choice = layouts.Find(*picks.LuaLayoutId)))
        source = LayoutFrom::Script;
    bool runsGlobal = false;
    if (!choice && picks.GameRunLayoutId)
    {
        source = LayoutFrom::Run;
        runsGlobal = picks.GameRunLayoutId->empty() || !(choice = layouts.Find(*picks.GameRunLayoutId));
    }
    if (!choice && !runsGlobal && !picks.GameLayoutId.empty() && (choice = layouts.Find(picks.GameLayoutId)))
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
}

GameSession::GameSession(Options& opts, Settings& settings, Layouts& layouts, Library& library, ScreenWindows& windows, Presenter& presenter,
    AudioOutput& audio, Input& input, EmulatorThread& emuThread, Achievements& achievements, LuaSession& luaSession, MetadataSync& metadata,
    DesktopEventMessenger& messenger, const fs::path& profileDir, bool temporaryProfile, SDL_Window* emuWindow, SDL_GLContext emuContext,
    const EmulatorThread::Callbacks& callbacks, LayoutPicks picks)
    : StatsLabel(RendererName(opts.Renderer)), Renderer(opts.Renderer), Scale(opts.Scale), Camera(CameraCallbacks()), Picks(std::move(picks)),
      PlayTime(AwakeNowMs, [this](const std::string& path, int64_t ms) { this->library.AddPlayTime(path, ms); }),
      opts(opts), settings(settings), layouts(layouts), library(library), windows(windows), presenter(presenter), audio(audio), input(input),
      emuThread(emuThread), achievements(achievements), luaSession(luaSession), metadata(metadata), messenger(messenger), profileDir(profileDir),
      temporaryProfile(temporaryProfile), emuWindow(emuWindow), emuContext(emuContext), callbacks(callbacks)
{
}

WideCameraCallbacks GameSession::CameraCallbacks()
{
    Frontend::WideCameraCallbacks cameraCallbacks;
    cameraCallbacks.OnZoomPicked = [this](int session, float zoom)
    {
        if (session != WideSession)
            return;
        WideStartZoom = zoom;
        Frontend::RomConfig config = library.GetConfig(GameConfigKey);
        if (config.WideCameraZoom != zoom)
        {
            config.WideCameraZoom = zoom;
            if (!library.SetConfig(GameConfigKey, config))
                fprintf(stderr, "wide camera: couldn't store the zoom in the game's settings\n");
        }
    };
    cameraCallbacks.OnCameraChanged = [this](float x, float zoom, float y)
    {
        if (Emu)
            Emu->updateWideCamera(x, zoom, y);
    };
    cameraCallbacks.GameScene = [this] { return Emu ? Emu->pollGameScene() : Frontend::GameScene::UNKNOWN; };
    // Render width the camera's zoom needs; setWideView takes it from any thread before the next frame.
    cameraCallbacks.OnRenderZoomNeeded = [this](int session, float zoom)
    {
        if (session != WideSession || !Emu)
            return;
        int width = WideLaunch.GetRenderWidth(WideShowWidth, zoom), margin = WideLaunch.GetRenderMargin(WideShowWidth, zoom);
        if (width == WideRenderWidth && margin == WideRenderMargin)
            return;
        WideRenderWidth = width;
        WideRenderMargin = margin;
        Emu->setWideView(width, margin);
        printf("wide camera: render zoom %g, width %d, margin %d\n", zoom, width, margin);
    };
    return cameraCallbacks;
}

void GameSession::StartWidescreen(const RomConfig& game)
{
    std::optional<int> viewWidth = game.WideViewWidth;
    if (opts.WideWidthArg)
        viewWidth = *opts.WideWidthArg == 256 ? std::nullopt : opts.WideWidthArg;
    bool cameraOn = opts.WideCameraArg.value_or(game.WideCamera);
    std::optional<int> maxWidth = opts.WideCameraMaxArg ? opts.WideCameraMaxArg : game.WideCameraMaxWidth;
    // the software renderer only does the normal width
    WideLaunch = Frontend::ResolveWidescreenLaunch(viewWidth, cameraOn, maxWidth, game.WideCameraReturnToCenter, game.WideCameraZoomOnText,
        Renderer != RendererType::Software);
    WideShowWidth = WideLaunch.IsWideSession() ? WideLaunch.ViewWidth : 0;
    WideStartZoom = opts.WideCameraZoomArg.value_or(game.ValidWideCameraZoom());
    WideSession++;
    // the app's getWideCameraSettings: none while it's off or has no room to zoom out past the shown width
    std::optional<Frontend::WideCameraSettings> settings;
    int maxRenderWidth = WideLaunch.GetMaxRenderWidth(WideShowWidth);
    if (WideLaunch.IsCameraOn() && WideShowWidth > 0 && maxRenderWidth > WideShowWidth)
        settings = Frontend::WideCameraSettings {WideShowWidth, WideLaunch.CameraReturnsToCenter, WideLaunch.CameraZoomsInOnText, maxRenderWidth};
    if (WideLaunch.IsCameraOn())
    {
        WideRenderWidth = WideLaunch.GetRenderWidth(WideShowWidth, WideStartZoom);
        WideRenderMargin = WideLaunch.GetRenderMargin(WideShowWidth, WideStartZoom);
    }
    else
    {
        // --wide-margin's rows without the camera, as before it
        WideRenderWidth = WideLaunch.IsWideSession() ? WideLaunch.ViewWidth : 256;
        WideRenderMargin = opts.WideMarginArg;
    }
    opts.WideWidth = WideRenderWidth;
    opts.WideMargin = WideRenderMargin;
    LastWideWindow.reset();
    Camera.SetState({WideSession, settings, WideStartZoom});
    // no script of this session has asked anything yet (the last one's requests went as it ended)
    Camera.SetScriptRequest(Frontend::WideCameraRequest());
    // the right stick pans the camera from the start of each game
    RightStickCamera = true;
    input.RightStickMovesCursor = !settings;
    if (!WideLaunch.IsWideSession())
        printf("widescreen: off%s\n", viewWidth && Renderer == RendererType::Software ? " (the software renderer)" : "");
    else if (!settings)
        printf("widescreen: %d wide%s\n", WideShowWidth, WideLaunch.IsCameraOn() ? ", the camera off (its widest view isn't wider)" : "");
    else
        printf("widescreen: %d wide, the camera on (up to %d, zoom %g: rendered %d wide, margin %d)\n", WideShowWidth, maxRenderWidth,
            WideStartZoom, WideRenderWidth, WideRenderMargin);
}

void GameSession::UpdateConfiguration(MelonDSAndroid::MelonInstance& instance)
{
    instance.updateConfiguration(MakeSessionConfiguration(opts, Renderer, Scale, HardcoreNow()));
    PrintRenderer = true;
}

void GameSession::StartRewindAfterHardcore()
{
    if (!Emu || !IsRewindHeld || achievements.IsHardcoreSession())
        return;
    IsRewindHeld = false;
    emuThread.Post([this](MelonDSAndroid::MelonInstance& instance) { UpdateConfiguration(instance); });
}

bool GameSession::LoadState(MelonDSAndroid::MelonInstance& instance, const std::string& file)
{
    if (!LoadStateFile(opts, instance, file))
        return false;
    BackUpAfterStateLoad(instance);
    return true;
}

void GameSession::BackUpAfterStateLoad(MelonDSAndroid::MelonInstance& instance)
{
    if (!BacksUpOnStateLoad)
        return;
    // the load wrote what the game had saved; still pending, that write failed and is tried again while a backup would read it
    if (instance.isNdsSavePending())
        fprintf(stderr, "save backup: none after this state load, as the save is still to be written\n");
    else
        (void)Backups.BackUp(PathFromUtf8(RunningSave), KeptOnStateLoad);
}

void GameSession::ApplySaveBackupSettings()
{
    KeptOnStateLoad = SaveBackupsToKeep();
    BacksUpOnStateLoad = settings.GetBool("save_backup_on_state_load", true);
}

int GameSession::SaveBackupsToKeep() const
{
    return settings.GetInt("save_backups_to_keep", SAVE_BACKUPS_KEPT);
}

SaveQuery GameSession::SaveQueryOf(const std::string& path) const
{
    SaveQuery query;
    query.Rom = PathFromUtf8(path);
    query.Settings = SaveSettings::Read(settings);
    std::string own = Library::NormalizePath(path);
    // held, as a scan can put another list in its place meanwhile
    std::shared_ptr<const std::vector<LibraryEntry>> entries = library.Entries();
    for (const LibraryEntry& entry : *entries)
    {
        if (SharesSaveName(entry.Path, own) && entry.Path != own)
            query.LibraryGames.push_back(PathFromUtf8(entry.Path));
    }
    for (const std::string& recent : RecentRoms(settings))
    {
        if (SharesSaveName(recent, own) && recent != own)
            query.RecentGames.push_back(PathFromUtf8(recent));
    }
    return query;
}

fs::path GameSession::TestSaveOf(const std::string& path) const
{
    return profileDir / "saves" / PathFromUtf8(path).replace_extension(".sav").filename();
}

std::function<SaveLocation()> GameSession::SaveFinder(const std::string& path) const
{
    SaveLocation known;
    // the game goes on with the save it opened, whatever the settings are by now
    if (Emu && !(CommandLineGame && !opts.SavePath.empty()) && Library::NormalizePath(path) == Library::NormalizePath(RomPath))
        known.File = PathFromUtf8(RunningSave);
    else if (temporaryProfile)
        known.File = TestSaveOf(path);
    if (!known.File.empty())
        return [known] { return known; };
    return [query = SaveQueryOf(path)] { return FindSave(query); };
}

bool GameSession::IsSaveRestoring(const std::string& path)
{
    std::vector<fs::path> places = temporaryProfile ? std::vector<fs::path> {TestSaveOf(path)} : SavePlaces(SaveQueryOf(path));
    return std::any_of(places.begin(), places.end(), [&](const fs::path& place) { return Backups.IsRestoring(place); });
}

GameSession::BootFiles GameSession::FindBootFiles(const std::string& path, bool commandLine) const
{
    BootFiles files;
    SaveQuery query = SaveQueryOf(path);
    if (commandLine && !opts.SavePath.empty())
        files.Save.File = PathFromUtf8(opts.SavePath);
    else
        files.Save = FindSave(query);
    // --state-dir for the command line's game only; a test run's are in its profile
    if (commandLine && !opts.StateDir.empty())
        files.States.Folders = {PathFromUtf8(opts.StateDir)};
    else if (temporaryProfile)
        files.States.Folders = {profileDir / "states"};
    else
        files.States = FindStates(query, profileDir);
    return files;
}

bool GameSession::AcceptBootFiles(const BootFiles& files)
{
    CanBootWithNewSave = files.Error().empty() && !files.Save.Unreachable.empty() && !IsNewSaveAllowed;
    if (files.Error().empty() && !CanBootWithNewSave)
        return true;
    BootError = files.Error();
    if (CanBootWithNewSave)
    {
        BootError = "No save was found for this game, but it may have one here, which can't be opened now:\n\n";
        for (const fs::path& place : files.Save.Unreachable)
            BootError += PathToUtf8(place) + "\n";
        BootError += "\nConnect the drive to use that save, or start the game with a new one.";
        fprintf(stderr, "saves: the game isn't started before the player knows: %s\n", files.Save.Log.c_str());
        return false;
    }
    const std::string& log = files.Save.Error.empty() ? files.States.Log : files.Save.Log;
    fprintf(stderr, "saves: the game isn't started: %s (%s)\n", BootError.c_str(), log.c_str());
    return false;
}

bool GameSession::HardcoreNow()
{
    return achievements.GetSession().Active ? achievements.IsHardcoreSession() : BootHardcore.load();
}

void GameSession::RefreshTouchRect()
{
    Frontend::Rect r = windows.BottomRect();
    std::lock_guard guard(TouchLock);
    TouchRect = r;
}

void GameSession::ApplyLayout()
{
    windows.SetLayout(ResolveLayout(nullptr));
    RefreshTouchRect();
}

void GameSession::PickLayout(const std::string& id)
{
    const Frontend::LayoutChoice* choice = layouts.Find(id);
    if (!choice)
        return;
    // the player's pick wins over a script's layout
    luaSession.OnPlayerPickedLayout();
    LayoutFrom from;
    ResolveLayout(&from, false);
    if (from == LayoutFrom::Run && Picks.RunLayout)
    {
        Picks.RunLayout = choice;
        Picks.RunLayoutId = choice->Id();
    }
    else if (from == LayoutFrom::Run)
        Picks.GameRunLayoutId = id;
    else if (from == LayoutFrom::Game)
    {
        Frontend::RomConfig config = library.GetConfig(GameConfigKey);
        config.LayoutId = id;
        if (!library.SetConfig(GameConfigKey, config))
            fprintf(stderr, "layout: couldn't store it in the game's settings; it holds for this run\n");
        Picks.GameLayoutId = id;
    }
    else
        settings.Set("input_layout_id", picojson::value(id));
    printf("layout picked for the %s\n", from == LayoutFrom::Run ? "run" : from == LayoutFrom::Game ? "game" : "settings");
    ApplyLayout();
}

LuaLaunch GameSession::MakeLuaLaunch(bool commandLine, MelonDSAndroid::MelonInstance& instance)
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
        Frontend::RomConfig config = library.GetConfig(GameConfigKey);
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
            if (!library.SetConfig(GameConfigKey, config))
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
    launch.DataGameKey = Frontend::LuaScriptDataStore::GetGameKey(gameCode, GameConfigKey);
    // the app's areSaveStateLoadsAllowed: not in hardcore (where no script runs at all, as in the app)
    launch.AreStateLoadsAllowed = !BootHardcore.load();
    return launch;
}

void GameSession::ResetGameView()
{
    // the camera off, its session over (a pick or a resize still on its way is dropped), and the scripts' requests with it
    WideSession++;
    Camera.SetState({WideSession, std::nullopt, 1.f});
    LastWideWindow.reset();
    CameraDragging = false;
    input.RightStickMovesCursor = true;
    Picks.GameLayoutId.clear();
    Picks.GameRunLayoutId.reset();
    windows.SetFrameShape({});
    ApplyLayout();
}

void GameSession::Stop()
{
    if (!Emu)
        return;
    EndPlayTime();
    // the audio callback lets go of the instance first
    audio.SetInstance(nullptr);
    input.StopRumble();
    // out of the frame loop, still serving what the emulator thread may wait for, then the instance goes on its thread
    emuThread.RequestFinish();
    while (!emuThread.IsFinished())
    {
        messenger.Drain();
        SDL_Delay(1);
    }
    emuThread.Stop();
    Emu = nullptr;
    Backups.MarkStopped();
    // the achievements' game unloaded, now that no frame can run
    achievements.EndSession();
    OnAchievementSessionEnd();
    BootHardcore = false;
    // the scripts' last storage saved, their requests undone, and their events still on the way dropped
    messenger.EndLuaSession();
    luaSession.End();
    RomPath.clear();
    Slots.Clear();
    CommandLineGame = false;
    Touching = false;
    Paused = false;
    KeyMask = 0;
    PadTouching = false;
    FfToggle = false;
    UpdateFastForward();
    windows.UpdateTitles("");
    ResetGameView();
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
}

bool GameSession::Boot(const std::string& path, bool commandLine, std::string romFile)
{
    // before the game that runs now is stopped for nothing
    CanBootWithNewSave = false;
    IsNewSaveAllowed = std::exchange(NewSaveAllowed, "") == path;
    if (IsSaveRestoring(path))
    {
        BootError = RESTORING_TEXT;
        return false;
    }
    if (!AcceptBootFiles(FindBootFiles(path, commandLine)))
        return false;
    Stop();
    BootError.clear();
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
    Renderer = opts.Renderer;
    Scale = opts.Scale;
    presenter.SetRendererConfig(opts.Render);
    // what the library waited to write (its last focused game)
    settings.SaveIfChanged();

    Frontend::Library::Identity identity = library.IdentityFor(path, romFile);
    Frontend::RomConfig stored = library.GetConfig(Frontend::Library::ConfigKey(identity.RaHash, path));
    Frontend::RomConfig game = ResolveConsole(identity, stored);
    // The game's own layout while it runs; --layout still wins.
    Picks.GameLayoutId = stored.LayoutId;
    GameConfigKey = Frontend::Library::ConfigKey(identity.RaHash, path);
    Picks.GameRunLayoutId.reset();
    for (const auto& [key, value] : opts.RomConfigOverrides)
    {
        if (key == "layout")
            Picks.GameRunLayoutId = game.LayoutId;
    }
    if (!Picks.GameLayoutId.empty() && !layouts.Find(Picks.GameLayoutId))
        printf("game settings: its layout %s isn't in layouts.json, so the global one shows\n", Picks.GameLayoutId.c_str());
    ApplyLayout();
    StartWidescreen(game);
    // from here a failed boot undoes the game's layout and camera, as a stop does
    auto bootFailed = [&]
    {
        BootHardcore = IsRewindHeld = false;
        ResetGameView();
        return false;
    };

    std::unique_ptr<NDSArgs> args = BuildArgs();
    if (!args)
        return bootFailed();

    // hardcore is decided here, as BeginSession will decide it once the thread runs: no rewind, scripts or state loads then, as the app
    BootHardcore = achievements.WouldStartHardcore(settings.GetBool("ra_hardcore_enabled", false));
    IsRewindHeld = BootHardcore;
    opts.HasMemoryExpansion = GbaSlotOf(game, commandLine) == RomConfig::GbaSlot::MemoryExpansion;
    // Set Comp1x before the first frame so the run's frames do not depend on when the UI first presents.
    MelonDSAndroid::setHalvesAt1xSupported(presenter.CanDrawHalvesAt1x(windows.SurfaceCount()));
    auto instance = std::make_unique<MelonDSAndroid::MelonInstance>(0, MakeSessionConfiguration(opts, Renderer, Scale, BootHardcore), std::move(args),
        std::make_shared<Net>(), std::make_unique<MelonDSAndroid::ScreenshotRenderer>(ScreenshotBuffer.data()), opts.ConsoleType);
    instance->setDebugOverrides(ApplySwitches(opts, *instance->getNds()));

    if (!LoadCartAndSave(*instance, path, romFile, commandLine))
        return bootFailed();
    LoadGbaSlot(*instance, game, commandLine);
    StartSession(std::move(instance), path, romFile, commandLine, identity.RaHash);
    return true;
}

RomConfig GameSession::ResolveConsole(const Library::Identity& identity, const RomConfig& stored)
{
    // Game settings from library.db, then --rom-config, --console, DSiWare DSi, then the game's own, in that order.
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
    return game;
}

std::unique_ptr<NDSArgs> GameSession::BuildArgs()
{
    std::unique_ptr<NDSArgs> args;
    if (opts.ConsoleType == 1)
    {
        // a DSi, as the app boots one (EmulatorArgsBuilder): BIOS, firmware and NAND from the DSi folder, the DS BIOS from the DS one
        if (opts.DsiBiosDir.empty() || !settings.GetBool("use_custom_bios", false) || settings.GetString("bios_dir", "").empty())
        {
            fprintf(stderr, "DSi mode needs the custom BIOS on, with the DS BIOS folder and the DSi BIOS folder (bios9.bin, bios7.bin, "
                "firmware.bin, nand.bin) set\n");
            BootError = "DSi mode needs the custom BIOS and the DSi BIOS folder (Settings > BIOS and firmware)";
            return nullptr;
        }
        std::string ds = settings.GetString("bios_dir", ""), dsi = opts.DsiBiosDir;
        opts.Dsi = {dsi + "/bios9.bin", dsi + "/bios7.bin", dsi + "/firmware.bin", dsi + "/nand.bin", ds + "/bios9.bin", ds + "/bios7.bin"};
        auto config = MakeConfiguration(opts, Renderer, Scale);
        config->userInternalFirmwareAndBios = false;
        std::optional<std::unique_ptr<NDSArgs>> built = MelonDSAndroid::BuildArgsFromConfiguration(*config, 0);
        if (!built || !*built)
        {
            fprintf(stderr, "the DSi BIOS, firmware or NAND in %s didn't load\n", dsi.c_str());
            BootError = "The DSi BIOS, firmware or NAND didn't load";
            return nullptr;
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
        return nullptr;
    if (!haveFirmware)
        args->Firmware = Firmware(0);
    if (!haveFirmware && opts.BootScreen)
    {
        fprintf(stderr, "--boot-screen needs the official BIOS and firmware (--bios)\n");
        opts.BootScreen = false;
    }
    return args;
}

RomConfig::GbaSlot GameSession::GbaSlotOf(const RomConfig& game, bool commandLine) const
{
    if (!commandLine || opts.GbaRomPath.empty())
        return game.Gba;
    return opts.GbaRomPath == "rumble" ? RomConfig::GbaSlot::RumblePak : RomConfig::GbaSlot::GbaRom;
}

bool GameSession::LoadCartAndSave(MelonDSAndroid::MelonInstance& instance, const std::string& path, const std::string& romFile, bool commandLine)
{
    // again, as the game that ran until now may have written its save since
    BootFiles files = FindBootFiles(path, commandLine);
    if (!AcceptBootFiles(files))
        return false;
    std::string savePath = PathToUtf8(files.Save.File);
    // Test runs copy the save into the temp profile so they never write a real save.
    if (temporaryProfile && !(commandLine && !opts.SavePath.empty()))
    {
        fs::path copy = TestSaveOf(path);
        savePath = PathToUtf8(copy);
        std::error_code saveError;
        fs::create_directories(copy.parent_path(), saveError);
        if (!fs::exists(copy, saveError) && fs::exists(files.Save.File, saveError) && !fs::copy_file(files.Save.File, copy, saveError))
            fprintf(stderr, "saves: %s can't be copied for this run\n", PathToUtf8(files.Save.File).c_str());
    }
    // from here a restore of this save is refused; one that began since the first look could still bring a save to another place
    if (!Backups.MarkRunning(PathFromUtf8(savePath)) || IsSaveRestoring(path))
    {
        Backups.MarkStopped();
        BootError = RESTORING_TEXT;
        return false;
    }
    RunningSave = savePath;
    StateDirs = files.States.Folders;
    HasStatesInSaveFolder = files.States.IsSaveFolder;
    if (!files.Save.Log.empty())
        printf("saves: %s\n", files.Save.Log.c_str());
    if (!files.States.Log.empty())
        printf("save states: %s\n", files.States.Log.c_str());
    ApplySaveBackupSettings();
    // before the core has the .sav, so nothing writes it: the last game's writer ended with it
    if (settings.GetBool("save_backup_on_game_start", true))
        (void)Backups.BackUp(PathFromUtf8(savePath), SaveBackupsToKeep());
    std::vector<u8> sav;
    if (ReadFile(savePath, sav) && !sav.empty())
        printf("save: %s\n", savePath.c_str());
    std::error_code error;
    // with two places a save that was found and is gone by now isn't made again
    bool isThere = files.Save.Places.size() < 2 || temporaryProfile ? EnsureSaveFile(savePath)
        : fs::exists(files.Save.File, error) || (files.Save.IsNew && MakeNewSave(files.Save.File));
    if (!isThere || !instance.loadRom(romFile, savePath))
    {
        fprintf(stderr, "can't load ROM %s with the save %s (not a DS ROM the core can parse, or a file it can't read or write)\n",
            romFile.c_str(), savePath.c_str());
        if (!isThere)
            BootError = "The game's save can't be made.\n\n" + savePath;
        else if (!Platform::CheckFileWritable(savePath))
            BootError = "The game's save can't be written to, so the game isn't started.\n\n" + savePath;
        Backups.MarkStopped();
        return false;
    }
    if (!files.Save.Notice.empty())
        OnSaveNotice(files.Save.Notice);
    return true;
}

void GameSession::LoadGbaSlot(MelonDSAndroid::MelonInstance& instance, const RomConfig& game, bool commandLine)
{
    // The GBA slot: the command line's --gba for its game, else the game's own setting (empty by default, as in the app)
    using Slot = Frontend::RomConfig::GbaSlot;
    Slot slot = GbaSlotOf(game, commandLine);
    std::string gbaRom = commandLine && !opts.GbaRomPath.empty() ? opts.GbaRomPath : game.GbaRomPath;
    if (slot == Slot::RumblePak)
    {
        instance.loadRumblePak();
        printf("GBA slot: Rumble Pak\n");
    }
    else if (slot == Slot::MemoryExpansion)
    {
        instance.loadGbaMemoryExpansion();
        printf("GBA slot: Memory expansion\n");
    }
    else if (slot == Slot::GbaRom && gbaRom.empty())
        fprintf(stderr, "GBA slot: no GBA ROM chosen, so it's empty\n");
    else if (slot == Slot::GbaRom)
    {
        // its save next to it, as --gba has always done
        std::string gbaSave = Frontend::PathToUtf8(Frontend::PathFromUtf8(gbaRom).replace_extension(".sav"));
        if (!EnsureSaveFile(gbaSave) || !instance.loadGbaRom(gbaRom, gbaSave))
            fprintf(stderr, "%s isn't a GBA ROM the core can parse\n", gbaRom.c_str());
        else
            printf("GBA slot: %s\n", gbaRom.c_str());
    }
    else if (slot == Slot::MotionPakHomebrew || slot == Slot::MotionPakRetail)
        fprintf(stderr, "GBA slot: the Motion Pak isn't supported yet, so it's empty\n");
}

void GameSession::StartSession(std::unique_ptr<MelonDSAndroid::MelonInstance> instance, const std::string& path, const std::string& romFile,
    bool commandLine, const std::string& raHash)
{
    if (BootHardcore && commandLine && !opts.LuaScriptPaths.empty())
        fprintf(stderr, "ra: --lua-script ignored in hardcore mode\n");
    // the scripts, before the emulator thread starts, whose MelonInstance::start() loads them with the game
    luaSession.Start(*instance, BootHardcore ? Frontend::LuaLaunch() : MakeLuaLaunch(commandLine, *instance), windows.IsSwapped());
    Emu = instance.get();
    RomPath = path;
    CommandLineGame = commandLine;
    // no sync while a game runs (one running stops), as the app's EmulatorViewModel
    metadata.GameStarted();
    // the slots' folders, as LoadCartAndSave found them; the player's save folder is never made anew
    if (!HasStatesInSaveFolder)
    {
        std::error_code dirError;
        fs::create_directories(StateDirs[0], dirError);
    }
    Slots.SetGame(Frontend::PathFromUtf8(path), StateDirs[0], profileDir, {StateDirs.begin() + 1, StateDirs.end()});
    CurrentFrame = 0;
    PresentedThisGame = 0;
    Stats = {};
    StatsLabel = RendererName(Renderer);
    PrintRenderer = true;
    LastShadowMode = 0;
    LastScene = -2;
    ScriptTouching = false;
    StopRequested = false;
    {
        Frontend::FrameView planned;
        bool wide = Renderer != RendererType::Software && opts.WideWidth != 256;
        planned.TopWidth = wide ? opts.WideWidth : 256;
        planned.TopMargin = wide ? opts.WideMargin : 0;
        // the camera's first window, the middle of the frame at its start zoom
        if (wide && Camera.IsEnabled())
            planned.Window = Frontend::WideWindow::Centered(WideShowWidth, opts.WideWidth, planned.TopScreenHeight());
        windows.SetFrameShape(planned);
        RefreshTouchRect();
    }
    AddRecentRom(settings, path);
    library.MarkPlayed(path);
    if (romFile != path)
        printf("game: %s (unpacked to %s)\n", path.c_str(), romFile.c_str());
    else
        printf("game: %s\n", path.c_str());
    OnGameReady(romFile);
    MelonDSAndroid::MelonInstance* started = instance.get();
    emuThread.SetFastForwardSpeed(opts.FastForwardSpeed);
    emuThread.Start(emuWindow, emuContext, std::move(instance), callbacks);
    // the achievements' session, once the thread can take what it posts: its game loads by hash, with hardcore fixed from here on
    achievements.SetRichPresence(settings.GetBool("ra_rich_presence", true));
    RaLoadSettled = false;
    achievements.BeginSession(raHash, settings.GetBool("ra_hardcore_enabled", false));
    audio.SetInstance(started);
    audio.SetRunning(true);
    PlayTime.Start(path);
}

}
