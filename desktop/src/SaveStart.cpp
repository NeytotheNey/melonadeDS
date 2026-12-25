#include "SaveStart.h"

#include <algorithm>
#include <cstdio>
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

using Open = std::vector<std::shared_ptr<WorkingSave>>;

std::string FolderText(const SaveId& save)
{
    return PathToUtf8(PathFromUtf8(save.File).parent_path());
}

// the saves in the profile that are this game's, by its path or, once it was moved, by its file
Open OpenWaiting(const SaveQuery& query, std::vector<std::string>& notices)
{
    Open waiting;
    const std::string rom = PathToUtf8(query.Rom);
    for (const fs::path& folder : WorkingSave::FoldersIn(query.ProfileDir))
    {
        std::optional<WorkingState> state = WorkingSave::StateIn(folder);
#ifdef _WIN32
        const bool isOwn = state && IsSamePath(state->Rom, rom);
#else
        const bool isOwn = state && state->Rom == rom;
#endif
        const bool isMoved = state && !isOwn && SharesSaveName(state->Rom, rom) && state->RomSize > 0
            && SaveFiles::SizeOf(query.Rom) == state->RomSize && SaveFiles::TimeOf(query.Rom) == state->RomTime
            && IsMissing(PathFromUtf8(state->Rom));
        if (state && !isOwn && !isMoved)
            continue;
        bool wasCutOff = false;
        if (std::shared_ptr<WorkingSave> save = WorkingSave::Open(folder, &wasCutOff))
            waiting.push_back(std::move(save));
        if (wasCutOff)
            notices.push_back("The game's last save wasn't written whole: the one before it counts");
    }
    return waiting;
}

FolderProbe::Patience PatienceFor(const SearchWait& wait)
{
    FolderProbe::Patience patience;
    patience.NeedsMore = [](const std::vector<std::any>&) { return true; };
    patience.OnSlow = wait.OnSlow;
    patience.IsCancelled = wait.IsCancelled;
    return patience;
}

// BringBack in the real save's folder's own thread; Away when that doesn't answer
Delivery::Result BringBackInTime(const std::shared_ptr<WorkingSave>& save, bool isForced, int keep, FolderProbe& probe, const SearchWait& wait)
{
    // (a thread that's stuck there may still finish later, which the state in the profile knows about)
    return BringBack(*save, isForced, keep, [&](const DeliveryJob& job)
    {
        std::vector<std::any> answer = probe.Run({{FolderText(job.Target), [job]() -> std::any { return Deliver(job); }}}, PatienceFor(wait));
        const auto* delivery = std::any_cast<Delivery>(&answer[0]);
        return delivery ? *delivery : Delivery {Delivery::Result::Away};
    });
}

// What waits goes to its real save where that's as the app left it; the rest stays for the player to decide.
void BringBackAll(StartFiles& start, Open& waiting, SaveQuery& query, int keep, FolderProbe& probe, const SearchWait& wait)
{
    Open left;
    for (std::shared_ptr<WorkingSave>& save : waiting)
    {
        const WorkingState state = save->State();
        std::shared_ptr<const std::string> data = save->Waiting();
        const int64_t time = save->WaitingTime();
        Delivery::Result result = BringBackInTime(save, false, keep, probe, wait);
        if (result == Delivery::Result::Done)
        {
            if (data)
            {
                printf("saves: brought back to \"%s\"\n", state.Target.File.c_str());
                start.Notices.push_back("The save the app kept is back in its folder");
                start.BroughtBack.push_back({state.Target, ContentOf(*data)});
            }
            if (!save->HasAnything())
                save->Remove();
            continue;
        }
        if (!data)
            continue;
        WaitingSave::Why why = result == Delivery::Result::Away ? WaitingSave::Why::Away
            : result == Delivery::Result::Changed ? WaitingSave::Why::Changed : WaitingSave::Why::Failed;
        query.Waiting.push_back({save->Folder(), state.Target, why, ContentOf(*data), time});
        left.push_back(std::move(save));
    }
    waiting = std::move(left);
}

// the record as the app left the saves it just brought back
void ApplyBroughtBack(std::optional<SaveRecord>& record, const std::vector<KnownSave>& saves)
{
    for (const KnownSave& save : saves)
    {
        if (!record)
            return;
        if (record->Used.Is(save.Id))
        {
            record->Left = save.Content;
            record->HadData = true;
        }
        for (KnownSave& known : record->Known)
        {
            if (known.Id.Is(save.Id))
                known.Content = save.Content;
        }
    }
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

void Refuse(StartFiles& start, const std::string& why)
{
    start.Working.reset();
    start.Plan.Save.What = SaveDecision::Kind::Refuse;
    start.Plan.Save.Error = why;
    start.Plan.Save.Log = "while the start was prepared";
}

// the working copy for the picked save
void MakeWorkingCopy(StartFiles& start, const SaveQuery& query, Open& waiting, const StartOptions& options, FolderProbe& probe, const SearchWait& wait)
{
    const SaveDecision& decision = start.Plan.Save;
    const FoundSave& picked = start.Search.Saves[decision.Save];
    if (decision.Waiting)
    {
        std::shared_ptr<WorkingSave> save = waiting[*decision.Waiting];
        if (query.Waiting[*decision.Waiting].Reason != WaitingSave::Why::Changed)
        {
            // it goes on waiting while it's played on
            start.Working = save;
            start.HasData = true;
            return;
        }
        if (BringBackInTime(save, true, options.Keep, probe, wait) != Delivery::Result::Done)
        {
            Refuse(start, "The save in the folder can't be backed up or written to, so nothing was changed. The app keeps the other one.\n\n" + picked.Id.File);
            return;
        }
        if (!save->HasAnything())
            save->Remove();
    }
    for (size_t outdone : decision.Outdone)
    {
        std::shared_ptr<WorkingSave> save = waiting[outdone];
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
    const SearchWait& wait)
{
    StartFiles start;
    const bool isForTest = !request.SavArg.empty() || !request.TestSave.empty();
    Open waiting = isForTest ? Open() : OpenWaiting(query, start.Notices);
    BringBackAll(start, waiting, query, options.Keep, probe, wait);
    ApplyBroughtBack(query.Own, start.BroughtBack);
    start.Search = SearchSaves(query, probe, wait);
    if (wait.IsCancelled && *wait.IsCancelled)
        return start;
    start.Plan = PlanStart(start.Search, query.Own, answer, request);
    if (start.Search.IsTouched && !isForTest && start.Plan.Save.What == SaveDecision::Kind::Use)
        MakeWorkingCopy(start, query, waiting, options, probe, wait);
    return start;
}

std::vector<WaitingGame> ListWaitingGames(const fs::path& profileDir)
{
    std::vector<WaitingGame> games;
    for (const fs::path& folder : WorkingSave::FoldersIn(profileDir))
    {
        std::optional<WorkingState> state = WorkingSave::StateIn(folder);
        // (the running game's is in use, and isn't left behind)
        std::shared_ptr<WorkingSave> save = state ? WorkingSave::Open(folder) : nullptr;
        if (save && save->Waiting())
            games.push_back({state->Rom, state->Target, save->WaitingTime()});
    }
    return games;
}

}
