#include "SaveStart.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <limits>
#include <map>
#include <thread>
#include <utility>

#include "FileUtil.h"
#include "LibraryDb.h"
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

constexpr const char* NO_RECORD = "The app can't write down which save the game uses, so the game isn't started. Is the disk with the app's settings full, or is "
    "\"library.db\" there damaged? Without that file the app makes a new one.";

using WorkingSaves = std::vector<std::shared_ptr<WorkingSave>>;

// what the steps of a start share
struct Context
{
    const StartOptions& Options;
    LibraryDb& Records;
    FolderProbe& Probe;
    const SearchWait& Wait;
};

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

std::string FileNameOf(const SaveId& save)
{
    return PathToUtf8(PathFromUtf8(save.File).filename());
}

// whether [state]'s ROM is the file [rom], by any path, or was until it was moved, copied or renamed
FolderProbe::Job LookAtRom(const WorkingState& state, const fs::path& rom)
{
    const fs::path file = PathFromUtf8(state.Rom);
    return {PathToUtf8(file.parent_path()), [file, rom, print = state.RomPrint]() -> std::any
    {
        return IsMissing(file) ? print && !IsOnMissingDrive(file) && RomPrintOf(rom) == print : SaveFiles::IsSameFile(file, rom);
    }};
}

// for the rules about saves of one name: the game of [state] has that save, though it may have no record
void AddNamesake(SaveQuery& query, const WorkingState& state)
{
    SaveRecord record;
    record.Used = state.Target;
    record.Left = state.Contents.back();
    record.HadData = true;
    record.RomPrint = state.RomPrint;
    auto known = std::find_if(query.Namesakes.begin(), query.Namesakes.end(), [&](const SaveQuery::Namesake& other) { return IsSameRomPath(other.Rom, state.Rom); });
    if (known == query.Namesakes.end())
        query.Namesakes.push_back({state.Rom, record});
    else if (!known->Record)
        known->Record = record;
}

// The folders of the profile with a save of the game that starts; [problem]: one may have it and can't be read.
std::vector<fs::path> OwnFolders(SaveQuery& query, FolderProbe& probe, std::string& problem)
{
    const std::string rom = PathToUtf8(query.Rom), ownName = WorkingSave::FolderNameOf(PathToUtf8(query.Rom.filename()));
    std::vector<fs::path> own, others;
    std::vector<WorkingState> states;
    std::vector<FolderProbe::Job> looks;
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
        if (state && IsSameRomPath(state->Rom, rom))
            own.push_back(folder);
        else if (state)
        {
            others.push_back(folder);
            looks.push_back(LookAtRom(*state, query.Rom));
            states.push_back(std::move(*state));
        }
        else if (!WorkingSave::HasSaveIn(folder))
            (void)WorkingSave::Open(folder, 0); // (what a start left that was cut off goes)
        else
        {
            fprintf(stderr, "saves: %s may have a save, but not whose it is\n", PathToUtf8(folder).c_str());
            if (isMaybeOwn)
                problem = KeptProblemText(KeptProblem::NoState, folder);
        }
    }
    const std::vector<std::any> answers = looks.empty() ? std::vector<std::any>() : probe.Run(looks, std::chrono::seconds(2));
    for (size_t i = 0; i < others.size(); i++)
    {
        const bool* isSame = std::any_cast<bool>(&answers[i]);
        if (isSame && *isSame)
            own.push_back(others[i]);
        else if (SharesSaveName(states[i].Rom, rom) || SharesSaveName(states[i].Target.File, rom) || (query.Own && query.Own->Used.Is(states[i].Target)))
            AddNamesake(query, states[i]);
    }
    return own;
}

// Deliver at a start, in the folder's own thread; Away when that doesn't answer
Delivery Bring(DeliveryJob job, Context& context)
{
    job.IsAtStart = true;
    // (a thread that's stuck there may still finish later, which the state in the profile allows for)
    std::vector<std::any> answer = context.Probe.Run({{FolderText(job.Target), [job]() -> std::any { return Deliver(job); }}}, PatienceFor(context.Wait));
    const Delivery* delivery = std::any_cast<Delivery>(&answer[0]);
    return delivery ? *delivery : Delivery {Delivery::Result::Away};
}

// The record of the game at [rom] says what the app left in [state]'s real save, unless that game uses another one; a missing one is made. False when it can't be stored.
bool NoteLeft(LibraryDb& records, const std::string& rom, const WorkingState& state, std::optional<SaveRecord>* own = nullptr)
{
    std::map<std::string, SaveRecord> all;
    if (!state.IsBaseKnown())
        return true;
    if (!records.LoadSaveRecords(all))
        return false;
    auto known = all.find(rom);
    SaveRecord record;
    record.Used = state.Target;
    record.Known = {{state.Target, state.Base}};
    record.RomPrint = state.RomPrint;
    if (known != all.end())
        record = known->second;
    const bool isIts = NoteContent(record, {state.Target, state.Base}, state.BaseTime, state.Contents);
    if (own)
        *own = record;
    return !isIts || records.StoreSaveRecord(rom, record);
}

// what the app kept or left of a save goes into the save backups of [target], as the game goes on there; false when it can't
bool PutAside(const WorkingSave& save, const SaveId& target, Context& context)
{
    std::vector<std::any> answer = context.Probe.Run({{FolderText(target), [target, job = save.NextJob(context.Options.Keep)]() -> std::any
    {
        const fs::path file = PathFromUtf8(target.File);
        SaveBackups backups;
        return IsThere({file.parent_path(), target.Place})
            && std::all_of(job.Backups.begin(), job.Backups.end(), [&](const fs::path& backup) { return backups.Adopt(backup, file, job.Keep); })
            && (!job.Data || backups.Add(file, *job.Data, job.Keep));
    }}}, PatienceFor(context.Wait));
    const bool* isDone = std::any_cast<bool>(&answer[0]);
    return isDone && *isDone;
}

// One folder of the game: its save goes to the real save where that's as the app left it, and else waits for the player. Why no game can start, or nothing.
std::string TakeKept(StartFiles& start, const fs::path& folder, SaveQuery& query, WorkingSaves& waiting, Context& context)
{
    const StartOptions& options = context.Options;
    WorkingSave::Opened opened = WorkingSave::OpenInTime(folder, BUSY_LIMIT, options.Keep, context.Wait.IsCancelled.get());
    if (!opened.Save)
        return KeptProblemText(opened.Problem, folder);
    if (opened.WasCutOff)
        start.Notices.push_back("The game's last save wasn't written whole: the one before it counts");
    WorkingSave& save = *opened.Save;
    const std::shared_ptr<const std::string> data = save.Waiting();
    const int64_t time = save.WaitingTime();
    const SaveId target = save.State().Target;
    WaitingSave::Why why = WaitingSave::Why::Other;
    if (data && query.Own && !query.Own->Used.Is(target))
    {
        // put where the game goes on already
        if (ContentOf(*data) == query.Own->Left && PutAside(save, query.Own->Used, context))
        {
            save.Remove();
            return "";
        }
    }
    else
    {
        // (after a crash nothing else may have it, once something changes the real save)
        if (!data && options.BacksUp)
            (void)save.BackUpLeft(options.Keep);
        const DeliveryJob job = save.NextJob(options.Keep);
        const Delivery delivery = Bring(job, context);
        save.Settle(job, delivery);
        why = delivery.What == Delivery::Result::Away ? WaitingSave::Why::Away : delivery.What == Delivery::Result::Changed ? WaitingSave::Why::Changed
            : WaitingSave::Why::Failed;
    }
    const WorkingState state = save.State();
    if (save.Waiting())
    {
        query.Waiting.push_back({folder, target, why, ContentOf(*data), time, state.Base});
        waiting.push_back(std::move(opened.Save));
        return "";
    }
    if (data)
    {
        printf("saves: brought back to \"%s\"\n", target.File.c_str());
        start.Notices.push_back("The save the app kept is back in its folder");
    }
    // the folder is what tells of the save until the record does
    const std::string rom = PathToUtf8(query.Rom);
    if (!NoteLeft(context.Records, rom, state, options.IsRemembered ? &query.Own : nullptr) || (state.Rom != rom && !NoteLeft(context.Records, state.Rom, state)))
        return NO_RECORD;
    if (!save.HasAnything())
        save.Remove();
    return "";
}

// what the real save's folder's thread gives for a start
struct RealSave
{
    std::string Error;
    std::string Data;
    int64_t Time = 0;
};

RealSave TakeRealSave(const SaveId& id, bool isNew, const StartOptions& options)
{
    const fs::path file = PathFromUtf8(id.File);
    if (!IsThere({file.parent_path(), id.Place}) || (!isNew && IsMissing(file)))
        return {"The game's save can't be reached anymore. Start the game again.\n\n" + id.File, "", 0};
    if (isNew && IsMissing(file) && !MakeNewSave(file))
        return {"The game's save can't be made.\n\n" + id.File, "", 0};
    std::optional<std::string> data = SaveFiles::Read(file);
    if (data && data->empty() != isNew)
        return {"The game's save was changed just now. Start the game again.\n\n" + id.File, "", 0};
    if (!data)
        return {"The game's save can't be read, so the game isn't started without it.\n\n" + id.File, "", 0};
    if (!SaveFiles::IsReplaceable(file))
        return {"The game couldn't save: its save or the folder can't be written to, or the save's name is too long. So the game isn't started.\n\n" + id.File, "", 0};
    // what's read here is what the game's first save replaces, so exactly that has to be on the disk once more
    if (options.BacksUp && !data->empty() && (!SaveBackups().BackUpOnDisk(file, options.Keep) || SaveFiles::Read(file) != data))
        return {"The game's save can't be backed up, so the game isn't started. Is its folder full or read-only? To play without a backup, "
            "switch off \"Back up when a game starts\" in Settings > Saves and rewind.\n\n" + id.File, "", 0};
    return {"", std::move(*data), SaveFiles::TimeOf(file)};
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

std::string NotPutText(const Delivery& delivery, const SaveId& target)
{
    switch (delivery.What)
    {
    case Delivery::Result::Away: return "That folder can't be reached now, so the app still keeps the save.\n\n" + FolderText(target);
    case Delivery::Result::Changed: return "The save there isn't the one from a moment ago, so nothing was changed. Try again.\n\n" + target.File;
    case Delivery::Result::Failed: return "The kept save can't be written there, or the save that's there can't be backed up, so the app still keeps it. Is the folder full or "
        "read-only?\n\n" + target.File;
    case Delivery::Result::Done: break;
    }
    return "";
}

// the start's record, and what it means for the other ones; false when one can't be stored
bool StoreRecord(const SaveSearch& search, const SaveRecord& record, Context& context)
{
    if (!context.Options.IsRemembered)
        return true;
    if (!context.Records.StoreSaveRecord(search.Rom, record))
        return false;
    std::vector<std::string> ended;
    for (const OtherGame& other : search.Others)
    {
        if (!other.Record)
            continue;
        // this ROM's own one, from another path; the player was asked about the save it has, if that's here
        const bool isHere = std::any_of(search.Saves.begin(), search.Saves.end(),
            [&](const FoundSave& save) { return save.State != SaveState::Unreachable && save.Is(other.Record->Used); });
        if (other.State == OtherGame::Status::Moved && isHere)
            ended.push_back(other.Rom);
        if (other.State == OtherGame::Status::Moved || other.Record->IsTaken || !record.Used.Is(other.Record->Used))
            continue;
        SaveRecord taken = *other.Record;
        taken.IsTaken = true;
        if (!context.Records.StoreSaveRecord(other.Rom, taken))
            return false;
    }
    if (!ended.empty() && !context.Records.DeleteSaveRecords(ended))
        fprintf(stderr, "saves: the records of a moved ROM can't be deleted\n");
    return true;
}

// The picked save is ready for the game: a kept one that was picked replaces it, and the others end in its backups. Why not, or nothing.
std::string EndKept(const SaveSearch& search, SaveDecision& decision, const WorkingSaves& waiting, Context& context)
{
    const SaveId& target = search.Saves[decision.Save].Id;
    WorkingSaves ended;
    if (decision.Waiting)
    {
        const std::shared_ptr<WorkingSave>& save = waiting[*decision.Waiting];
        DeliveryJob job = save->NextJob(context.Options.Keep);
        job.Target = target;
        // only over what the player saw there
        job.Ours = {search.Saves[decision.Save].Content};
        const Delivery delivery = Bring(job, context);
        if (delivery.What != Delivery::Result::Done)
            return NotPutText(delivery, target);
        (void)NoteContent(*decision.Remember, {target, ContentOf(*job.Data)}, delivery.Time, save->State().Contents);
        ended.push_back(save);
    }
    for (size_t outdone : decision.Outdone)
    {
        if (!PutAside(*waiting[outdone], target, context))
            return "The save you didn't pick can't be put into the save backups, so the app keeps it and nothing was changed.\n\n" + target.File;
        ended.push_back(waiting[outdone]);
    }
    if (!ended.empty() && !StoreRecord(search, *decision.Remember, context))
        return NO_RECORD;
    for (const std::shared_ptr<WorkingSave>& save : ended)
        save->Remove();
    return "";
}

// the working copy for the picked save
void MakeWorkingCopy(StartFiles& start, const SaveQuery& query, const WorkingSaves& waiting, Context& shared)
{
    SaveDecision& decision = start.Plan.Save;
    // with several kept ones, none that goes to the backups pushes out another one before the game's next backup
    StartOptions options = shared.Options;
    options.Keep = waiting.size() > 1 ? std::numeric_limits<int>::max() : options.Keep;
    Context context {options, shared.Records, shared.Probe, shared.Wait};
    if (const std::string error = EndKept(start.Search, decision, waiting, context); !error.empty())
        return Refuse(start, error);
    const SaveId& target = start.Search.Saves[decision.Save].Id;
    std::vector<std::any> answer = context.Probe.Run({{FolderText(target), [target, isNew = decision.IsNew, options]() -> std::any
    {
        return TakeRealSave(target, isNew, options);
    }}}, PatienceFor(context.Wait));
    const RealSave* real = std::any_cast<RealSave>(&answer[0]);
    if (!real || !real->Error.empty())
        return Refuse(start, real ? real->Error : "The save folder doesn't answer anymore.\n\n" + FolderText(target));
    (void)NoteContent(*decision.Remember, {target, ContentOf(real->Data)}, real->Time);
    if (!StoreRecord(start.Search, *decision.Remember, context))
        return Refuse(start, NO_RECORD);
    WorkingState state;
    state.Rom = PathToUtf8(query.Rom);
    state.RomPrint = start.Search.RomPrint;
    state.Target = target;
    state.BaseTime = real->Time;
    state.Contents = decision.Remember->Earlier;
    start.Working = WorkingSave::Create(query.ProfileDir, state, real->Data);
    if (!start.Working)
        Refuse(start, "The app can't make its working copy of the save. Is the disk full?\n\n" + PathToUtf8(WorkingSavesFolder(query.ProfileDir)));
}

}

StartFiles PrepareStart(SaveQuery query, const StartRequest& request, const std::optional<SaveAnswer>& answer, const StartOptions& options, LibraryDb& records,
    FolderProbe& probe, const SearchWait& wanted)
{
    StartFiles start;
    SearchWait wait = wanted;
    // told once, though several steps can be slow
    wait.OnSlow = [tell = wanted.OnSlow, isTold = std::make_shared<bool>(false)]
    {
        if (tell && !std::exchange(*isTold, true))
            tell();
    };
    Context context {options, records, probe, wait};
    const bool isForTest = !request.SavArg.empty() || !request.TestSave.empty();
    std::string problem;
    WorkingSaves waiting;
    const std::vector<fs::path> kept = isForTest ? std::vector<fs::path>() : OwnFolders(query, probe, problem);
    // before anything is changed, as every step after it writes there
    if (!isForTest && problem.empty() && (!kept.empty() || IsTouched(query)) && !HasRoom(query.ProfileDir, options.NeededRoom))
        problem = "The disk with the app's settings is full, so the game couldn't save. Make room there, then start it again.\n\n" + PathToUtf8(query.ProfileDir);
    for (size_t i = 0; i < kept.size() && problem.empty(); i++)
        problem = TakeKept(start, kept[i], query, waiting, context);
    start.Search = SearchSaves(query, probe, wait);
    start.Search.Keep = std::max(options.Keep, MIN_SAVE_BACKUPS_KEPT);
    for (WaitingSave& save : start.Search.Waiting)
    {
        const bool isAway = std::any_of(start.Search.Saves.begin(), start.Search.Saves.end(),
            [&](const FoundSave& found) { return found.State == SaveState::Unreachable && found.Is(save.Target); });
        save.Reason = save.Reason == WaitingSave::Why::Other && isAway ? WaitingSave::Why::Away : save.Reason;
    }
    if (wait.IsCancelled && *wait.IsCancelled)
        return start;
    start.Plan = PlanStart(start.Search, query.Own, answer, request);
    if (!problem.empty())
        Refuse(start, problem);
    if (start.Search.IsTouched && !isForTest && start.Plan.Save.What == SaveDecision::Kind::Use)
        MakeWorkingCopy(start, query, waiting, context);
    return start;
}

std::vector<WaitingGame> ListWaitingGames(const fs::path& profileDir, FolderProbe& probe, const fs::path& playing)
{
    std::vector<WaitingGame> games;
    std::vector<FolderProbe::Job> looks;
    for (const fs::path& folder : WorkingSave::FoldersIn(profileDir))
    {
        // (the running game's is in use, and isn't left behind)
        if (folder == playing || !WorkingSave::HasSaveIn(folder))
            continue;
        const WorkingSave::Look look = WorkingSave::LookAt(folder);
        if (look.Problem == KeptProblem::None && !look.IsWaiting)
            continue;
        games.push_back({folder, look.Problem, look.State.Rom, look.State.Target, look.Time, false});
        looks.push_back({FolderText({look.State.Rom, ""}), [rom = PathFromUtf8(look.State.Rom)]() -> std::any { return SaveFiles::IsFile(rom); }});
    }
    const std::vector<std::any> answers = looks.empty() ? std::vector<std::any>() : probe.Run(looks, std::chrono::seconds(2));
    for (size_t i = 0; i < answers.size(); i++)
    {
        const bool* isThere = std::any_cast<bool>(&answers[i]);
        games[i].IsRomThere = isThere && *isThere;
    }
    return games;
}

std::string PutWaitingSave(const fs::path& folder, const PutPlan& plan, int keep, LibraryDb& records, FolderProbe& probe)
{
    if (!plan.Problem.empty())
        return plan.Problem;
    const WorkingSave::Opened opened = WorkingSave::OpenInTime(folder, BUSY_LIMIT, keep);
    if (opened.Problem != KeptProblem::None)
        return KeptProblemText(opened.Problem, folder);
    if (!opened.Save || !opened.Save->Waiting())
        return "The save isn't kept here anymore: it's in its folder already.";
    StartOptions options;
    options.Keep = keep;
    const SearchWait wait;
    Context context {options, records, probe, wait};
    std::map<std::string, SaveRecord> all;
    if (!records.LoadSaveRecords(all))
        return NO_RECORD;
    const WorkingState state = opened.Save->State();
    DeliveryJob job = opened.Save->NextJob(keep);
    job.Target = plan.Target;
    job.Ours = {plan.There};
    const Delivery delivery = Bring(job, context);
    if (delivery.What != Delivery::Result::Done)
        return NotPutText(delivery, plan.Target);
    // the game goes on with it there; the old place's is known, so it's no news when its folder is back as it was
    SaveRecord record = all[state.Rom];
    std::erase_if(record.Known, [&](const KnownSave& known) { return known.Id.Is(plan.Target) || known.Id.Is(state.Target); });
    record.Known.insert(record.Known.end(), {{state.Target, state.Base}, {plan.Target, {}}});
    record.Used = plan.Target;
    record.IsTaken = false;
    record.RomPrint = state.RomPrint;
    (void)NoteContent(record, {plan.Target, ContentOf(*job.Data)}, delivery.Time, state.Contents);
    if (!records.StoreSaveRecord(state.Rom, record))
        return NO_RECORD;
    opened.Save->Remove();
    return "";
}

bool AskBeforeReplacing(const fs::path& profileDir, const fs::path& save, int keep, LibraryDb& records)
{
    const SaveId id {PathToUtf8(save), ""};
    for (const fs::path& folder : WorkingSave::FoldersIn(profileDir))
    {
        const std::optional<WorkingState> state = WorkingSave::StateIn(folder);
        if (!state || !(state->Target.Is(id) || (EqualsIgnoringCase(FileNameOf(state->Target), FileNameOf(id))
                && SaveFiles::IsSameFile(PathFromUtf8(state->Target.File), save))))
            continue;
        const WorkingSave::Opened opened = WorkingSave::OpenInTime(folder, BUSY_LIMIT, keep);
        if (opened.Problem != KeptProblem::None || (opened.Save && opened.Save->Waiting() && !opened.Save->ForgetLeft()))
            return false;
        if (!opened.Save || opened.Save->Waiting())
            continue;
        // left by a crash: what it tells of the save ends here, before the restore
        DeliveryJob job = opened.Save->NextJob(keep);
        job.IsAtStart = true;
        opened.Save->Settle(job, Deliver(job));
        if (opened.Save->HasAnything() || !NoteLeft(records, state->Rom, opened.Save->State()))
            return false;
        opened.Save->Remove();
    }
    return true;
}

}
