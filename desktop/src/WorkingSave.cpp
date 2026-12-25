#include "WorkingSave.h"

#ifdef _WIN32
#include <io.h>
#include <share.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cstdio>
#include <ctime>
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

constexpr const char* WAITING = "waiting.data";
constexpr const char* STATE = "state.json";
constexpr const char* LOCK = "lock";
// no save has it, as an empty one's hash is 0
constexpr SaveContent UNKNOWN {0, 1};

bool WriteDurably(const fs::path& file, const std::string& data)
{
    return WriteFileAtomically(file, data.data(), data.size(), ".tmp", true);
}

picojson::value ToJson(const SaveContent& content)
{
    return picojson::value(picojson::array {picojson::value(std::to_string(content.Size)), picojson::value(std::to_string(content.Hash))});
}

SaveContent ContentFrom(const picojson::value& value)
{
    if (!value.is<picojson::array>() || value.get<picojson::array>().size() != 2)
        return {};
    const picojson::array& pair = value.get<picojson::array>();
    return {strtoull(pair[0].to_str().c_str(), nullptr, 10), strtoull(pair[1].to_str().c_str(), nullptr, 10)};
}

std::string ToText(const WorkingState& state)
{
    picojson::array contents;
    for (const SaveContent& content : state.Contents)
        contents.push_back(ToJson(content));
    picojson::object root;
    root["rom"] = picojson::value(state.Rom);
    root["rom_print"] = picojson::value(std::to_string(state.RomPrint));
    root["file"] = picojson::value(state.Target.File);
    root["place"] = picojson::value(state.Target.Place);
    root["base"] = ToJson(state.Base);
    root["base_time"] = picojson::value(std::to_string(state.BaseTime));
    root["contents"] = picojson::value(contents);
    root["full_size"] = picojson::value(std::to_string(state.FullSize));
    root["play"] = picojson::value(state.PlayName);
    return picojson::value(root).serialize(true);
}

std::optional<WorkingState> ReadState(const fs::path& folder)
{
    std::optional<std::string> text = SaveFiles::Read(folder / STATE);
    picojson::value root;
    if (!text || !ParseJson(*text, root).empty() || !root.is<picojson::object>())
        return std::nullopt;
    auto get = [&](const char* key) { return root.contains(key) ? root.get(key) : picojson::value(); };
    WorkingState state;
    state.Rom = get("rom").to_str();
    state.RomPrint = strtoull(get("rom_print").to_str().c_str(), nullptr, 10);
    state.Target = {get("file").to_str(), get("place").to_str()};
    state.Base = ContentFrom(get("base"));
    state.BaseTime = strtoll(get("base_time").to_str().c_str(), nullptr, 10);
    state.FullSize = strtoull(get("full_size").to_str().c_str(), nullptr, 10);
    state.PlayName = PathToUtf8(PathFromUtf8(get("play").to_str()).filename());
    // (held here, as the loop doesn't keep a temporary)
    const picojson::value contents = get("contents");
    for (size_t i = 0; contents.is<picojson::array>() && i < contents.get<picojson::array>().size(); i++)
        AddContent(state.Contents, ContentFrom(contents.get<picojson::array>()[i]));
    if (!get("file").is<std::string>() || !get("rom").is<std::string>() || state.PlayName.empty() || state.Contents.empty())
        return std::nullopt;
    return state;
}

// a save's whole content; an empty string when there's none, and nothing when that can't be told
std::optional<std::string> ContentAt(const fs::path& file)
{
    return IsMissing(file) ? std::string() : SaveFiles::Read(file);
}

bool IsWhole(const WorkingState& state, uint64_t size)
{
    return state.FullSize ? size == state.FullSize : size > 0 && size >= state.Contents.back().Size;
}

int PlaceOf(const std::vector<SaveContent>& contents, const SaveContent& content)
{
    const auto place = std::find(contents.begin(), contents.end(), content);
    return place == contents.end() ? -1 : (int)(place - contents.begin());
}

// what the files in a folder say
struct Findings
{
    KeptProblem Problem = KeptProblem::None;
    // none in a folder without a save
    std::optional<WorkingState> State;
    // the newest save there is: the real one, unless the core's file or waiting.data has a later one
    enum class Place { RealSave, CoresFile, Waiting };
    Place Newest = Place::RealSave;
    std::string Played, Waiting;
    // the core's file is a whole save, or it isn't there
    bool IsPlayedWhole = true;
    // a save that the game began, or that the state tells of, isn't anywhere
    bool IsLastLost = false;
};

Findings Examine(const fs::path& folder)
{
    Findings found;
    found.State = ReadState(folder);
    if (!found.State)
    {
        found.Problem = WorkingSave::HasSaveIn(folder) ? KeptProblem::NoState : KeptProblem::None;
        return found;
    }
    const WorkingState& state = *found.State;
    const fs::path core = folder / PathFromUtf8(state.PlayName);
    const std::optional<std::string> played = ContentAt(core), waiting = ContentAt(folder / WAITING);
    if (!played || !waiting)
    {
        found.Problem = KeptProblem::NoAccess;
        return found;
    }
    found.Played = *played;
    found.Waiting = *waiting;
    const SaveContent now = ContentOf(*played), kept = ContentOf(*waiting);
    const int last = (int)state.Contents.size() - 1, nowPlace = PlaceOf(state.Contents, now), keptPlace = PlaceOf(state.Contents, kept);
    const bool isKnown = nowPlace >= 0 || now == state.Base, isThere = !IsMissing(core);
    // after a power cut the file system can have made the file as long as it was, but without its bytes
    const bool isZeros = now.Size > 0 && now.Hash == 0 && state.Contents.back().Size > 0;
    found.IsPlayedWhole = !isThere || isKnown || (IsWhole(state, now.Size) && !isZeros);
    // the last place there's something of; an unknown one of the core's came after the last note
    int best = PlaceOf(state.Contents, state.Base);
    // (waiting.data goes once the real save is known to have it)
    if (!waiting->empty() && keptPlace >= 0 && keptPlace >= best)
    {
        found.Newest = Findings::Place::Waiting;
        best = keptPlace;
    }
    if (now.Size > 0 && found.IsPlayedWhole && (isKnown ? nowPlace : last + 1) > best)
    {
        found.Newest = Findings::Place::CoresFile;
        best = isKnown ? nowPlace : last + 1;
    }
    found.IsLastLost = isThere && (!found.IsPlayedWhole || best < last);
    // the state is written first, so waiting.data never has one that it doesn't know
    if (best < last && keptPlace < 0 && !IsMissing(folder / WAITING))
        found.Problem = KeptProblem::Damaged;
    return found;
}

}

SaveContent ContentOf(const std::string& data)
{
    if (data.find_first_not_of(data.empty() ? '\0' : data[0]) == std::string::npos)
        return {data.size(), data.empty() ? 0u : (unsigned char)data[0]};
    // FNV-1a, to tell equal saves from different ones
    uint64_t hash = 14695981039346656037ull;
    for (unsigned char c : data)
        hash = (hash ^ c) * 1099511628211ull;
    return {data.size(), hash};
}

std::string KeptProblemText(KeptProblem problem, const fs::path& folder)
{
    const std::string where = "\n\n" + PathToUtf8(folder), byHand = " To play without it, move the folder somewhere else." + where;
    switch (problem)
    {
    case KeptProblem::InUse:
        return "The app has a kept save for this game, but another window of it or another program is using that now. Wait a moment, then try again." + where;
    case KeptProblem::NoAccess:
        return "The app has a kept save for this game, but a file of it can't be read or written now. Is the disk full, or does another program use it?" + where;
    case KeptProblem::NoState:
        return "The app keeps a save that may be this game's, but the file that says whose it is is damaged or can't be read. The save is the .sav file or \"waiting.data\" "
            "in this folder." + byHand;
    case KeptProblem::Damaged:
        return "The app keeps a save of this game, but it's damaged: \"waiting.data\" in this folder isn't what the game saved." + byHand;
    case KeptProblem::None:
        break;
    }
    return "";
}

// Held while the folder is in use, so another run of the app leaves it alone; it goes with the process.
class WorkingSave::Lock
{
public:
    // null when it's held, and without [isMade] also when there's none
    static std::unique_ptr<Lock> Take(const fs::path& file, bool isMade = true)
    {
#ifdef _WIN32
        int handle = -1;
        if (_wsopen_s(&handle, file.c_str(), (isMade ? _O_CREAT : 0) | _O_RDWR | _O_NOINHERIT, _SH_DENYRW, _S_IREAD | _S_IWRITE) != 0)
            return nullptr;
#else
        int handle = open(file.c_str(), (isMade ? O_CREAT : 0) | O_RDWR | O_CLOEXEC, 0600);
        if (handle < 0)
            return nullptr;
        if (flock(handle, LOCK_EX | LOCK_NB) != 0)
        {
            close(handle);
            return nullptr;
        }
#endif
        return std::unique_ptr<Lock>(new Lock(handle));
    }
#ifdef _WIN32
    ~Lock() { _close(Handle); }
#else
    ~Lock() { close(Handle); }
#endif

private:
    explicit Lock(int handle) : Handle(handle) {}
    int Handle;
};

fs::path WorkingSavesFolder(const fs::path& profileDir)
{
    return profileDir / "working-saves";
}

WorkingSave::WorkingSave(fs::path folder, WorkingState state, std::unique_ptr<Lock> lock)
    : Dir(std::move(folder)), PathOfPlay(PathFromUtf8(state.PlayName)), Held(std::move(lock)), Now(state), Stored(std::move(state))
{
}

WorkingSave::~WorkingSave()
{
    if (IsUnused)
        Remove();
}

std::string WorkingSave::FolderNameOf(const std::string& saveName)
{
    // (a longer name may not fit a file name anymore, or on Windows the path)
    constexpr size_t MAX_BYTES = 40;
    return CutText(PathToUtf8(PathFromUtf8(saveName).stem()), MAX_BYTES) + ".";
}

std::shared_ptr<WorkingSave> WorkingSave::Create(const fs::path& profileDir, const WorkingState& wanted, const std::string& data)
{
    constexpr size_t MAX_NAME_BYTES = 60;
    constexpr int MAX_FOLDERS = 1000;
    WorkingState state = wanted;
    state.Base = ContentOf(data);
    AddContent(state.Contents, state.Base);
    state.PlayName = PathToUtf8(PathFromUtf8(state.Target.File).filename());
    const std::string name = FolderNameOf(state.PlayName) + std::to_string(time(nullptr));
    if (state.PlayName.size() > MAX_NAME_BYTES)
        state.PlayName = ShortSaveName(state.PlayName);
    std::error_code error;
    MakeFolders(WorkingSavesFolder(profileDir), error);
    for (int i = 1; !error && i <= MAX_FOLDERS; i++)
    {
        const fs::path folder = WorkingSavesFolder(profileDir) / PathFromUtf8(i == 1 ? name : name + "-" + std::to_string(i));
        // (false without an error: it's there already)
        std::unique_ptr<Lock> lock = fs::create_directory(folder, error) ? Lock::Take(folder / LOCK) : nullptr;
        if (!lock)
            continue;
        std::shared_ptr<WorkingSave> save(new WorkingSave(folder, state, std::move(lock)));
        save->Played = state.Base;
        // the state first: a folder without the save has nothing to lose, and one without a state couldn't say whose it is
        const bool isMade = WriteDurably(folder / STATE, ToText(state)) && WriteDurably(save->PlayFile(), data);
        save->IsUnused = true;
        return isMade ? save : nullptr;
    }
    return nullptr;
}

bool WorkingSave::HasSaveIn(const fs::path& folder)
{
    std::error_code error;
    if (!IsFolder(folder))
        return false;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        const fs::path name = it->path().filename();
        if (name != LOCK && name != STATE && name.extension() != ".tmp" && !(SaveFiles::IsFile(it->path()) && SaveFiles::SizeOf(it->path()) == 0))
            return true;
    }
    return (bool)error;
}

WorkingSave::Look WorkingSave::LookAt(const fs::path& folder)
{
    const std::unique_ptr<Lock> lock = Lock::Take(folder / LOCK, false);
    if (!lock && !IsMissing(folder / LOCK))
        return {KeptProblem::InUse, StateIn(folder).value_or(WorkingState()), false, 0};
    const Findings found = Examine(folder);
    const fs::path file = found.Newest == Findings::Place::Waiting ? folder / WAITING : folder / PathFromUtf8(found.State ? found.State->PlayName : "");
    return {found.Problem, found.State.value_or(WorkingState()), found.Newest != Findings::Place::RealSave, SaveFiles::TimeOf(file)};
}

WorkingSave::Opened WorkingSave::Open(const fs::path& folder, int keep)
{
    std::unique_ptr<Lock> lock = IsFolder(folder) ? Lock::Take(folder / LOCK) : nullptr;
    if (!lock)
        return {nullptr, HasSaveIn(folder) ? KeptProblem::InUse : KeptProblem::None, false};
    const Findings found = Examine(folder);
    if (found.Problem != KeptProblem::None)
        return {nullptr, found.Problem, false};
    std::shared_ptr<WorkingSave> save(new WorkingSave(folder, found.State.value_or(WorkingState()), std::move(lock)));
    if (!found.State)
    {
        // a start that was cut off before it had a save
        save->Remove();
        return {};
    }
    using Place = Findings::Place;
    const std::string* newest = found.Newest == Place::CoresFile ? &found.Played : found.Newest == Place::Waiting ? &found.Waiting : nullptr;
    const SaveContent content = newest ? ContentOf(*newest) : save->Now.Base;
    // any other one first, before a file is touched
    for (const std::string* other : {found.IsPlayedWhole ? &found.Played : nullptr, PlaceOf(save->Now.Contents, ContentOf(found.Waiting)) >= 0 ? &found.Waiting : nullptr})
    {
        if (other && !other->empty() && ContentOf(*other) != content && !SaveBackups().Add(save->PlayFile(), *other, keep))
            return {nullptr, KeptProblem::NoAccess, false};
    }
    std::lock_guard guard(save->Guard);
    save->Written = IsMissing(folder / WAITING) ? nullptr : std::make_shared<const std::string>(found.Waiting);
    if (found.Newest == Place::CoresFile)
    {
        save->Keep(std::make_shared<const std::string>(found.Played), content);
        if (save->Written == save->Data)
            SaveFiles::CopyTime(save->PlayFile(), folder / WAITING);
        return {save, KeptProblem::None, found.IsLastLost};
    }
    // what came later is lost, so it's no newest one anymore
    if (const int place = PlaceOf(save->Now.Contents, content); place >= 0)
        save->Now.Contents.resize((size_t)place + 1);
    save->Data = newest ? save->Written : nullptr;
    save->Played = content;
    if (!save->Store())
        fprintf(stderr, "saves: %s can't be written\n", PathToUtf8(folder).c_str());
    if (ContentOf(found.Played) != content)
        (void)SaveFiles::Remove(save->PlayFile());
    return {save, KeptProblem::None, found.IsLastLost};
}

WorkingSave::Opened WorkingSave::OpenInTime(const fs::path& folder, std::chrono::milliseconds limit, int keep, const std::atomic<bool>* isCancelled)
{
    const auto until = std::chrono::steady_clock::now() + limit;
    Opened opened = Open(folder, keep);
    while (opened.Problem != KeptProblem::None && std::chrono::steady_clock::now() < until && !(isCancelled && *isCancelled))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        opened = Open(folder, keep);
    }
    return opened;
}

std::vector<fs::path> WorkingSave::FoldersIn(const fs::path& profileDir)
{
    std::vector<fs::path> folders;
    std::error_code error;
    for (fs::directory_iterator it(WorkingSavesFolder(profileDir), error), end; !error && it != end; it.increment(error))
        folders.push_back(it->path());
    std::sort(folders.begin(), folders.end());
    return folders;
}

std::optional<WorkingState> WorkingSave::StateIn(const fs::path& folder)
{
    return ReadState(folder);
}

WorkingState WorkingSave::State() const
{
    std::lock_guard guard(Guard);
    return Now;
}

void WorkingSave::SetFullSize(uint64_t size)
{
    std::lock_guard guard(Guard);
    Now.FullSize = size;
    IsUnused = false;
    if (!Store())
        fprintf(stderr, "saves: %s can't be written\n", PathToUtf8(Dir / STATE).c_str());
}

bool WorkingSave::Store()
{
    if (Stored != Now)
    {
        if (!WriteDurably(Dir / STATE, ToText(Now)))
            return false;
        Stored = Now;
    }
    if (Written != Data)
    {
        if (Data ? !WriteDurably(Dir / WAITING, *Data) : !SaveFiles::Remove(Dir / WAITING))
            return false;
        Written = Data;
    }
    return true;
}

bool WorkingSave::IsStored() const
{
    std::lock_guard guard(Guard);
    return Stored == Now && Written == Data;
}

bool WorkingSave::IsCutOff() const
{
    const std::optional<uint64_t> size = SaveFiles::SizeOf(PlayFile());
    std::lock_guard guard(Guard);
    return size && !IsWhole(Now, *size);
}

void WorkingSave::Keep(std::shared_ptr<const std::string> data, const SaveContent& content)
{
    // on the disk before the real save hears of it: with no room for more, the core's own file is the copy there
    (void)FlushToDisk(PlayFile());
    const bool wasOlder = PlaceOf(Stored.Contents, content) >= 0 && Stored.Contents.back() != content;
    AddContent(Now.Contents, content);
    Data = std::move(data);
    Played = content;
    if (Store())
        return;
    fprintf(stderr, "saves: %s can't be written\n", PathToUtf8(Dir).c_str());
    // the game went back to an earlier content, which the next start would take for an old file: rather no state than a wrong one
    if (Stored != Now && wasOlder && SaveFiles::Remove(Dir / STATE))
        Stored = {};
}

WorkingSave::Taken WorkingSave::Take()
{
    std::optional<std::string> data = SaveFiles::Read(PlayFile());
    if (!data)
        return IsMissing(PlayFile()) ? Taken::Nothing : Taken::Unread;
    const SaveContent content = ContentOf(*data);
    std::lock_guard guard(Guard);
    if (IsRemoved)
        return Taken::Nothing;
    if (content == Played)
    {
        (void)Store(); // (tried once more, and told the first time)
        return Taken::Nothing;
    }
    if (!IsWhole(Now, content.Size))
        return Taken::CutOff;
    Keep(std::make_shared<const std::string>(std::move(*data)), content);
    return Taken::New;
}

std::shared_ptr<const std::string> WorkingSave::Waiting() const
{
    std::lock_guard guard(Guard);
    return Data;
}

int64_t WorkingSave::WaitingTime() const
{
    std::lock_guard guard(Guard);
    return SaveFiles::TimeOf(Written == Data ? Dir / WAITING : PlayFile());
}

DeliveryJob WorkingSave::NextJob(int keep) const
{
    DeliveryJob job;
    job.Keep = keep;
    job.Backups = Backups();
    std::lock_guard guard(Guard);
    job.Target = Now.Target;
    job.Data = Data;
    job.Ours = {Now.Base};
    if (const int place = PlaceOf(Now.Contents, Now.Base); place >= 0)
        job.Ours.insert(job.Ours.end(), Now.Contents.begin() + place + 1, Now.Contents.end());
    return job;
}

void WorkingSave::Settle(const DeliveryJob& job, const Delivery& delivery)
{
    for (const fs::path& file : delivery.HasBackups ? job.Backups : std::vector<fs::path>())
        (void)SaveFiles::Remove(file);
    if (!job.Data || delivery.What != Delivery::Result::Done)
        return;
    std::lock_guard guard(Guard);
    Now.Base = ContentOf(*job.Data);
    Now.BaseTime = delivery.Time;
    // (else a newer one is still on its way)
    if (Data && *Data == *job.Data)
        Data.reset();
    (void)Store(); // (the next start sees that the real save has it)
}

bool WorkingSave::ForgetLeft()
{
    std::lock_guard guard(Guard);
    Now.Base = UNKNOWN;
    return Store();
}

bool WorkingSave::BackUpLeft(int keep)
{
    const std::optional<std::string> data = SaveFiles::Read(PlayFile());
    return data && ContentOf(*data) == State().Contents.back() && SaveBackups().Add(PlayFile(), *data, keep);
}

std::vector<fs::path> WorkingSave::Backups() const
{
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::directory_iterator it(Dir / SAVE_BACKUP_FOLDER, error), end; !error && it != end; it.increment(error))
    {
        if (it->path().extension() == ".bak")
            files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

void WorkingSave::Remove()
{
    std::lock_guard guard(Guard);
    IsRemoved = true;
    IsUnused = false;
    Data.reset();
    // the state last, so a folder that's left over has nothing in it that counts
    std::error_code error;
    if (!PathOfPlay.empty())
        (void)SaveFiles::Remove(PlayFile());
    (void)SaveFiles::Remove(Dir / WAITING);
    (void)RemoveTree(Dir / SAVE_BACKUP_FOLDER, error);
    Held.reset();
    (void)RemoveTree(Dir, error);
}

namespace
{

// Deliver, or nothing when the real save changed under way and has to be looked at once more
std::optional<Delivery> DeliverOnce(const DeliveryJob& job)
{
    const fs::path link = PathFromUtf8(job.Target.File);
    if (!IsThere({link.parent_path(), job.Target.Place}))
        return Delivery {Delivery::Result::Away};
    // a linked save stays a link
    std::error_code error;
    const fs::path file = WriteTarget(link, error);
    const std::optional<std::string> there = error ? std::nullopt : ContentAt(file);
    if (!there)
        return Delivery {Delivery::Result::Failed};
    SaveBackups backups;
    Delivery delivery;
    delivery.HasBackups = std::all_of(job.Backups.begin(), job.Backups.end(), [&](const fs::path& backup) { return backups.Adopt(backup, link, job.Keep); });
    auto end = [&](Delivery::Result what)
    {
        delivery.What = what;
        delivery.Time = SaveFiles::TimeOf(file);
        return delivery;
    };
    if (job.IsAtStart && !delivery.HasBackups)
        return end(Delivery::Result::Failed);
    if (!job.Data)
        return end(Delivery::Result::Done);
    if (*there == *job.Data)
        return end(SaveFiles::IsOnDisk(file) ? Delivery::Result::Done : Delivery::Result::Failed);
    if (!std::count(job.Ours.begin(), job.Ours.end(), ContentOf(*there)))
        return end(Delivery::Result::Changed);
    if (job.IsAtStart && !backups.Add(link, *there, job.Keep))
        return end(Delivery::Result::Failed);
    const SaveFiles::ReplaceResult result = SaveFiles::Replace(file, *job.Data, [&] { return ContentAt(file) == there; });
    if (result == SaveFiles::ReplaceResult::Refused)
        return std::nullopt;
    return end(result == SaveFiles::ReplaceResult::Done && SaveFiles::Read(file) == *job.Data ? Delivery::Result::Done : Delivery::Result::Failed);
}

}

Delivery Deliver(const DeliveryJob& job)
{
    constexpr int TRIES = 3;
    for (int i = 0; i < TRIES; i++)
    {
        if (std::optional<Delivery> delivery = DeliverOnce(job))
            return *delivery;
    }
    return {};
}

}
