#include "SaveStart.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>
#include <utility>

#include "FileUtil.h"
#include "SaveBackups.h"
#include "SaveLocations.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// how long a save in the profile may be in use elsewhere: by the list in the settings, a cancelled start or a virus scanner
constexpr std::chrono::milliseconds BUSY_LIMIT(1500);

// whose a waiting save is, for the game that starts
enum class Owner
{
    None,
    Own,
    // of a ROM with this name, or for the save this game uses: it goes where it belongs, but that's another game's then
    Namesake,
    // its ROM is gone and this one's file is the same but for the name; only the player knows
    Renamed,
};
struct Kept
{
    std::shared_ptr<WorkingSave> Save;
    Owner Whose = Owner::None;
};
using Open = std::vector<Kept>;

std::string FolderText(const SaveId& save)
{
    return PathToUtf8(PathFromUtf8(save.File).parent_path());
}

FolderProbe::Patience PatienceFor(const SearchWait& wait)
{
    FolderProbe::Patience patience;
    patience.NeedsMore = [](const std::vector<std::any>&) { return true; };
    patience.OnSlow = wait.OnSlow;
    patience.IsCancelled = wait.IsCancelled;
    return patience;
}

bool IsSameRomPath(const std::string& a, const std::string& b)
{
#ifdef _WIN32
    return IsSamePath(a, b);
#else
    return a == b;
#endif
}

struct RomLook { bool IsSame = false, IsMissing = false, IsDriveMissing = false; };

// [state]'s ROM against the one that starts, by its file
FolderProbe::Job LookAtRom(const WorkingState& state, const fs::path& rom)
{
    const fs::path file = PathFromUtf8(state.Rom);
    return {PathToUtf8(file.parent_path()), [file, rom]() -> std::any
    {
        const bool isMissing = IsMissing(file);
        return RomLook {!isMissing && SaveFiles::IsSameFile(file, rom), isMissing, isMissing && IsOnMissingDrive(file)};
    }};
}

std::string FileNameOf(const SaveId& save)
{
    return PathToUtf8(PathFromUtf8(save.File).filename());
}

Owner OwnerOf(const WorkingState& state, const SaveQuery& query, const RomLook& look)
{
    const std::string rom = PathToUtf8(query.Rom);
    const bool isSameName = SharesSaveName(state.Rom, rom) || SharesSaveName(state.Target.File, rom);
    const bool isSameFile = state.RomSize > 0 && SaveFiles::SizeOf(query.Rom) == state.RomSize && SaveFiles::TimeOf(query.Rom) == state.RomTime;
    if (IsSameRomPath(state.Rom, rom) || look.IsSame || (isSameName && isSameFile && look.IsMissing))
        return Owner::Own;
    // (the save this game uses may have been reached by another path)
    if (isSameName || (query.Own && (query.Own->Used.Is(state.Target) || EqualsIgnoringCase(FileNameOf(query.Own->Used), FileNameOf(state.Target)))))
        return Owner::Namesake;
    return isSameFile && look.IsMissing && !look.IsDriveMissing && !query.Own ? Owner::Renamed : Owner::None;
}

// The saves in the profile that may be this game's, or are for a save it may use; one that's in use stops the start, as [error].
Open OpenWaiting(StartFiles& start, const SaveQuery& query, bool backsUp, FolderProbe& probe, const SearchWait& wait, std::string& error)
{
    std::vector<fs::path> folders;
    std::vector<WorkingState> states;
    std::vector<FolderProbe::Job> looks;
    const std::string ownName = WorkingSave::FolderNameOf(PathToUtf8(query.Rom.filename()));
    for (const fs::path& folder : WorkingSave::FoldersIn(query.ProfileDir))
    {
        if (folder == query.Playing)
            continue;
        std::optional<WorkingState> state = WorkingSave::StateIn(folder);
        const bool isMaybeOwn = PathToUtf8(folder.filename()).starts_with(ownName);
        // (something can have the file open for a moment)
        for (auto until = std::chrono::steady_clock::now() + BUSY_LIMIT; !state && isMaybeOwn && WorkingSave::HasSaveIn(folder)
            && std::chrono::steady_clock::now() < until; state = WorkingSave::StateIn(folder))
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        if (state)
        {
            folders.push_back(folder);
            looks.push_back(LookAtRom(*state, query.Rom));
            states.push_back(std::move(*state));
        }
        else if (!WorkingSave::HasSaveIn(folder))
            (void)WorkingSave::Open(folder); // (what a start left that was cut off goes)
        else
        {
            fprintf(stderr, "saves: %s may have a save, but not whose it is\n", PathToUtf8(folder).c_str());
            if (isMaybeOwn)
                error = "The app keeps a save that may be this game's, but the file that says whose it is can't be read. The save is \"waiting.data\" or the .sav "
                    "file in this folder. To play without it, move the folder somewhere else.\n\n" + PathToUtf8(folder);
        }
    }
    const std::vector<std::any> answers = looks.empty() ? std::vector<std::any>() : probe.Run(looks, std::chrono::seconds(2));
    Open waiting;
    for (size_t i = 0; i < folders.size(); i++)
    {
        const RomLook* look = std::any_cast<RomLook>(&answers[i]);
        const Owner whose = OwnerOf(states[i], query, look ? *look : RomLook());
        if (whose == Owner::None)
            continue;
        const bool isOwn = whose == Owner::Own;
        using Leftover = WorkingSave::Leftover;
        WorkingSave::Opened opened = WorkingSave::OpenInTime(folders[i], BUSY_LIMIT, !isOwn ? Leftover::Keep : backsUp ? Leftover::BackUp : Leftover::Remove,
            wait.IsCancelled.get());
        // (another game of the name goes on in another run of the app, and this one has a save of its own)
        if (opened.IsBusy && (isOwn || !query.Own || query.Own->Used.Is(states[i].Target)))
            error = "The app has a kept save for this game, but another window of it or another program is using that now. Wait a moment, then start the "
                "game again.\n\n" + PathToUtf8(folders[i]);
        if (opened.Left && isOwn)
            start.LeftAs.push_back(*opened.Left);
        if (opened.WasCutOff && isOwn)
            start.Notices.push_back("The game's last save wasn't written whole: the one before it counts");
        if (opened.Save)
            waiting.push_back({std::move(opened.Save), whose});
    }
    return waiting;
}

// for a folder this start doesn't depend on
FolderProbe::Patience ShortPatience()
{
    FolderProbe::Patience patience;
    patience.Long = patience.Short;
    return patience;
}

// BringBack in the real save's folder's own thread; Away when that doesn't answer
Delivery::Result BringBackInTime(const std::shared_ptr<WorkingSave>& save, bool isForced, int keep, FolderProbe& probe, const FolderProbe::Patience& patience)
{
    // (a thread that's stuck there may still finish later, which the state in the profile knows about)
    return BringBack(*save, isForced, keep, [&](const DeliveryJob& job)
    {
        std::vector<std::any> answer = probe.Run({{FolderText(job.Target), [job]() -> std::any { return Deliver(job); }}}, patience);
        const auto* delivery = std::any_cast<Delivery>(&answer[0]);
        return delivery ? *delivery : Delivery {Delivery::Result::Away};
    });
}

// whether [save] can go to its real save, without bringing it there
Delivery::Result LookForTarget(const WorkingSave& save, FolderProbe& probe, const SearchWait& wait)
{
    const SaveId target = save.State().Target;
    std::vector<std::any> answer = probe.Run({{FolderText(target), [target]() -> std::any
    {
        return IsThere({PathFromUtf8(target.File).parent_path(), target.Place});
    }}}, PatienceFor(wait));
    const bool* isThere = std::any_cast<bool>(&answer[0]);
    return isThere && *isThere ? Delivery::Result::Done : Delivery::Result::Away;
}

// the game of a save that waits, for the rules about saves of one name
void AddNamesake(SaveQuery& query, const WorkingState& state, const SaveContent& content)
{
    SaveRecord record;
    record.Used = state.Target;
    record.Left = content;
    record.HadData = true;
    record.RomSize = state.RomSize;
    record.RomTime = state.RomTime;
    auto known = std::find_if(query.Namesakes.begin(), query.Namesakes.end(), [&](const SaveQuery::Namesake& other) { return IsSameRomPath(other.Rom, state.Rom); });
    if (known == query.Namesakes.end())
        query.Namesakes.push_back({state.Rom, state.RomSize, state.RomTime, record});
    else if (!known->Record)
        known->Record = record;
}

// What waits goes to its real save where that's as the app left it; the rest stays for the player to decide.
void BringBackAll(StartFiles& start, Open& waiting, SaveQuery& query, int keep, FolderProbe& probe, const SearchWait& wait)
{
    Open left;
    for (Kept& kept : waiting)
    {
        const std::shared_ptr<WorkingSave>& save = kept.Save;
        const WorkingState state = save->State();
        std::shared_ptr<const std::string> data = save->Waiting();
        const int64_t time = save->WaitingTime();
        const bool isRenamed = kept.Whose == Owner::Renamed;
        // (when the game uses another save by now, this one can come back at a later start as well)
        const bool isNeeded = !query.Own || query.Own->Used.Is(state.Target);
        const Delivery::Result result = isRenamed ? LookForTarget(*save, probe, wait)
            : BringBackInTime(save, false, keep, probe, isNeeded ? PatienceFor(wait) : ShortPatience());
        if (kept.Whose == Owner::Namesake && data)
            AddNamesake(query, state, ContentOf(*data));
        if (result == Delivery::Result::Done && !isRenamed)
        {
            if (data)
            {
                printf("saves: brought back to \"%s\"\n", state.Target.File.c_str());
                start.Notices.push_back("The save the app kept is back in its folder");
                start.LeftAs.push_back({state.Target, ContentOf(*data)});
            }
            if (!save->HasAnything())
                save->Remove();
            continue;
        }
        if (!data)
            continue;
        WaitingSave::Why why = result == Delivery::Result::Away ? WaitingSave::Why::Away : isRenamed ? WaitingSave::Why::Unsure
            : result == Delivery::Result::Changed ? WaitingSave::Why::Changed : WaitingSave::Why::Failed;
        query.Waiting.push_back({save->Folder(), state.Target, why, ContentOf(*data), time, state.Base, kept.Whose == Owner::Own ? "" : state.Rom});
        left.push_back(std::move(kept));
    }
    waiting = std::move(left);
}

// what the real save's folder's thread gives for a start
struct RealSave
{
    std::string Error;
    std::string Data;
};

RealSave TakeRealSave(const SaveId& id, bool isNew, const StartOptions& options)
{
    const fs::path file = PathFromUtf8(id.File);
    if (!IsThere({file.parent_path(), id.Place}))
        return {"The save folder can't be reached anymore. Start the game again.\n\n" + FolderText(id), ""};
    if (isNew && IsMissing(file) && !MakeNewSave(file))
        return {"The game's save can't be made.\n\n" + id.File, ""};
    if (!SaveFiles::IsWritable(file))
        return {"The game's save can't be written to, so the game isn't started.\n\n" + id.File, ""};
    std::optional<std::string> data = SaveFiles::Read(file);
    if (!data)
        return {"The game's save can't be read, so the game isn't started without it.\n\n" + id.File, ""};
    // what's read here is what the game's first save replaces, so exactly that has to be on the disk once more
    if (options.BacksUp && !data->empty() && (!SaveBackups().BackUpOnDisk(file, options.Keep) || SaveFiles::Read(file) != data))
        return {"The game's save can't be backed up, so the game isn't started. Is its folder full or read-only? To play without a backup, "
            "switch off \"Back up when a game starts\" in Settings > Saves and rewind.\n\n" + id.File, ""};
    return {"", std::move(*data)};
}

// What [plan]'s folder's thread gives: nothing when the save there is in the backups now, else why not
std::string BackUpPlace(const PutPlan& plan, int keep)
{
    const fs::path file = PathFromUtf8(plan.Target.File);
    if (!IsThere({file.parent_path(), plan.Target.Place}))
        return "That folder can't be reached anymore, so nothing was changed.\n\n" + FolderText(plan.Target);
    const std::optional<std::string> there = IsMissing(file) ? std::string() : SaveFiles::Read(file);
    if (!there || ContentOf(*there) != plan.There)
        return "The save there isn't the one from a moment ago, so nothing was changed. Try again.\n\n" + plan.Target.File;
    if (!SaveBackups().Add(file, *there, keep))
        return "The save there can't be backed up, so nothing was changed. Is its folder full or read-only?\n\n" + plan.Target.File;
    return "";
}

// [save] goes to [plan]'s place, from the one it waited for until now; why it didn't, or nothing
std::string PutSave(const std::shared_ptr<WorkingSave>& save, const PutPlan& plan, int keep, FolderProbe& probe, const SearchWait& wait)
{
    std::vector<std::any> answer = probe.Run({{FolderText(plan.Target), [plan, keep]() -> std::any { return BackUpPlace(plan, keep); }}}, PatienceFor(wait));
    const std::string* problem = std::any_cast<std::string>(&answer[0]);
    if (!problem || !problem->empty())
        return problem ? *problem : "That folder doesn't answer, so nothing was changed.\n\n" + FolderText(plan.Target);
    // from here on it waits for this place, also after a crash
    if (!save->MoveTo(plan.Target, plan.There))
        return "The app can't write to its own folder, so nothing was changed. Is the disk full?\n\n" + PathToUtf8(save->Folder());
    if (BringBackInTime(save, false, keep, probe, PatienceFor(wait)) != Delivery::Result::Done)
        return "The save can't be written there now. The app keeps it, and tries again when the game starts.\n\n" + plan.Target.File;
    if (!save->HasAnything())
        save->Remove();
    return "";
}

void Refuse(StartFiles& start, const std::string& why)
{
    start.Working.reset();
    start.Plan.Save.What = SaveDecision::Kind::Refuse;
    start.Plan.Save.Error = why;
    start.Plan.Save.Log = "while the start was prepared";
}

bool HasRoom(const fs::path& profileDir, uint64_t needed)
{
    std::error_code error;
    const fs::space_info space = fs::space(profileDir, error);
    return error || space.available >= needed;
}

// the working copy for the picked save
void MakeWorkingCopy(StartFiles& start, const SaveQuery& query, Open& waiting, const StartOptions& options, FolderProbe& probe, const SearchWait& wait)
{
    const SaveDecision& decision = start.Plan.Save;
    const FoundSave& picked = start.Search.Saves[decision.Save];
    if (decision.Waiting)
    {
        std::shared_ptr<WorkingSave> save = waiting[*decision.Waiting].Save;
        const WaitingSave::Why why = query.Waiting[*decision.Waiting].Reason;
        const bool isOthers = !query.Waiting[*decision.Waiting].OtherRom.empty();
        if (decision.IsMoved)
        {
            if (std::string error = PutSave(save, PlanPut(start.Search, query.Own), options.Keep, probe, wait); !error.empty())
            {
                Refuse(start, error);
                return;
            }
        }
        else if (why == WaitingSave::Why::Away || why == WaitingSave::Why::Failed)
        {
            // it goes on waiting while it's played on
            if (!save->ReadyPlayFile() || (isOthers && !save->SetRom(PathToUtf8(query.Rom), start.Search.RomSize, start.Search.RomTime)))
            {
                Refuse(start, "The app can't write to its own folder, so the game isn't started. Is the disk full?\n\n" + PathToUtf8(save->Folder()));
                return;
            }
            start.Working = save;
            start.HasData = true;
            return;
        }
        else if (BringBackInTime(save, true, options.Keep, probe, PatienceFor(wait)) != Delivery::Result::Done)
        {
            Refuse(start, "The save in the folder can't be backed up or written to, so nothing was changed. The app keeps the other one.\n\n" + picked.Id.File);
            return;
        }
        if (!save->HasAnything())
            save->Remove();
    }
    for (size_t outdone : decision.Outdone)
    {
        std::shared_ptr<WorkingSave> save = waiting[outdone].Save;
        std::vector<std::any> answer = probe.Run({{FolderText(picked.Id), [data = save->Waiting(), older = save->Backups(), id = picked.Id, keep = options.Keep]() -> std::any
        {
            const fs::path real = PathFromUtf8(id.File);
            return std::all_of(older.begin(), older.end(), [&](const fs::path& backup) { return SaveBackups().Adopt(backup, real, keep); })
                && (!data || SaveBackups().Add(real, *data, keep));
        }}}, PatienceFor(wait));
        const bool* isAdded = std::any_cast<bool>(&answer[0]);
        if (!isAdded || !*isAdded)
        {
            Refuse(start, "The save you didn't pick can't be put into the save backups, so the app keeps it and nothing was changed.\n\n" + picked.Id.File);
            return;
        }
        save->Remove();
    }
    // before a new save is made
    if (!HasRoom(query.ProfileDir, options.NeededRoom))
    {
        Refuse(start, "The disk with the app's settings is full, so the game couldn't save. Make room there, then start it again.\n\n"
            + PathToUtf8(query.ProfileDir));
        return;
    }
    std::vector<std::any> answer = probe.Run({{FolderText(picked.Id), [id = picked.Id, isNew = decision.IsNew, options]() -> std::any
    {
        return TakeRealSave(id, isNew, options);
    }}}, PatienceFor(wait));
    const RealSave* real = std::any_cast<RealSave>(&answer[0]);
    if (!real || !real->Error.empty())
    {
        Refuse(start, real ? real->Error : "The save folder doesn't answer anymore.\n\n" + FolderText(picked.Id));
        return;
    }
    WorkingState state;
    state.Rom = PathToUtf8(query.Rom);
    state.RomSize = start.Search.RomSize;
    state.RomTime = start.Search.RomTime;
    state.Target = picked.Id;
    state.Base = ContentOf(real->Data);
    start.HasData = !real->Data.empty();
    start.Working = WorkingSave::Create(query.ProfileDir, state, real->Data);
    if (!start.Working)
        Refuse(start, "The app can't make its working copy of the save. Is the disk full?\n\n" + PathToUtf8(WorkingSavesFolder(query.ProfileDir)));
}

}

StartFiles PrepareStart(SaveQuery query, const StartRequest& request, const std::optional<SaveAnswer>& answer, const StartOptions& options, FolderProbe& probe,
    const SearchWait& wanted)
{
    StartFiles start;
    SearchWait wait = wanted;
    // told once, though several steps can be slow
    wait.OnSlow = [tell = wanted.OnSlow, isTold = std::make_shared<bool>(false)]
    {
        if (tell && !std::exchange(*isTold, true))
            tell();
    };
    const bool isForTest = !request.SavArg.empty() || !request.TestSave.empty();
    std::string busy;
    Open waiting = isForTest ? Open() : OpenWaiting(start, query, options.BacksUp, probe, wait, busy);
    if (busy.empty())
        BringBackAll(start, waiting, query, options.Keep, probe, wait);
    if (query.Own)
    {
        for (const KnownSave& save : start.LeftAs)
            (void)NoteContent(*query.Own, save);
    }
    start.Search = SearchSaves(query, probe, wait);
    start.Search.Keep = std::max(options.Keep, MIN_SAVE_BACKUPS_KEPT);
    if (wait.IsCancelled && *wait.IsCancelled)
        return start;
    start.Plan = PlanStart(start.Search, query.Own, answer, request);
    if (!busy.empty())
        Refuse(start, busy);
    if (start.Search.IsTouched && !isForTest && start.Plan.Save.What == SaveDecision::Kind::Use)
        MakeWorkingCopy(start, query, waiting, options, probe, wait);
    return start;
}

std::vector<WaitingGame> ListWaitingGames(const fs::path& profileDir, FolderProbe& probe, const fs::path& playing)
{
    constexpr std::chrono::milliseconds LIMIT(300);
    std::vector<WaitingGame> games;
    std::vector<FolderProbe::Job> looks;
    for (const fs::path& folder : WorkingSave::FoldersIn(profileDir))
    {
        // (the running game's is in use, and isn't left behind)
        if (folder == playing || !WorkingSave::HasSaveIn(folder))
            continue;
        WaitingGame game;
        game.Folder = folder;
        const std::optional<WorkingState> state = WorkingSave::StateIn(folder);
        game.IsDamaged = !state;
        if (state)
        {
            const WorkingSave::Opened opened = WorkingSave::OpenInTime(folder, LIMIT, WorkingSave::Leftover::Keep);
            if (!opened.IsBusy && !(opened.Save && opened.Save->Waiting()))
                continue;
            game.Rom = state->Rom;
            game.Target = state->Target;
            game.IsBusy = opened.IsBusy;
            game.Time = opened.Save ? opened.Save->WaitingTime() : 0;
        }
        games.push_back(game);
        looks.push_back({PathToUtf8(PathFromUtf8(game.Rom).parent_path()), [rom = PathFromUtf8(game.Rom)]() -> std::any { return SaveFiles::IsFile(rom); }});
    }
    const std::vector<std::any> answers = looks.empty() ? std::vector<std::any>() : probe.Run(looks, std::chrono::seconds(2));
    for (size_t i = 0; i < answers.size(); i++)
    {
        const bool* isThere = std::any_cast<bool>(&answers[i]);
        games[i].IsRomThere = isThere && *isThere;
    }
    return games;
}

PutResult PutWaitingSave(const fs::path& folder, const PutPlan& plan, int keep, FolderProbe& probe)
{
    PutResult result;
    const WorkingSave::Opened opened = WorkingSave::OpenInTime(folder, BUSY_LIMIT);
    const std::shared_ptr<const std::string> data = opened.Save ? opened.Save->Waiting() : nullptr;
    if (!plan.Problem.empty())
        result.Error = plan.Problem;
    else if (opened.IsBusy)
        result.Error = "Another window of the app or another program is using the kept save now, so nothing was changed. Try again in a moment.";
    else if (!data)
        result.Error = "The save isn't kept here anymore: it's in its folder already.";
    else
    {
        result.Content = ContentOf(*data);
        result.Error = PutSave(opened.Save, plan, keep, probe, {});
    }
    return result;
}

bool AskBeforeReplacing(const fs::path& profileDir, const fs::path& save)
{
    const SaveId id {PathToUtf8(save), ""};
    for (const fs::path& folder : WorkingSave::FoldersIn(profileDir))
    {
        const std::optional<WorkingState> state = WorkingSave::StateIn(folder);
        if (!state || !(state->Target.Is(id) || (EqualsIgnoringCase(FileNameOf(state->Target), FileNameOf(id))
                && SaveFiles::IsSameFile(PathFromUtf8(state->Target.File), save))))
            continue;
        const WorkingSave::Opened opened = WorkingSave::OpenInTime(folder, BUSY_LIMIT, WorkingSave::Leftover::Keep);
        if (opened.IsBusy || (opened.Save && opened.Save->Waiting() && !opened.Save->ForgetLeft()))
            return false;
    }
    return true;
}

}
