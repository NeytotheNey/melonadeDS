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
#include "FirmwareProfile.h"
#include "Input.h"
#include "Library.h"
#include "MetadataSync.h"
#include "MicInput.h"
#include "NetSetup.h"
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
constexpr const char* DEAD_LINK_TEXT = "Its save is a link that leads to no file";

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
    instance.updateConfiguration(MakeSessionConfiguration(opts, Renderer, Scale, HardcoreNow() || IsFirmware));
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
        (void)Backups.BackUp(PathFromUtf8(PlayedSave), KeptOnStateLoad);
}

void GameSession::ApplySaveBackupSettings()
{
    KeptOnStateLoad = SaveBackupsToKeep();
    RunningKeeper.SetKeep(KeptOnStateLoad);
    BacksUpOnStateLoad = settings.GetBool("save_backup_on_state_load", true);
}

int GameSession::SaveBackupsToKeep() const
{
    return settings.GetInt("save_backups_to_keep", SAVE_BACKUPS_KEPT);
}

bool GameSession::HasOwnSaveFolder() const
{
    return settings.IsOverridden("sram_dir") || settings.IsOverridden("use_rom_dir");
}

std::map<std::string, SaveRecord> GameSession::SaveRecords() const
{
    std::map<std::string, SaveRecord> records;
    if (!std::exchange(HasReadUnstored, true) && !IsMissing(UnstoredFile()) && !ReadSaveRecords(UnstoredFile(), UnstoredRecords))
        fprintf(stderr, "saves: %s can't be read\n", PathToUtf8(UnstoredFile()).c_str());
    if (library.Database().IsOpen() && !library.Database().LoadSaveRecords(records))
    {
        // a new table from the next store on, or every start would ask again
        records.clear();
        bool isAside = library.Database().SetSaveRecordsAside();
        HasLostRecords = UnstoredRecords.empty();
        fprintf(stderr, "saves: which save each game used last can't be read%s\n", isAside ? ", so it starts over" : "");
    }
    for (const auto& [path, record] : UnstoredRecords)
        records[path] = record;
    return records;
}

fs::path GameSession::UnstoredFile() const
{
    return profileDir / "game-saves.json";
}

void GameSession::KeepUnstored()
{
    if (UnstoredRecords.empty())
        SaveFiles::Remove(UnstoredFile());
    else if (!WriteSaveRecords(UnstoredFile(), UnstoredRecords))
        fprintf(stderr, "saves: which save a game uses is only known for this run\n");
}

void GameSession::StoreRecord(const std::string& path, const SaveRecord& record)
{
    if (!library.Database().StoreSaveRecord(path, record))
        UnstoredRecords[path] = record;
    else if (!UnstoredRecords.erase(path))
        return;
    KeepUnstored();
}

void GameSession::DropRecords(const std::vector<std::string>& paths)
{
    if (paths.empty())
        return;
    if (!library.Database().DeleteSaveRecords(paths))
        fprintf(stderr, "saves: %zu games still remember a save that isn't theirs anymore\n", paths.size());
    size_t dropped = 0;
    for (const std::string& path : paths)
        dropped += UnstoredRecords.erase(path);
    if (dropped)
        KeepUnstored();
}

void GameSession::NoteSaves(const std::vector<KnownSave>& saves)
{
    if (saves.empty())
        return;
    for (auto& [path, record] : SaveRecords())
    {
        bool isNews = false;
        for (const KnownSave& save : saves)
            isNews = NoteContent(record, save) || isNews;
        if (isNews)
            StoreRecord(path, record);
    }
}

void GameSession::NotePut(const std::string& path, const SaveId& from, const KnownSave& now)
{
    const std::map<std::string, SaveRecord> records = SaveRecords();
    auto own = records.find(Library::NormalizePath(path));
    if (own != records.end() && (own->second.Used.Is(from) || own->second.Used.Is(now.Id)))
    {
        SaveRecord record = own->second;
        // the old place's stays known, so it's no news when its folder is back as it was
        if (record.Used.Is(from) && !from.Is(now.Id))
            record.Known.push_back({record.Used, record.Left});
        std::erase_if(record.Known, [&](const KnownSave& known) { return known.Id.Is(now.Id); });
        record.Used = now.Id;
        record.Left = now.Content;
        record.HadData = true;
        record.Known.push_back(now);
        StoreRecord(own->first, record);
    }
    NoteSaves({now});
}

void GameSession::ForgetSavesIn(const std::vector<SaveFolder>& folders)
{
    std::vector<std::string> games;
    for (const auto& [path, record] : SaveRecords())
    {
        SaveFolder used {PathFromUtf8(record.Used.File).parent_path(), record.Used.Place};
        if (std::any_of(folders.begin(), folders.end(), [&](const SaveFolder& folder) { return IsSameFolder(folder, used); }))
            games.push_back(path);
    }
    DropRecords(games);
}

SaveQuery GameSession::SaveQueryOf(const std::string& path) const
{
    SaveQuery query;
    const std::string own = Library::NormalizePath(path);
    query.ProfileDir = profileDir;
    query.Playing = RunningKeeper.Folder();
    query.Settings = SaveSettings::Read(settings);
    std::map<std::string, SaveQuery::Namesake> games;
    // held, as a scan can put another list in its place meanwhile
    std::shared_ptr<const std::vector<LibraryEntry>> entries = library.Entries();
    for (const LibraryEntry& entry : *entries)
    {
        // from 100 ns since 1601 to seconds since 1970
        if (SharesSaveName(entry.Path, own))
            games[entry.Path] = {entry.Path, entry.FileSize, entry.FileTime / 10000000 - 11644473600, std::nullopt};
    }
    for (const std::string& recent : RecentRoms(settings))
    {
        if (SharesSaveName(recent, own))
            games.try_emplace(recent, SaveQuery::Namesake {recent, 0, 0, std::nullopt});
    }
    for (const auto& [rom, record] : SaveRecords())
    {
        if (rom == own && !HasOwnSaveFolder())
            query.Own = record;
        if (SharesSaveName(rom, own) || SharesSaveName(record.Used.File, own))
            games[rom] = {rom, record.RomSize, record.RomTime, record};
    }
    games.erase(own);
    for (auto& [rom, game] : games)
        query.Namesakes.push_back(std::move(game));
    // with a save folder the save's whole path is remembered
    query.Rom = PathFromUtf8(IsTouched(query) || !WorkingSave::FoldersIn(profileDir).empty() ? own : path);
    return query;
}

fs::path GameSession::TestSaveOf(const std::string& path) const
{
    return profileDir / "saves" / PathFromUtf8(path).replace_extension(".sav").filename();
}

bool GameSession::IsRunning(const std::string& path) const
{
    return Emu && Library::NormalizePath(path) == Library::NormalizePath(RomPath);
}

std::function<std::optional<fs::path>()> GameSession::BackedUpSaveFinder(const std::string& path) const
{
    // the game goes on with the save it opened, whatever the settings are by now
    if (IsRunning(path) && !(CommandLineGame && !opts.SavePath.empty()))
        return [save = PathFromUtf8(RunningSave)] { return std::optional(save); };
    if (temporaryProfile)
        return [save = TestSaveOf(path)] { return std::optional(save); };
    return [query = SaveQueryOf(path), probe = Probe]() mutable -> std::optional<fs::path>
    {
        SaveSearch search = SearchSaves(query, probe);
        const FoundSave& save = SaveWithBackups(search, query.Own);
        if (save.State != SaveState::Unreachable)
            return PathFromUtf8(save.Id.File);
        fprintf(stderr, "save backup: %s can't be reached\n", save.Id.File.c_str());
        return std::nullopt;
    };
}

StartRequest GameSession::RequestFor(const std::string& path, bool commandLine) const
{
    StartRequest request;
    if (commandLine)
    {
        request.SavArg = PathFromUtf8(opts.SavePath);
        request.StateDirArg = PathFromUtf8(opts.StateDir);
    }
    if (temporaryProfile)
    {
        request.TestSave = TestSaveOf(path);
        request.TestStates = profileDir / "states";
    }
    return request;
}

StartFiles GameSession::PrepareNow(const std::string& path, bool commandLine, const std::optional<SaveAnswer>& answer)
{
    StartOptions options {settings.GetBool("save_backup_on_game_start", true), SaveBackupsToKeep()};
    StartFiles files = PrepareStart(SaveQueryOf(path), RequestFor(path, commandLine), answer, options, Probe);
    NoteSaves(files.LeftAs);
    return files;
}

void GameSession::PrepareBoot(const std::string& path, bool commandLine, const std::optional<SaveAnswer>& answer, SearchWait wait,
    std::function<void(std::shared_ptr<StartFiles> files)> found)
{
    SaveQuery query = SaveQueryOf(path);
    if (!IsTouched(query) && WorkingSave::FoldersIn(profileDir).empty())
    {
        found(nullptr);
        return;
    }
    if (IsSaveRestoring(path))
    {
        // Boot says so
        found(nullptr);
        return;
    }
    StartingGame = Library::NormalizePath(path);
    StartOptions options {settings.GetBool("save_backup_on_game_start", true), SaveBackupsToKeep()};
    // (the threads in the folders are the probe's own; this one waits for them, and not longer than the limits)
    Backups.Run([this, query = std::move(query), request = RequestFor(path, commandLine), answer, options, probe = Probe, wait, found = std::move(found)]() mutable
    {
        auto files = std::make_shared<StartFiles>(PrepareStart(std::move(query), request, answer, options, probe, wait));
        messenger.Post([this, files, found = std::move(found)]
        {
            StartingGame.clear();
            NoteSaves(files->LeftAs);
            found(files);
        });
    });
}

bool GameSession::IsSaveRestoring(const std::string& path)
{
    fs::path beside = PathFromUtf8(path).replace_extension(".sav");
    return RestoringGame == Library::NormalizePath(path) || Backups.IsRestoring(temporaryProfile ? TestSaveOf(path) : beside);
}

bool GameSession::Accept(const std::shared_ptr<StartFiles>& files)
{
    const SaveDecision& decision = files->Plan.Save;
    if (decision.What == SaveDecision::Kind::Use)
        return true;
    // (the next try finds these done)
    for (const std::string& notice : files->Notices)
        OnSaveNotice(notice);
    BootError = decision.Error;
    if (decision.What == SaveDecision::Kind::Ask)
        Question = files;
    std::string error = BootError;
    std::replace(error.begin(), error.end(), '\n', ' ');
    fprintf(stderr, "saves: the game isn't started: %s (%s)\n", error.c_str(), decision.Log.c_str());
    return false;
}

void GameSession::KeepSave(int64_t nowMs)
{
    if (!Emu)
        return;
    RunningKeeper.Update(Probe, nowMs, Emu->isNdsSavePending());
    const bool isFull = RunningKeeper.IsActive() && RunningKeeper.IsProfileFull(nowMs);
    const bool isFullNews = isFull != std::exchange(IsToldFull, isFull);
    if (isFullNews && !isFull)
        OnSaveNotice("The game can save again");
    else if (isFullNews)
    {
        const std::string folder = PathToUtf8(WorkingSavesFolder(profileDir));
        fprintf(stderr, "saves: %s can't be written, so what the game saves is lost with it\n", folder.c_str());
        OnSaveLost("The game can't save", "With a save folder set, the app keeps what a game saves in its own folder first, and nothing can be written there "
            "now. Is the disk full?\n\n" + folder + "\n\nMake room while the game runs, and what it saved is written by itself. If you quit first, it's lost.");
    }
    StatesWatch.Update(Probe, nowMs);
    const SaveKeeper::Trouble trouble = RunningKeeper.State();
    // the save's folder can have states too
    const fs::path saveFolder = PathFromUtf8(RunningSave).parent_path();
    bool isNews = false;
    if (RunningKeeper.IsActive() && saveFolder != StatesFolder.Path)
        isNews = Slots.SetAway(saveFolder, RunningKeeper.IsSilent(nowMs));
    if (!StatesFolder.Path.empty())
        isNews = Slots.SetAway(StatesFolder.Path, StatesWatch.IsSilent(nowMs)) || isNews;
    if (isNews)
        OnSlotsChanged();
    if (trouble == ToldTrouble)
        return;
    const char* const texts[] = {"is in its folder again", "waits: its folder can't be reached", "waits: it can't be written", "waits: something else changed the file"};
    printf("saves: the save for %s %s\n", RunningSave.c_str(), texts[(int)trouble]);
    ToldTrouble = trouble;
    OnSaveTrouble(trouble);
}

void GameSession::FinishSave()
{
    if (!RunningKeeper.IsActive())
        return;
    SaveKeeper::Ending ending = RunningKeeper.End(Probe, std::chrono::seconds(2), settings.GetBool("save_backup_on_game_start", true));
    if (ending.IsCutOff)
        OnSaveLost("The game's last save is lost", "It couldn't be written into the app's own folder. Is the disk full?\n\n" + PathToUtf8(WorkingSavesFolder(profileDir))
            + "\n\nThe save from before it counts, if there is one. Make room before you play on.");
    if (ending.IsWaiting)
    {
        const std::string folder = PathToUtf8(PathFromUtf8(RunningSave).parent_path());
        printf("saves: the save of %s waits in the profile for %s\n", RomPath.c_str(), folder.c_str());
        OnSaveNotice("The save of " + PathToUtf8(PathFromUtf8(RomPath).stem()) + " waits for its folder: Settings > Saves");
    }
    if (!RunningRecord)
        return;
    SaveRecord record = std::move(*RunningRecord);
    RunningRecord.reset();
    record.Left = ending.Left;
    record.HadData = record.HadData || ending.IsWaiting || ending.Left.Size > 0;
    std::erase_if(record.Known, [&](const KnownSave& known) { return known.Id.Is(record.Used); });
    record.Known.push_back({record.Used, record.Left});
    StoreRecord(Library::NormalizePath(RomPath), record);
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
    FinishSave();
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
    StatesFolder = {};
    StatesWatch.Begin(StatesFolder);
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
    // a game's working copy goes with it
    Starting.reset();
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
    luaSession.Start(*instance, LuaLaunch(), windows.IsSwapped());
    Emu = instance.get();
    metadata.GameStarted();
    ResetRun();
    printf("firmware: %s\n", isDsi ? "DSi" : "DS");
    RunInstance(std::move(instance));
    RaLoadSettled = true;
    audio.SetInstance(Emu);
    audio.SetRunning(true);
    return true;
}

bool GameSession::Boot(const std::string& path, bool commandLine, std::string romFile, std::shared_ptr<StartFiles> files)
{
    // before the game that runs now is stopped for nothing
    Question.reset();
    if (IsSaveRestoring(path))
    {
        BootError = RESTORING_TEXT;
        return false;
    }
    if (!files)
        files = std::make_shared<StartFiles>(PrepareNow(path, commandLine, std::nullopt));
    if (!Accept(files))
        return false;
    if (Emu)
    {
        // the game that runs until now may still write its save
        files.reset();
        Stop();
        files = std::make_shared<StartFiles>(PrepareNow(path, commandLine, std::nullopt));
        if (!Accept(files))
            return false;
    }
    Starting = std::move(files);
    BootError.clear();
    if (romFile.empty())
    {
        std::string error;
        romFile = library.PrepareNow(path, error);
        if (romFile.empty())
        {
            Starting.reset();
            fprintf(stderr, "can't open %s: %s\n", path.c_str(), error.c_str());
            return false;
        }
    }
    TakeSettings();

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

    // hardcore is decided here, as BeginSession will decide it once the thread runs: no rewind, scripts or state loads then, as the app
    BootHardcore = achievements.WouldStartHardcore(settings.GetBool("ra_hardcore_enabled", false));
    IsRewindHeld = BootHardcore;
    opts.HasMemoryExpansion = GbaSlotOf(game, commandLine) == RomConfig::GbaSlot::MemoryExpansion;
    auto instance = MakeInstance(std::move(args));
    if (!LoadCartAndSave(*instance, path, romFile))
        return FailBoot();
    LoadGbaSlot(*instance, game, commandLine);
    // MicInput's sources are RomConfig's after its Default, which gives -1
    messenger.Mic->SetGameSource((int)game.Mic - (int)RomConfig::MicSource::None);
    StartSession(std::move(instance), path, romFile, commandLine, identity.RaHash);
    Starting.reset();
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

RomConfig::GbaSlot GameSession::GbaSlotOf(const RomConfig& game, bool commandLine) const
{
    if (!commandLine || opts.GbaRomPath.empty())
        return game.Gba;
    return opts.GbaRomPath == "rumble" ? RomConfig::GbaSlot::RumblePak : RomConfig::GbaSlot::GbaRom;
}

bool GameSession::LoadCartAndSave(MelonDSAndroid::MelonInstance& instance, const std::string& path, const std::string& romFile)
{
    const StartPlan& plan = Starting->Plan;
    std::shared_ptr<WorkingSave> working = Starting->Working;
    const std::string savePath = PathToUtf8(plan.File), playedPath = working ? PathToUtf8(working->PlayFile()) : savePath;
    // Test runs copy the save into the temp profile so they never write a real save.
    if (!plan.CopyFrom.empty())
    {
        std::error_code saveError;
        MakeFolders(plan.File.parent_path(), saveError);
        if (!fs::exists(plan.File, saveError) && fs::exists(plan.CopyFrom, saveError) && !fs::copy_file(plan.CopyFrom, plan.File, saveError))
            fprintf(stderr, "saves: %s can't be copied for this run\n", PathToUtf8(plan.CopyFrom).c_str());
    }
    // from here a restore of this save is refused (with a working copy, one of any save of this game)
    if (!working && !Backups.MarkRunning(PathFromUtf8(savePath)))
    {
        BootError = RESTORING_TEXT;
        return false;
    }
    RunningSave = savePath;
    PlayedSave = playedPath;
    if (!plan.Save.Log.empty())
        printf("saves: %s\n", plan.Save.Log.c_str());
    if (!plan.States.Log.empty())
        printf("save states: %s\n", plan.States.Log.c_str());
    ApplySaveBackupSettings();
    // before the core has the .sav, so nothing writes it: the last game's writer ended with it
    if (!working && settings.GetBool("save_backup_on_game_start", true))
        (void)Backups.BackUp(PathFromUtf8(savePath), SaveBackupsToKeep());
    std::vector<u8> sav;
    if (ReadFile(playedPath, sav) && !sav.empty())
        printf("save: %s%s\n", savePath.c_str(), working ? " (through a working copy)" : "");
    if ((!working && !EnsureFile(plan.File)) || !instance.loadRom(romFile, playedPath))
    {
        if (!working && IsDeadLink(plan.File))
            BootError = DEAD_LINK_TEXT;
        fprintf(stderr, "can't load ROM %s with the save %s (%s)\n", romFile.c_str(), savePath.c_str(),
            BootError.empty() ? "not a DS ROM the core can parse, or a file it can't read or write" : BootError.c_str());
        if (BootError.empty() && !working && !SaveFiles::IsFile(plan.File))
            BootError = "The game's save can't be made.\n\n" + savePath;
        else if (BootError.empty() && !working && !Platform::CheckFileWritable(savePath))
            BootError = "The game's save can't be written to, so the game isn't started.\n\n" + savePath;
        Backups.MarkStopped();
        return false;
    }
    if (working)
        BeginKeeping(path, instance.getNds()->GetNDSSaveLength());
    TellNotices();
    return true;
}

void GameSession::BeginKeeping(const std::string& path, uint64_t saveSize)
{
    const SaveDecision& decision = Starting->Plan.Save;
    Starting->Working->SetFullSize(saveSize);
    const bool isAway = decision.Waiting && Starting->Search.Waiting[*decision.Waiting].Reason != WaitingSave::Why::Changed;
    RunningKeeper.Begin(Starting->Working, isAway, SaveBackupsToKeep());
    ToldTrouble = RunningKeeper.State();
    IsToldFull = false;
    if (!decision.Remember || HasOwnSaveFolder())
        return;
    // (a game that this save was thought to be of gets asked again)
    DropRecords(decision.TakesOver);
    SaveRecord record = *decision.Remember;
    record.HadData = record.HadData || Starting->HasData;
    RunningRecord = record;
    StoreRecord(Library::NormalizePath(path), record);
}

void GameSession::TellNotices()
{
    // as many toasts as there's room for; what happened to the save comes last, so it stays
    constexpr size_t MAX_NOTICES = 3;
    std::vector<std::string> notices;
    if (std::exchange(HasLostRecords, false) && Starting->Search.IsTouched)
        notices.push_back("Which save each game used last was lost, so the app asks again");
    if (!Starting->Plan.States.Notice.empty())
        notices.push_back(Starting->Plan.States.Notice);
    notices.insert(notices.end(), Starting->Plan.Save.Notices.begin(), Starting->Plan.Save.Notices.end());
    notices.insert(notices.end(), Starting->Notices.begin(), Starting->Notices.end());
    if (notices.size() > MAX_NOTICES)
        notices.erase(notices.begin(), notices.end() - MAX_NOTICES);
    for (const std::string& notice : notices)
        OnSaveNotice(notice);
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
        fprintf(stderr, "GBA slot: no GBA ROM chosen, so it's empty\n");
    else if (slot == Slot::GbaRom)
    {
        // its save next to it, as --gba has always done
        std::string gbaSave = Frontend::PathToUtf8(Frontend::PathFromUtf8(gbaRom).replace_extension(".sav"));
        if (!EnsureFile(PathFromUtf8(gbaSave)))
            fprintf(stderr, "GBA slot: empty, as the save %s can't be made or is a link that leads to no file\n", gbaSave.c_str());
        else if (!instance.loadGbaRom(gbaRom, gbaSave))
            fprintf(stderr, "%s isn't a GBA ROM the core can parse\n", gbaRom.c_str());
        else
            printf("GBA slot: %s\n", gbaRom.c_str());
    }
    else if (HasMotionPak)
    {
        slot == Slot::MotionPakRetail ? instance.loadMotionPakRetail() : instance.loadMotionPakHomebrew();
        printf("GBA slot: %s\n", RomConfig::GbaSlotName(slot));
    }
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
    // the slots' folders; the player's save folder is never made anew
    const StateFolders& states = Starting->Plan.States;
    const std::vector<fs::path>& stateDirs = states.Folders;
    StatesFolder = states.IsSaveFolder ? SaveFolder {stateDirs[0], states.Place} : SaveFolder();
    StatesWatch.Begin(StatesFolder);
    if (!states.IsSaveFolder)
    {
        std::error_code dirError;
        MakeFolders(stateDirs[0], dirError);
    }
    // (with untouched settings the slots are looked at as ever)
    Slots.SetGame(Frontend::PathFromUtf8(path), stateDirs[0], profileDir, {stateDirs.begin() + 1, stateDirs.end()},
        Starting->Search.IsTouched ? std::optional(Probe) : std::nullopt);
    ResetRun();
    AddRecentRom(settings, path);
    library.MarkPlayed(path);
    if (romFile != path)
        printf("game: %s (unpacked to %s)\n", path.c_str(), romFile.c_str());
    else
        printf("game: %s\n", path.c_str());
    OnGameReady(romFile);
    RunInstance(std::move(instance));
    // the achievements' session, once the thread can take what it posts: its game loads by hash, with hardcore fixed from here on
    achievements.SetRichPresence(settings.GetBool("ra_rich_presence", true));
    RaLoadSettled = false;
    achievements.BeginSession(raHash, settings.GetBool("ra_hardcore_enabled", false));
    audio.SetInstance(Emu);
    audio.SetRunning(true);
    PlayTime.Start(path);
}

void GameSession::ResetRun()
{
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
}

void GameSession::RunInstance(std::unique_ptr<MelonDSAndroid::MelonInstance> instance)
{
    emuThread.SetFastForwardSpeed(opts.FastForwardSpeed);
    EmulatorThread::Callbacks hooks = callbacks;
    // whatever ended the thread: a packet that arrives while the instance goes finds no queue
    hooks.OnStop = [net = GameNet, stop = callbacks.OnStop](MelonDSAndroid::MelonInstance& ended)
    {
        DisconnectNet(*net);
        if (stop)
            stop(ended);
    };
    emuThread.Start(emuWindow, emuContext, std::move(instance), std::move(hooks));
}

}
