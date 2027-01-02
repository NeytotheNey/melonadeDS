#include "GameSession.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

#include "NDS.h"
#include "NDSCart.h"
#include "OpenGLSupport.h"
#include "Platform.h"
#include "Args.h"
#include "SPI_Firmware.h"

#include "FrontendContext.h"
#include "EmulatorArgsBuilder.h"
#include "GbaCore.h"
#include "MelonInstance.h"
#include "renderer/FrameQueue.h"
#include "renderer/GpuFence.h"
#include "renderer/ScreenshotRenderer.h"

#include "achievements/Achievements.h"
#include "Audio.h"
#include "DesktopEventMessenger.h"
#include "FileUtil.h"
#include "FirmwareProfile.h"
#include "Input.h"
#include "Library.h"
#include "MetadataSync.h"
#include "MicInput.h"
#include "NetSetup.h"
#include "PosixCompat.h"
#include "Presenter.h"
#include "RomConfig.h"
#include "RomFile.h"
#include "RewindStates.h"
#include "RunConfig.h"
#include "RunOptions.h"
#include "SaveClash.h"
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
constexpr const char* DEAD_LINK_TEXT = "Its save is a link that leads to no file";
constexpr const char* BIG_SAVE_TEXT = "Its save file is bigger than any GBA save, so the game doesn't start and the file stays as it is";
constexpr const char* READ_ONLY_TEXT = "Its save can't be written: the file is read-only or locked";
constexpr const char* UNREADABLE_TEXT = "Its save is there but can't be read";

// Why a game can't start with the save at [path], empty when that isn't the reason.
std::string SaveProblem(const std::string& path)
{
    if (IsDeadLink(PathFromUtf8(path)))
        return DEAD_LINK_TEXT;
    if (IsMissing(PathFromUtf8(path)))
        return "";
    std::unique_ptr<u8[]> data;
    u32 length = 0;
    if (!SaveManager::Read(path, data, length))
        return UNREADABLE_TEXT;
    return Platform::CheckFileWritable(path) ? "" : READ_ONLY_TEXT;
}

void AddRecentRom(Frontend::Settings& settings, const std::string& path)
{
    std::error_code ec;
    fs::path absolute = Frontend::AbsolutePath(Frontend::PathFromUtf8(path), ec);
    std::string full = Frontend::PathToUtf8(ec ? Frontend::PathFromUtf8(path) : Frontend::NormalPath(absolute));
    picojson::array list;
    list.emplace_back(full);
    for (const std::string& item : RecentRoms(settings))
    {
        if (_stricmp(item.c_str(), full.c_str()) != 0 && list.size() < kMaxRecent)
            list.emplace_back(item);
    }
    settings.Set("desktop_recent_roms", picojson::value(list));
}

// scripted and --no-sync runs stay off the network, unless a test asks for it
bool HasNetwork(const Options& opts)
{
    return (!opts.Hidden && !opts.NoSync) || SDL_getenv("MELONADE_TEST_WIFI");
}

// MakeConfiguration for a game, which keeps no rewind states in hardcore, nor does the firmware
std::shared_ptr<MelonDSAndroid::EmulatorConfiguration> MakeSessionConfiguration(const Options& opts, RendererType renderer, int scale,
    bool isWithoutRewind)
{
    auto config = MakeConfiguration(opts, renderer, scale);
    if (isWithoutRewind)
        config->rewindEnabled = 0;
    return config;
}

// how far back a GBA game's states go, as MakeConfiguration has it for a DS game
int GbaRewindSeconds(const RewindSettings& rewind)
{
    return RewindStateCount(rewind, {.IsGba = true}, ComputerRewindMemory()) * rewind.PeriodSeconds;
}

}

Frame* AcquireFrame(MelonDSAndroid::EmulatorCore& emu, std::optional<std::chrono::steady_clock::time_point> deadline, int64_t vsyncNs,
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
    messenger.OnFirmwareWrite = [this](const Firmware& firmware) { FirmwareChanges.OnWrite(firmware); };
}

WideCameraCallbacks GameSession::CameraCallbacks()
{
    Frontend::WideCameraCallbacks cameraCallbacks;
    cameraCallbacks.OnZoomPicked = [this](int session, float zoom)
    {
        if (session != WideSession || IsFirmware)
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
        if (Ds)
            Ds->updateWideCamera(x, zoom, y);
    };
    cameraCallbacks.GameScene = [this] { return Ds ? Ds->pollGameScene() : Gba ? Gba->getWideScene() : Frontend::GameScene::UNKNOWN; };
    // Render width the camera's zoom needs; setWideView takes it from any thread before the next frame.
    cameraCallbacks.OnRenderZoomNeeded = [this](int session, float zoom)
    {
        if (session != WideSession || !Ds)
            return;
        int width = WideLaunch.GetRenderWidth(WideShowWidth, zoom), margin = WideLaunch.GetRenderMargin(WideShowWidth, zoom);
        if (width == WideRenderWidth && margin == WideRenderMargin)
            return;
        WideRenderWidth = width;
        WideRenderMargin = margin;
        Ds->setWideView(width, margin);
        printf("wide camera: render zoom %g, width %d, margin %d\n", zoom, width, margin);
    };
    cameraCallbacks.OnGbaAreaNeeded = [this](const Frontend::GbaExpandArea& area)
    {
        if (Gba)
            SetExpandArea(*Gba, area);
    };
    // --wide-look's fixed band stays as it is
    cameraCallbacks.LookLimits = [this] { return Ds && !this->opts.WideLook ? Ds->getLookLimits() : 0; };
    cameraCallbacks.OnLookBandNeeded = [this](const MelonDSAndroid::LookBand& band)
    {
        if (Ds && !this->opts.WideLook)
            Ds->setLookBand(band);
    };
    return cameraCallbacks;
}

void GameSession::StartWidescreen(const RomConfig& game)
{
    std::optional<int> viewWidth = Frontend::EffectiveWideViewWidth(game.WideOff, game.WideViewWidth, opts.Core.WidescreenDefault);
    // the firmware is never wide
    if (opts.WideWidthArg && !IsFirmware)
        viewWidth = *opts.WideWidthArg == 256 ? std::nullopt : opts.WideWidthArg;
    bool cameraOn = opts.WideCameraArg.value_or(game.WideCamera);
    std::optional<int> maxWidth = opts.WideCameraMaxArg ? opts.WideCameraMaxArg : game.WideCameraMaxWidth;
    // the software renderer only does the normal width
    WideLaunch = Frontend::ResolveWidescreenLaunch(viewWidth, cameraOn, maxWidth, game.WideCameraReturnToCenter, game.WideCameraZoomOnText,
        Renderer != RendererType::Software);
    WideShowWidth = WideLaunch.IsWideSession() ? WideLaunch.ViewWidth : 0;
    WideStartZoom = opts.WideCameraZoomArg.value_or(game.ValidWideCameraZoom());
    WideSession++;
    // the app's getWideCameraSettings
    std::optional<Frontend::WideCameraSettings> settings;
    int maxRenderWidth = WideLaunch.GetMaxRenderWidth(WideShowWidth);
    if (WideLaunch.HasCamera(WideShowWidth))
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
    if (!WideLaunch.IsWideSession())
        printf("widescreen: off%s\n", viewWidth && Renderer == RendererType::Software ? " (the software renderer)" : "");
    else if (!settings)
        printf("widescreen: %d wide\n", WideShowWidth);
    else if (settings->IsLookOnly())
        printf("widescreen: %d wide, the camera on (no wider view to zoom out to, so it only looks around)\n", WideShowWidth);
    else
        printf("widescreen: %d wide, the camera on (up to %d, zoom %g: rendered %d wide, margin %d)\n", WideShowWidth, maxRenderWidth,
            WideStartZoom, WideRenderWidth, WideRenderMargin);
}

static_assert(Frontend::MAX_EXPAND_WIDTH == MelonDSAndroid::GbaWideView::MAX_WIDTH && Frontend::MAX_EXPAND_HEIGHT == MelonDSAndroid::GbaWideView::MAX_HEIGHT
    && Frontend::EXPAND_BORDER == MelonDSAndroid::GbaWideView::MAX_BORDER);

void GameSession::StartExpand(MelonDSAndroid::GbaCore& core)
{
    ExpandConfig = library.GetConfig(GameConfigKey);
    for (const auto& [key, value] : opts.RomConfigOverrides)
    {
        std::string error;
        ExpandConfig.Apply(key, value, error);
    }
    bool isWanted = opts.WideWidthArg ? *opts.WideWidthArg != 256 : ExpandConfig.GbaExpand;
    bool isKnown = MelonDSAndroid::GbaWideView::isKnown(core.getRomCrc32());
    IsExpandOn = isWanted && isKnown;
    if (!IsExpandOn)
    {
        printf("EXPAND: off%s\n", isWanted ? " (not a game it knows)" : "");
        return;
    }
    ExpandConfig.WideCamera = opts.WideCameraArg.value_or(ExpandConfig.WideCamera);
    WideStartZoom = opts.WideCameraZoomArg.value_or(ExpandConfig.ValidWideCameraZoom());
    WideSession++;
    LastWideWindow.reset();
    Camera.SetState({WideSession, std::nullopt, WideStartZoom});
    Camera.SetScriptRequest(Frontend::WideCameraRequest());
    int width = 0, height = 0;
    windows.SurfaceSize(0, width, height);
    SetExpandView(core, width, height);
    // the right stick pans the camera from the start of each game
    RightStickCamera = true;
}

std::optional<WideCameraSettings> GameSession::ExpandCameraSettings() const
{
    if (!ExpandConfig.WideCamera)
        return std::nullopt;
    return WideCameraSettings {.ShowWidth = ExpandView.ShowWidth, .ReturnsToCenter = ExpandConfig.WideCameraReturnToCenter,
        .ZoomsInOnText = ExpandConfig.WideCameraZoomOnText, .MaxWidth = ExpandView.GetMaxWidth(), .ShowHeight = ExpandView.ShowHeight,
        .Screen = Frontend::GBA_CAMERA_SCREEN};
}

void GameSession::SetExpandView(MelonDSAndroid::GbaCore& core, int width, int height)
{
    ExpandWindowW = width;
    ExpandWindowH = height;
    ExpandView = Frontend::GbaExpandView::ForBox(width, height);
    std::optional<WideCameraSettings> settings = ExpandCameraSettings();
    // a camera that's on keeps its zoom and asks for what the core has to draw with the next frame
    bool wasOn = Camera.IsEnabled();
    Camera.SetSettings(settings, WideStartZoom);
    if (!settings || !wasOn)
        SetExpandArea(core, settings ? ExpandView.GetCameraArea(WideStartZoom) : ExpandView.GetArea(1.f));
    printf("EXPAND: %d x %d shown%s\n", ExpandView.ShowWidth, ExpandView.ShowHeight, settings ? ", the camera on" : "");
}

void GameSession::SetExpandArea(MelonDSAndroid::GbaCore& core, const Frontend::GbaExpandArea& area)
{
    core.setWideView(true, area.Side, area.Rows, area.OffsetX, area.OffsetY);
    // a moving camera asks with every frame
    if (area.Side != ExpandArea.Side || area.Rows != ExpandArea.Rows)
        printf("EXPAND: %d columns at each side, %d rows above and below\n", area.Side, area.Rows);
    ExpandArea = area;
}

void GameSession::FollowWindowShape()
{
    if (!IsExpandOn || !Gba)
        return;
    int width = 0, height = 0;
    windows.SurfaceSize(0, width, height);
    if (width > 0 && height > 0 && (width != ExpandWindowW || height != ExpandWindowH))
        SetExpandView(*Gba, width, height);
}

void GameSession::UpdateConfiguration(MelonDSAndroid::MelonInstance& instance)
{
    instance.updateConfiguration(MakeSessionConfiguration(opts, Renderer, Scale, HardcoreNow() || IsFirmware));
    PrintRenderer = true;
}

void GameSession::PostDs(std::function<void(MelonDSAndroid::MelonInstance&)> command)
{
    if (Ds)
        emuThread.Post([ds = Ds, command = std::move(command)](MelonDSAndroid::EmulatorCore&) { command(*ds); });
}

void GameSession::SetRewind(const RewindSettings& rewind)
{
    if (Ds)
    {
        PostDs([this, rewind](MelonDSAndroid::MelonInstance& instance) { opts.Rewind = rewind; UpdateConfiguration(instance); });
        return;
    }
    opts.Rewind = rewind;
    if (Gba)
        Gba->setRewindSettings(rewind.IsEnabled && !HardcoreNow(), GbaRewindSeconds(rewind), rewind.PeriodSeconds);
}

bool GameSession::LoadRewind(MelonDSAndroid::EmulatorCore& core, int frame)
{
    if (core.isPlayingWithOthers())
    {
        fprintf(stderr, "multiplayer: a rewind is off, also during online play\n");
        return false;
    }
    if (!LoadRewindState(opts, core, Ds, frame))
        return false;
    // (a DS game's rewind makes none, as in the app)
    if (!Ds)
        BackUpAfterStateLoad(core);
    return true;
}

void GameSession::StartRewindAfterHardcore()
{
    if (!Emu || !IsRewindHeld || achievements.IsHardcoreSession())
        return;
    IsRewindHeld = false;
    if (Gba)
        SetRewind(opts.Rewind);
    else
        PostDs([this](MelonDSAndroid::MelonInstance& instance) { UpdateConfiguration(instance); });
}

bool GameSession::LoadState(MelonDSAndroid::EmulatorCore& core, const std::string& file)
{
    // here too, as a session can start while the load waits for the game's save
    if (core.isPlayingWithOthers())
    {
        fprintf(stderr, "multiplayer: loading a state is off, also during online play\n");
        return false;
    }
    if (!(Ds ? LoadStateFile(opts, *Ds, file) : LoadGbaStateFile(core, file)))
        return false;
    BackUpAfterStateLoad(core);
    return true;
}

bool GameSession::SaveState(MelonDSAndroid::EmulatorCore& core, const fs::path& file)
{
    return Ds ? SaveStateToPath(*Ds, file) : SaveGbaStateToPath(core, file);
}

void GameSession::BackUpAfterStateLoad(MelonDSAndroid::EmulatorCore& core)
{
    if (!BacksUpOnStateLoad)
        return;
    // the load wrote what the game had saved; still pending, that write failed and is tried again while a backup would read it
    if (Ds ? Ds->isNdsSavePending() : core.areSavesPending())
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

std::string GameSession::SavePathOf(const std::string& path) const
{
    fs::path save = PathFromUtf8(path).replace_extension(".sav");
    return PathToUtf8(temporaryProfile ? profileDir / "saves" / save.filename() : save);
}

bool GameSession::HardcoreNow()
{
    return achievements.GetSession().Active ? achievements.IsHardcoreSession() : BootHardcore.load();
}

bool GameSession::IsPlayingWithOthers() const
{
    return Emu && Emu->isPlayingWithOthers();
}

void GameSession::LeaveMultiplayer()
{
    if (Ds)
        Ds->getLanSession()->leave();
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

std::string GameSession::KeyMapping() const
{
    if (!Emu || IsFirmware)
        return "";
    return RunKeyMapping ? *RunKeyMapping : library.GetConfig(GameConfigKey).ControllerProfileId;
}

bool GameSession::PickKeyMapping(const std::string& id)
{
    if (!Emu || IsFirmware)
        return false;
    if (RunKeyMapping)
    {
        RunKeyMapping = id;
        return true;
    }
    RomConfig config = library.GetConfig(GameConfigKey);
    config.ControllerProfileId = id;
    return library.SetConfig(GameConfigKey, config);
}

void GameSession::ApplyKeyMapping()
{
    std::string id = KeyMapping();
    if (!id.empty() && !input.FindSet(id))
        printf("game settings: its key mapping %s isn't in input_profiles.json, so Default plays\n", id.c_str());
    // what the old mapping held
    if (input.PlaySet(id))
        KeyMask = 0;
}

void GameSession::TakeRunKeyMapping()
{
    RunKeyMapping.reset();
    for (const auto& [key, value] : opts.RomConfigOverrides)
    {
        RomConfig run;
        std::string error;
        if (key == "key-mapping" && run.Apply(key, value, error))
            RunKeyMapping = run.ControllerProfileId;
    }
}

LuaLaunch GameSession::MakeLuaLaunch(bool commandLine, MelonDSAndroid::LuaHost& host)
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
        fs::path first = Frontend::AbsolutePath(Frontend::PathFromUtf8(opts.LuaScriptPaths[0]), pathError);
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
    std::string gameCode, title;
    host.getLuaGameInfo(gameCode, title);
    launch.DataGameKey = Frontend::LuaScriptDataStore::GetGameKey(gameCode, GameConfigKey);
    // the app's areSaveStateLoadsAllowed: not in hardcore (where no script runs at all, as in the app)
    launch.AreStateLoadsAllowed = !BootHardcore.load();
    launch.HasLayouts = host.getLuaSystem() == MelonDSAndroid::LuaHost::System::Ds;
    return launch;
}

void GameSession::ResetGameView()
{
    // the camera off, its session over (a pick or a resize still on its way is dropped), and the scripts' requests with it
    WideSession++;
    Camera.SetState({WideSession, std::nullopt, 1.f});
    LastWideWindow.reset();
    IsExpandOn = false;
    CameraDragging = false;
    Picks.GameLayoutId.clear();
    Picks.GameRunLayoutId.reset();
    (void)input.PlaySet("");
    windows.SetOneScreen(false);
    windows.SetFrameShape({});
    ApplyLayout();
}

void GameSession::Stop()
{
    if (!Emu)
        return;
    OnSaveFinished = nullptr;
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
    Ds = nullptr;
    Gba = nullptr;
    FirmwareChanges.Close();
    messenger.Mic->EndGame();
    HasMotionPak = false;
    Backups.MarkStopped();
    // the achievements' game unloaded, now that no frame can run
    achievements.EndSession();
    OnAchievementSessionEnd();
    BootHardcore = false;
    // the scripts' last storage saved, their requests undone, and their events still on the way dropped
    messenger.EndLuaSession();
    luaSession.End();
    RomPath.clear();
    IsFirmware = false;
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

void GameSession::TakeSettings()
{
    ApplySettings(opts, settings);
    Renderer = opts.Renderer;
    Scale = opts.Scale;
    presenter.SetRendererConfig(opts.Render);
    // what the library waited to write (its last focused game)
    settings.SaveIfChanged();
}

bool GameSession::FailBoot()
{
    BootHardcore = IsRewindHeld = IsFirmware = false;
    if (GameNet)
        DisconnectNet(*GameNet);
    FirmwareChanges.Close();
    ResetGameView();
    return false;
}

std::unique_ptr<MelonDSAndroid::MelonInstance> GameSession::MakeInstance(std::unique_ptr<NDSArgs> args)
{
    // Set Comp1x before the first frame so the run's frames do not depend on when the UI first presents.
    MelonDSAndroid::setHalvesAt1xSupported(presenter.CanDrawHalvesAt1x(windows.SurfaceCount()));
    GameNet = MakeNet(HasNetwork(opts));
    auto instance = std::make_unique<MelonDSAndroid::MelonInstance>(0, MakeSessionConfiguration(opts, Renderer, Scale, BootHardcore || IsFirmware),
        std::move(args), GameNet, std::make_unique<MelonDSAndroid::ScreenshotRenderer>(ScreenshotBuffer.data()), opts.ConsoleType);
    // the SPU starts at 16 bits whatever its arguments say
    instance->getNds()->SPU.SetDegrade10Bit(opts.Core.BitDepth);
    // the window draws every frame, so nothing reads the picture ids
    instance->getNds()->GPU.SkipScreen = 0;
    instance->setDebugOverrides(ApplySwitches(opts, *instance->getNds()));
    return instance;
}

bool GameSession::BootFirmware(bool isDsi)
{
    BootError.clear();
    std::string dsDir = settings.GetString("bios_dir", ""), dsiDir = settings.GetString("dsi_bios_dir", "");
    if (dsDir.empty() || (isDsi && dsiDir.empty()))
    {
        BootError = isDsi ? "The DSi firmware needs your own DS and DSi BIOS and firmware (Settings > BIOS and firmware)"
                          : "The DS firmware needs your own BIOS and firmware (Settings > BIOS and firmware)";
        return false;
    }
    Stop();
    TakeSettings();
    IsFirmware = true;
    opts.ConsoleType = isDsi ? 1 : 0;
    // with these whatever use_custom_bios and show_bios say, as there's no game to go to directly
    opts.BiosDir = dsDir;
    opts.BootScreen = true;
    opts.HasMemoryExpansion = false;
    opts.DoubleArm9Clock = false;
    GameConfigKey.clear();
    ApplyLayout();
    RomConfig none;
    none.WideOff = true;
    StartWidescreen(none);

    std::unique_ptr<NDSArgs> args = BuildArgs();
    if (!args)
    {
        if (BootError.empty())
            BootError = "The DS BIOS didn't load (bios9.bin and bios7.bin in the DS BIOS folder)";
        return FailBoot();
    }
    auto instance = MakeInstance(std::move(args));
    if (!instance->bootFirmware())
    {
        BootError = "This BIOS and firmware can't start without a game (it takes bios9.bin, bios7.bin and firmware.bin of a DS)";
        return FailBoot();
    }
    // no scripts either, which belong to games
    luaSession.Start(instance->getLuaEngine(), LuaLaunch(), windows.IsSwapped());
    Emu = Ds = instance.get();
    metadata.GameStarted();
    ResetRun();
    printf("firmware: %s\n", isDsi ? "DSi" : "DS");
    RunInstance(std::move(instance));
    RaLoadSettled = true;
    audio.SetInstance(Emu);
    audio.SetRunning(true);
    return true;
}

std::string GameSession::SaveClashOf(const std::string& path, bool commandLine) const
{
    // --sav names a file of its own
    if (commandLine && !opts.SavePath.empty())
        return "";
    return FindSaveClashBeside(PathFromUtf8(path));
}

bool GameSession::Boot(const std::string& path, bool commandLine, std::string romFile)
{
    // before the game that runs now is stopped for nothing, and before anything is unpacked, made or backed up
    BootError = SaveClashOf(path, commandLine);
    if (!BootError.empty())
    {
        fprintf(stderr, "can't start %s: %s\n", path.c_str(), BootError.c_str());
        return false;
    }
    if (Backups.IsRestoring(PathFromUtf8(SavePathOf(path))))
    {
        BootError = RESTORING_TEXT;
        return false;
    }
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
    TakeSettings();
    // an unpacked ROM keeps its ending
    if (SystemOfRomName(romFile) == RomSystem::Gba)
        return BootGba(path, romFile, commandLine);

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

    std::unique_ptr<NDSArgs> args = BuildArgs();
    if (!args)
        return FailBoot();

    DecideHardcore();
    opts.DoubleArm9Clock = opts.DoubleArm9Arg || game.DoubleArm9Clock;
    opts.HasMemoryExpansion = GbaSlotOf(game, commandLine) == RomConfig::GbaSlot::MemoryExpansion;
    auto instance = MakeInstance(std::move(args));
    if (!LoadCartAndSave(*instance, path, romFile, commandLine))
        return FailBoot();
    LoadGbaSlot(*instance, game, commandLine);
    // MicInput's sources are RomConfig's after its Default, which gives -1
    messenger.Mic->SetGameSource((int)game.Mic - (int)RomConfig::MicSource::None);
    MelonDSAndroid::MelonInstance* ds = instance.get();
    StartSession(std::move(instance), ds, nullptr, path, romFile, commandLine, identity.RaHash);
    return true;
}

void GameSession::DecideHardcore()
{
    BootHardcore = achievements.WouldStartHardcore(settings.GetBool("ra_hardcore_enabled", false));
    IsRewindHeld = BootHardcore;
}

bool GameSession::BootGba(const std::string& path, const std::string& romFile, bool commandLine)
{
    // the whole ROM's MD5, which the library already has for the games it lists
    std::string raHash = library.IdentityFor(path, romFile).RaHash;
    GameConfigKey = Library::ConfigKey(raHash, path);
    // what Stop leaves of a DS game
    GameNet = nullptr;
    DecideHardcore();
    std::optional<std::string> savePath = PrepareSave(path, RomSystem::Gba, commandLine);
    if (!savePath)
        return FailBoot();
    auto core = std::make_unique<MelonDSAndroid::GbaCore>(ScreenshotBuffer.data(), opts.Rewind.IsEnabled && !BootHardcore, GbaRewindSeconds(opts.Rewind),
        opts.Rewind.PeriodSeconds, MelonDSAndroid::frontendContext.eventMessenger);
    core->setLuaDrawingsInScreenshots(opts.Toggles.LuaDrawingsInScreenshots);
    // an empty save for a new game, as in the app; loadRom itself takes a read-only one
    if (EnsureFile(PathFromUtf8(*savePath)) && Platform::CheckFileWritable(*savePath) && core->loadRom(romFile, *savePath))
    {
        MelonDSAndroid::GbaCore* gba = core.get();
        StartExpand(*gba);
        StartSession(std::move(core), nullptr, gba, path, romFile, commandLine, raHash);
        return true;
    }
    BootError = SaveProblem(*savePath);
    fprintf(stderr, "can't load GBA ROM %s with the save %s (%s)\n", romFile.c_str(), savePath->c_str(),
        BootError.empty() ? "not a ROM mGBA takes, or a file it can't read or write" : BootError.c_str());
    Backups.MarkStopped();
    return FailBoot();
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
        if (opts.DsiBiosDir.empty() || opts.BiosDir.empty())
        {
            fprintf(stderr, "DSi mode needs the custom BIOS on, with the DS BIOS folder and the DSi BIOS folder (bios9.bin, bios7.bin, "
                "firmware.bin, nand.bin) set\n");
            BootError = "DSi mode needs the custom BIOS and the DSi BIOS folder (Settings > BIOS and firmware)";
            return nullptr;
        }
        const std::string& ds = opts.BiosDir;
        const std::string& dsi = opts.DsiBiosDir;
        opts.Dsi = {dsi + "/bios9.bin", dsi + "/bios7.bin", dsi + "/firmware.bin", dsi + "/nand.bin", ds + "/bios9.bin", ds + "/bios7.bin"};
        auto config = MakeConfiguration(opts, Renderer, Scale);
        config->userInternalFirmwareAndBios = false;
        if (!IsFirmwareFileUsable(opts.Dsi.Firmware))
        {
            BootError = "The DSi firmware.bin is missing or damaged";
            return nullptr;
        }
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
    args->Interpolation = opts.Core.Interpolation;
    bool haveFirmware = opts.ConsoleType == 1;
    if (opts.ConsoleType == 0 && !Frontend::LoadBiosDir(opts.BiosDir, *args, haveFirmware))
        return nullptr;
    SetUpFirmware(*args, haveFirmware);
    if (!haveFirmware && opts.BootScreen)
    {
        fprintf(stderr, "--boot-screen needs the official BIOS and firmware (--bios)\n");
        opts.BootScreen = false;
    }
    return args;
}

void GameSession::SetUpFirmware(NDSArgs& args, bool isDump)
{
    FirmwareProfile profile = ReadFirmwareProfile(settings);
    fs::path file;
    if (isDump)
    {
        // named by the dump as it is, so before the changes go over it
        file = DumpFirmwareFile(profileDir, args.Firmware);
        if (ApplyFirmwareFile(file, args.Firmware))
            printf("firmware: your dump with the changes in %s\n", PathToUtf8(file).c_str());
        if (profile.RandomizesDumpMac)
            RandomizeMac(args.Firmware);
    }
    else
    {
        file = PrepareGeneratedFirmwareFile(profileDir);
        auto config = MakeConfiguration(opts, Renderer, Scale);
        config->userInternalFirmwareAndBios = true;
        config->firmwareConfiguration = MakeFirmwareConfiguration(profile);
        auto built = MelonDSAndroid::BuildArgsFromConfiguration(*config, 0);
        args.Firmware = built && *built ? std::move((*built)->Firmware) : Firmware(0);
    }
    FirmwareChanges.Open(file, args.Firmware);
}

bool GameSession::AreSavesPending()
{
    return Emu && (Emu->areSavesPending() || FirmwareChanges.IsPending());
}

std::string GameSession::FailedSavePath() const
{
    return Emu ? Emu->getFailedSavePath() : "";
}

void GameSession::AfterSave(std::function<void()> then)
{
    bool isWaiting = OnSaveFinished != nullptr;
    OnSaveFinished = std::move(then);
    if (isWaiting)
        return;
    emuThread.PostAfterSave([this](MelonDSAndroid::EmulatorCore&)
    {
        messenger.Post([this]
        {
            if (auto finished = std::exchange(OnSaveFinished, nullptr))
                finished();
        });
    });
}

bool GameSession::WriteSaves()
{
    if (!Emu)
        return true;
    bool wasRunning = !emuThread.IsPaused();
    LeaveMultiplayer();
    emuThread.Pause(false);
    bool areWritten = false;
    std::atomic_bool isDone = false;
    // on its thread, as a pause asked for just now may not have parked it, and a thread that parks touches the save too
    emuThread.Post([&](MelonDSAndroid::EmulatorCore& core)
    {
        areWritten = core.writeSaves();
        isDone = true;
    });
    while (!isDone)
    {
        // the thread may wait for this one meanwhile
        messenger.Drain();
        SDL_Delay(1);
    }
    if (!areWritten && wasRunning)
        emuThread.Resume();
    return areWritten;
}

RomConfig::GbaSlot GameSession::GbaSlotOf(const RomConfig& game, bool commandLine) const
{
    if (!commandLine || opts.GbaRomPath.empty())
        return game.Gba;
    return opts.GbaRomPath == "rumble" ? RomConfig::GbaSlot::RumblePak : RomConfig::GbaSlot::GbaRom;
}

std::optional<std::string> GameSession::PrepareSave(const std::string& path, RomSystem system, bool commandLine)
{
    // Test runs copy the save into the temp profile so they never write a real save.
    std::string savePath = SavePathOf(path);
    if (commandLine && !opts.SavePath.empty())
        savePath = opts.SavePath;
    else if (temporaryProfile)
    {
        fs::path copy = Frontend::PathFromUtf8(savePath), real = Frontend::PathFromUtf8(path).replace_extension(".sav");
        std::error_code saveError;
        MakeFolders(copy.parent_path(), saveError);
        if (!fs::exists(copy, saveError) && fs::exists(real, saveError))
            fs::copy_file(real, copy, saveError);
    }
    // from here a restore of this save is refused
    if (!Backups.MarkRunning(PathFromUtf8(savePath)))
    {
        BootError = RESTORING_TEXT;
        return std::nullopt;
    }
    std::error_code sizeError;
    uint64_t saveSize = FileSize(PathFromUtf8(savePath), sizeError);
    // loadRom refuses it too, but only after a backup that could push out older ones
    if (system == RomSystem::Gba && !sizeError && saveSize > (uint64_t)MelonDSAndroid::GbaCore::MAX_SAVE_BYTES)
    {
        BootError = BIG_SAVE_TEXT;
        fprintf(stderr, "can't load the save %s (%s)\n", savePath.c_str(), BIG_SAVE_TEXT);
        Backups.MarkStopped();
        return std::nullopt;
    }
    RunningSave = savePath;
    ApplySaveBackupSettings();
    // before the core has the .sav, so nothing writes it: the last game's writer ended with it
    if (settings.GetBool("save_backup_on_game_start", true))
        (void)Backups.BackUp(PathFromUtf8(savePath), SaveBackupsToKeep());
    // after the backup, whose prune could take a kept one at once
    Backups.SettleLeftovers(PathFromUtf8(savePath));
    return savePath;
}

bool GameSession::LoadCartAndSave(MelonDSAndroid::MelonInstance& instance, const std::string& path, const std::string& romFile, bool commandLine)
{
    std::optional<std::string> prepared = PrepareSave(path, RomSystem::Ds, commandLine);
    if (!prepared)
        return false;
    const std::string& savePath = *prepared;
    std::vector<u8> sav;
    if (ReadFile(savePath, sav) && !sav.empty())
        printf("save: %s\n", savePath.c_str());
    // an empty save for a new game, as in the app, since MelonInstance only loads a ROM with one there
    if (!EnsureFile(PathFromUtf8(savePath)) || !instance.loadRom(romFile, savePath))
    {
        BootError = SaveProblem(savePath);
        fprintf(stderr, "can't load ROM %s with the save %s (%s)\n", romFile.c_str(), savePath.c_str(),
            BootError.empty() ? "not a DS ROM the core can parse, or a file it can't read or write" : BootError.c_str());
        Backups.MarkStopped();
        return false;
    }
    return true;
}

void GameSession::LoadGbaSlot(MelonDSAndroid::MelonInstance& instance, const RomConfig& game, bool commandLine)
{
    // The GBA slot: the command line's --gba for its game, else the game's own setting (empty by default, as in the app)
    using Slot = Frontend::RomConfig::GbaSlot;
    Slot slot = GbaSlotOf(game, commandLine);
    HasMotionPak = slot == Slot::MotionPakHomebrew || slot == Slot::MotionPakRetail;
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
    {
        fprintf(stderr, "GBA slot: no GBA ROM chosen, so it's empty\n");
        BootError = "The GBA slot is empty. No GBA ROM is chosen for it";
    }
    else if (slot == Slot::GbaRom)
    {
        // its save next to it, as --gba has always done
        std::string gbaSave = Frontend::PathToUtf8(Frontend::PathFromUtf8(gbaRom).replace_extension(".sav"));
        std::string clash = FindSaveClashBeside(PathFromUtf8(gbaRom), true);
        std::error_code noSave;
        // whatever the names: the game's own ROM in its slot, --sav, or an ending the check doesn't know
        if (clash.empty() && fs::equivalent(PathFromUtf8(RunningSave), PathFromUtf8(gbaSave), noSave))
            clash = PathToUtf8(PathFromUtf8(gbaRom).filename()) + " would use the save file of the DS game. Rename it to use it there.";
        if (!clash.empty())
        {
            fprintf(stderr, "GBA slot: empty, as %s\n", clash.c_str());
            BootError = "The GBA slot is empty. " + clash;
            return;
        }
        // after the check, as they'd be another game's otherwise
        Backups.SettleLeftovers(PathFromUtf8(gbaSave));
        const char* reason = nullptr;
        // (checked first, so no save is made beside a ROM that isn't there)
        if (IsMissing(PathFromUtf8(gbaRom)))
            reason = "Its ROM is missing";
        else if (!EnsureFile(PathFromUtf8(gbaSave)))
            reason = "Its save can't be made";
        else if (!instance.loadGbaRom(gbaRom, gbaSave))
            reason = "Its ROM is damaged or can't be read";
        if (!reason)
        {
            printf("GBA slot: %s\n", gbaRom.c_str());
            return;
        }
        std::string problem = SaveProblem(gbaSave);
        if (problem.empty())
            problem = reason;
        fprintf(stderr, "GBA slot: empty, as %s can't be used with the save %s (%s)\n", gbaRom.c_str(), gbaSave.c_str(), problem.c_str());
        BootError = "The GBA slot is empty. " + problem;
    }
    else if (HasMotionPak)
    {
        slot == Slot::MotionPakRetail ? instance.loadMotionPakRetail() : instance.loadMotionPakHomebrew();
        printf("GBA slot: %s\n", RomConfig::GbaSlotName(slot));
    }
}

void GameSession::StartSession(std::unique_ptr<MelonDSAndroid::EmulatorCore> instance, MelonDSAndroid::MelonInstance* ds, MelonDSAndroid::GbaCore* gba, const std::string& path,
    const std::string& romFile, bool commandLine, const std::string& raHash)
{
    if (BootHardcore && commandLine && !opts.LuaScriptPaths.empty())
        fprintf(stderr, "ra: --lua-script ignored in hardcore mode\n");
    // the scripts, before the emulator thread starts, whose core's start() loads them with the game
    MelonDSAndroid::LuaHost& luaHost = ds ? static_cast<MelonDSAndroid::LuaHost&>(*ds) : *gba;
    luaSession.Start(instance->getLuaEngine(), BootHardcore ? Frontend::LuaLaunch() : MakeLuaLaunch(commandLine, luaHost), windows.IsSwapped());
    Emu = instance.get();
    Ds = ds;
    Gba = gba;
    RomPath = path;
    TakeRunKeyMapping();
    ApplyKeyMapping();
    CommandLineGame = commandLine;
    // no sync while a game runs (one running stops), as the app's EmulatorViewModel
    metadata.GameStarted();
    SetSlots(path, commandLine);
    ResetRun();
    AddRecentRom(settings, path);
    library.MarkPlayed(path);
    if (romFile != path)
        printf("game: %s (unpacked to %s)\n", path.c_str(), romFile.c_str());
    else
        printf("game: %s\n", path.c_str());
    OnGameReady(romFile);
    RunInstance(std::move(instance));
    RaLoadSettled = false;
    // the achievements' session, once the thread can take what it posts: its game loads by hash, with hardcore fixed from here on
    achievements.SetRichPresence(settings.GetBool("ra_rich_presence", true));
    achievements.BeginSession(raHash, settings.GetBool("ra_hardcore_enabled", false));
    audio.SetInstance(Emu);
    audio.SetRunning(true);
    PlayTime.Start(path);
}

void GameSession::SetSlots(const std::string& path, bool commandLine)
{
    // --state-dir for the command line's game only; otherwise next to the ROM, or in a test run in the profile
    fs::path stateDir = commandLine && !opts.StateDir.empty() ? Frontend::PathFromUtf8(opts.StateDir)
        : temporaryProfile ? profileDir / "states" : fs::path();
    if (!stateDir.empty())
    {
        std::error_code dirError;
        MakeFolders(stateDir, dirError);
    }
    Slots.SetGame(Frontend::PathFromUtf8(path), Ds ? RomSystem::Ds : RomSystem::Gba, stateDir, profileDir);
}

void GameSession::ResetRun()
{
    CurrentFrame = 0;
    PresentedThisGame = 0;
    Stats = {};
    StatsLabel = Ds ? RendererName(Renderer) : GBA_CORE_NAME;
    PrintRenderer = true;
    LastShadowMode = 0;
    LastScene = -2;
    ScriptTouching = false;
    StopRequested = false;
    windows.SetOneScreen(!Ds);
    Frontend::FrameView planned;
    if (!Ds)
    {
        planned.TopWidth = MelonDSAndroid::GbaCore::SCREEN_WIDTH;
        planned.OneScreenHeight = MelonDSAndroid::GbaCore::SCREEN_HEIGHT;
        if (IsExpandOn)
        {
            planned.TopWidth += 2 * ExpandArea.Side;
            planned.TopMargin = ExpandArea.Rows;
            if (Camera.IsEnabled())
                planned.Window = Frontend::WideWindow::Centered(ExpandView.ShowWidth, planned.TopWidth, planned.TopScreenHeight(), ExpandView.ShowHeight,
                    Frontend::GBA_CAMERA_SCREEN);
        }
    }
    else
    {
        bool wide = Renderer != RendererType::Software && opts.WideWidth != 256;
        planned.TopWidth = wide ? opts.WideWidth : 256;
        planned.TopMargin = wide ? opts.WideMargin : 0;
        // the camera's first window, the middle of the frame at its start zoom
        if (wide && Camera.IsEnabled())
            planned.Window = Frontend::WideWindow::Centered(WideShowWidth, opts.WideWidth, planned.TopScreenHeight());
    }
    windows.SetFrameShape(planned);
    RefreshTouchRect();
}

void GameSession::RunInstance(std::unique_ptr<MelonDSAndroid::EmulatorCore> instance)
{
    emuThread.SetFastForwardSpeed(opts.FastForwardSpeed);
    EmulatorThread::Callbacks hooks = callbacks;
    // whatever ended the thread: a packet that arrives while the instance goes finds no queue
    hooks.OnStop = [net = GameNet, stop = callbacks.OnStop](MelonDSAndroid::EmulatorCore& ended)
    {
        if (net)
            DisconnectNet(*net);
        if (stop)
            stop(ended);
    };
    emuThread.Start(emuWindow, emuContext, std::move(instance), Ds, std::move(hooks));
}

}
