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
constexpr const char* REPLACED = "replaced.data";
constexpr const char* WRITING = "writing.data";
constexpr const char* STATE = "state.json";
constexpr const char* LOCK = "lock";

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

std::optional<WorkingState> ReadState(const fs::path& folder)
{
    std::optional<std::string> text = SaveFiles::Read(folder / STATE);
    picojson::value root;
    if (!text || !ParseJson(*text, root).empty() || !root.is<picojson::object>())
        return std::nullopt;
    auto get = [&](const char* key) { return root.contains(key) ? root.get(key) : picojson::value(); };
    auto number = [&](const char* key) { return strtoull(get(key).to_str().c_str(), nullptr, 10); };
    WorkingState state;
    state.Rom = get("rom").to_str();
    state.RomSize = number("rom_size");
    state.RomTime = (int64_t)number("rom_time");
    state.Target = {get("file").to_str(), get("place").to_str()};
    state.Base = ContentFrom(get("base"));
    state.IsInPlace = get("in_place").to_str() == "true";
    state.FullSize = number("full_size");
    state.PlayName = PathToUtf8(PathFromUtf8(get("play").to_str()).filename());
    // (held here, as the loop doesn't keep a temporary)
    const picojson::value sent = get("sent");
    for (size_t i = 0; sent.is<picojson::array>() && i < sent.get<picojson::array>().size(); i++)
        state.Sent.push_back(ContentFrom(sent.get<picojson::array>()[i]));
    if (!get("file").is<std::string>() || !get("rom").is<std::string>() || state.PlayName.empty())
        return std::nullopt;
    return state;
}

// [now] is [old] while it's written over with [data]: after a power cut the parts can be on the disk in any order
bool IsPartOf(const std::string& now, const std::string& old, const std::string& data)
{
    if (now.size() > std::max(old.size(), data.size()))
        return false;
    for (size_t i = 0; i < now.size(); i++)
    {
        if (!(i < data.size() && now[i] == data[i]) && !(i < old.size() && now[i] == old[i]))
            return false;
    }
    return true;
}

// a save's whole content; an empty string when there's none, and nothing when that can't be told
std::optional<std::string> ContentAt(const fs::path& file)
{
    return IsMissing(file) ? std::string() : SaveFiles::Read(file);
}

}

SaveContent ContentOf(const std::string& data)
{
    // FNV-1a, to tell equal saves from different ones; an empty one has no hash
    uint64_t hash = 14695981039346656037ull;
    for (unsigned char c : data)
        hash = (hash ^ c) * 1099511628211ull;
    return {data.size(), data.empty() ? 0 : hash};
}

// Held while the folder is in use, so another run of the app leaves it alone; it goes with the process.
class WorkingSave::Lock
{
public:
    static std::unique_ptr<Lock> Take(const fs::path& file)
    {
#ifdef _WIN32
        int handle = -1;
        if (_wsopen_s(&handle, file.c_str(), _O_CREAT | _O_RDWR | _O_NOINHERIT, _SH_DENYRW, _S_IREAD | _S_IWRITE) != 0)
            return nullptr;
#else
        int handle = open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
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
    : Dir(std::move(folder)), Held(std::move(lock)), Now(std::move(state))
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
    constexpr int TRIES = 5;
    WorkingState state = wanted;
    state.PlayName = PathToUtf8(PathFromUtf8(state.Target.File).filename());
    const std::string name = FolderNameOf(state.PlayName) + std::to_string(time(nullptr));
    if (state.PlayName.size() > MAX_NAME_BYTES)
        state.PlayName = ShortSaveName(state.PlayName);
    fs::path folder;
    std::unique_ptr<Lock> lock;
    int number = 1;
    // (the list in the settings can have looked into the new folder first, and taken it for a useless one)
    for (int i = 0; i < TRIES && !lock; i++)
    {
        do
            folder = WorkingSavesFolder(profileDir) / PathFromUtf8(number == 1 ? name : name + "-" + std::to_string(number));
        while (number++ && !IsMissing(folder));
        std::error_code error;
        MakeFolders(folder, error);
        lock = Lock::Take(folder / LOCK);
    }
    if (!lock)
        return nullptr;
    std::shared_ptr<WorkingSave> save(new WorkingSave(folder, state, std::move(lock)));
    save->Played = ContentOf(data);
    // the state first: a folder without the save has nothing to lose, and one without a state couldn't say whose it is
    bool isMade = save->StoreState() && WriteDurably(save->PlayFile(), data);
    save->IsUnused = true;
    if (isMade)
        return save;
    save->Remove();
    return nullptr;
}

bool WorkingSave::HasSaveIn(const fs::path& folder)
{
    return IsFolder(folder) && !(IsMissing(folder / WAITING) && IsMissing(folder / STATE));
}

WorkingSave::Opened WorkingSave::Open(const fs::path& folder, Leftover leftover)
{
    Opened opened;
    std::unique_ptr<Lock> lock = IsFolder(folder) ? Lock::Take(folder / LOCK) : nullptr;
    if (!lock)
    {
        opened.IsBusy = HasSaveIn(folder);
        return opened;
    }
    std::optional<WorkingState> state = ReadState(folder);
    std::shared_ptr<WorkingSave> save(new WorkingSave(folder, state.value_or(WorkingState()), std::move(lock)));
    if (!state)
    {
        // a start that was cut off before it had a save; anything else is left for a person
        if (!HasSaveIn(folder) && leftover != Leftover::Keep)
            save->Remove();
        opened.IsBusy = HasSaveIn(folder);
        return opened;
    }
    const std::optional<std::string> waiting = ContentAt(folder / WAITING);
    // (one that's there but can't be read is never taken for none)
    if (!waiting)
    {
        opened.IsBusy = true;
        return opened;
    }
    // the real save had it when the app ended before it could clear this
    if (!waiting->empty() && (state->IsInPlace || ContentOf(*waiting) != state->Base))
        save->Data = std::make_shared<const std::string>(*waiting);
    const std::shared_ptr<const std::string> older = save->Data;
    save->Played = older ? ContentOf(*older) : state->Base;
    // what the core wrote last may not have been taken yet
    const Taken taken = save->TakeAfterCrash();
    opened.IsBusy = taken == Taken::Unread;
    opened.WasCutOff = taken == Taken::CutOff;
    if (opened.IsBusy)
        return opened;
    if (opened.WasCutOff)
        fprintf(stderr, "saves: the last save of %s was cut off, so the one before it counts\n", state->Rom.c_str());
    // after a power cut the core's file can be whole by its size only
    if (taken == Taken::New && older && !SaveBackups().Add(save->PlayFile(), *older, SAVE_BACKUPS_KEPT))
        fprintf(stderr, "saves: the save before the last one of %s isn't backed up\n", state->Rom.c_str());
    // (the list in the settings leaves a cut-off one as it is, so the next start still tells; one that plays on it stops when this fails)
    if (leftover != Leftover::Keep || !opened.WasCutOff)
        (void)save->ReadyPlayFile();
    if (!save->Waiting())
        opened.Left = KnownSave {state->Target, state->Base};
    // (after a crash nothing else may have it, once something changes the real save)
    if (const std::optional<std::string> last = ContentAt(save->PlayFile()); leftover == Leftover::BackUp && opened.Left && last && ContentOf(*last) == state->Base)
        (void)SaveBackups().Add(save->PlayFile(), *last, SAVE_BACKUPS_KEPT);
    if (save->HasAnything())
        opened.Save = std::move(save);
    else if (leftover != Leftover::Keep)
        save->Remove();
    return opened;
}

WorkingSave::Opened WorkingSave::OpenInTime(const fs::path& folder, std::chrono::milliseconds limit, Leftover leftover,
    const std::atomic<bool>* isCancelled)
{
    const auto until = std::chrono::steady_clock::now() + limit;
    Opened opened = Open(folder, leftover);
    while (opened.IsBusy && std::chrono::steady_clock::now() < until && !(isCancelled && *isCancelled))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        opened = Open(folder, leftover);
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

fs::path WorkingSave::PlayFile() const
{
    std::lock_guard guard(Guard);
    return Dir / PathFromUtf8(Now.PlayName);
}

WorkingState WorkingSave::State() const
{
    std::lock_guard guard(Guard);
    return Now;
}

bool WorkingSave::ReadyPlayFile()
{
    std::lock_guard guard(Guard);
    return WritePlayFile();
}

bool WorkingSave::WritePlayFile()
{
    const fs::path file = Dir / PathFromUtf8(Now.PlayName);
    if (!Data)
        return true;
    if (SaveFiles::Read(file) != *Data && !WriteDurably(file, *Data))
        return false;
    Played = ContentOf(*Data);
    return true;
}

bool WorkingSave::SetRom(const std::string& rom, uint64_t size, int64_t time)
{
    std::lock_guard guard(Guard);
    WorkingState state = Now;
    state.Rom = rom;
    state.RomSize = size;
    state.RomTime = time;
    return StoreState(state);
}

void WorkingSave::SetFullSize(uint64_t size)
{
    std::lock_guard guard(Guard);
    Now.FullSize = size;
    IsUnused = false;
    if (!StoreState())
        fprintf(stderr, "saves: %s can't be written\n", PathToUtf8(Dir / STATE).c_str());
}

bool WorkingSave::StoreState(const WorkingState& state)
{
    WorkingState before = std::exchange(Now, state);
    if (StoreState())
        return true;
    Now = std::move(before);
    return false;
}

bool WorkingSave::StoreState()
{
    picojson::array sent;
    for (const SaveContent& content : Now.Sent)
        sent.push_back(ToJson(content));
    picojson::object root;
    root["rom"] = picojson::value(Now.Rom);
    root["rom_size"] = picojson::value(std::to_string(Now.RomSize));
    root["rom_time"] = picojson::value(std::to_string(Now.RomTime));
    root["file"] = picojson::value(Now.Target.File);
    root["place"] = picojson::value(Now.Target.Place);
    root["base"] = ToJson(Now.Base);
    root["sent"] = picojson::value(sent);
    root["in_place"] = picojson::value(Now.IsInPlace);
    root["full_size"] = picojson::value(std::to_string(Now.FullSize));
    root["play"] = picojson::value(Now.PlayName);
    return WriteDurably(Dir / STATE, picojson::value(root).serialize(true));
}

bool WorkingSave::IsWhole(uint64_t size) const
{
    return Now.FullSize ? size == Now.FullSize : size >= Played.Size && size > 0;
}

bool WorkingSave::IsCutOff() const
{
    const std::optional<uint64_t> size = SaveFiles::SizeOf(PlayFile());
    std::lock_guard guard(Guard);
    return size && !IsWhole(*size);
}

WorkingSave::Taken WorkingSave::Take()
{
    const fs::path file = PlayFile();
    std::optional<std::string> data = SaveFiles::Read(file);
    if (!data)
        return IsMissing(file) ? Taken::Nothing : Taken::Unread;
    SaveContent content = ContentOf(*data);
    std::lock_guard guard(Guard);
    if (IsRemoved || content == Played)
        return Taken::Nothing;
    if (!IsWhole(content.Size))
        return Taken::CutOff;
    // on the disk before the real save hears of it, and the state before the real save is touched
    // (on a full disk the core's own file is the copy there, which the next start takes just as well)
    if (!WriteDurably(Dir / WAITING, *data))
    {
        fprintf(stderr, "saves: %s can't be written\n", PathToUtf8(Dir / WAITING).c_str());
        (void)FlushToDisk(file);
    }
    Data = std::make_shared<const std::string>(std::move(*data));
    Played = content;
    // the oldest ones are long replaced by newer ones, or never got there
    constexpr size_t MAX_SENT = 64;
    if (Now.Sent.size() >= MAX_SENT)
        Now.Sent.erase(Now.Sent.begin());
    Now.Sent.push_back(content);
    if (!StoreState())
    {
        Now.Sent.pop_back();
        fprintf(stderr, "saves: %s can't be written\n", PathToUtf8(Dir / STATE).c_str());
    }
    return Taken::New;
}

WorkingSave::Taken WorkingSave::TakeAfterCrash()
{
    const std::optional<std::string> data = ContentAt(PlayFile());
    if (data && !data->empty() && (Data || Now.Base.Size > 0))
    {
        // the file system can have made the file longer without its bytes
        if (data->find_first_not_of('\0') == std::string::npos)
            return Taken::CutOff;
        // or have brought back an older content, while what waits was on the disk for sure
        const SaveContent content = ContentOf(*data);
        if (Data && content != ContentOf(*Data) && (content == Now.Base || std::count(Now.Sent.begin(), Now.Sent.end(), content)))
            return Taken::Nothing;
    }
    return Take();
}

std::shared_ptr<const std::string> WorkingSave::Waiting() const
{
    std::lock_guard guard(Guard);
    return Data;
}

int64_t WorkingSave::WaitingTime() const
{
    return SaveFiles::TimeOf(Dir / WAITING);
}

bool WorkingSave::KeepReplaced(const std::string& old, const std::string& data)
{
    std::lock_guard guard(Guard);
    if (!WriteDurably(Dir / REPLACED, old) || !WriteDurably(Dir / WRITING, data))
        return false;
    WorkingState state = Now;
    state.IsInPlace = true;
    return StoreState(state);
}

std::string WorkingSave::Replaced() const
{
    return SaveFiles::Read(Dir / REPLACED).value_or("");
}

std::optional<std::string> WorkingSave::Writing() const
{
    return SaveFiles::Read(Dir / WRITING);
}

bool WorkingSave::BackUpReplaced()
{
    if (!Now.IsInPlace)
        return true;
    const std::optional<std::string> old = ContentAt(Dir / REPLACED);
    return old && SaveBackups().Add(Dir / PathFromUtf8(Now.PlayName), *old, SAVE_BACKUPS_KEPT);
}

bool WorkingSave::MoveTo(const SaveId& target, const SaveContent& there)
{
    std::lock_guard guard(Guard);
    WorkingState state = Now;
    state.Target = target;
    state.Base = there;
    state.Sent.clear();
    state.IsInPlace = false;
    // (the state still knows an older file of the core's by its content)
    if (!WritePlayFile() || !BackUpReplaced() || !StoreState(state))
        return false;
    SaveFiles::Remove(Dir / REPLACED);
    SaveFiles::Remove(Dir / WRITING);
    return true;
}

bool WorkingSave::ForgetLeft()
{
    std::lock_guard guard(Guard);
    WorkingState state = Now;
    // no save has it: an empty one's hash is 0
    state.Base = {0, 1};
    state.Sent.clear();
    state.IsInPlace = false;
    return WritePlayFile() && BackUpReplaced() && StoreState(state);
}

bool WorkingSave::MarkDelivered(const SaveContent& content)
{
    std::lock_guard guard(Guard);
    WorkingState state = Now;
    state.Base = content;
    state.IsInPlace = false;
    const bool isAll = !Data || ContentOf(*Data) == content;
    // a newer one is still on its way
    state.Sent = isAll ? std::vector<SaveContent>() : std::vector<SaveContent> {ContentOf(*Data)};
    if (!StoreState(state))
        return false;
    if (isAll)
    {
        Data.reset();
        SaveFiles::Remove(Dir / WAITING);
    }
    SaveFiles::Remove(Dir / REPLACED);
    SaveFiles::Remove(Dir / WRITING);
    return true;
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

void WorkingSave::ForgetBackups(const std::vector<fs::path>& files)
{
    for (const fs::path& file : files)
        SaveFiles::Remove(file);
}

void WorkingSave::Remove()
{
    std::lock_guard guard(Guard);
    IsRemoved = true;
    IsUnused = false;
    Data.reset();
    // the saves first, so a folder that's left over has nothing in it that counts
    SaveFiles::Remove(Dir / WAITING);
    if (!Now.PlayName.empty())
        SaveFiles::Remove(Dir / PathFromUtf8(Now.PlayName));
    Held.reset();
    std::error_code error;
    (void)RemoveTree(Dir, error); // (what's left has no save in it, and goes with the next start)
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
    const Delivery failed {Delivery::Result::Failed};
    if (!there)
        return failed;
    SaveBackups backups;
    auto done = [&]
    {
        Delivery delivery {Delivery::Result::Done};
        delivery.HasBackups = std::all_of(job.Backups.begin(), job.Backups.end(),
            [&](const fs::path& backup) { return backups.Adopt(backup, link, job.Keep); });
        return delivery;
    };
    if (!job.Data)
        return done();
    const bool isThere = *there == *job.Data;
    // (one that's written in place, or whose last write the disk didn't confirm, can have it in memory only)
    if (isThere && !job.IsInPlace && !job.IsRetry)
        return SaveFiles::IsOnDisk(file) ? done() : failed;
    const SaveContent now = ContentOf(*there);
    const bool isOurs = isThere || now == job.Base || std::count(job.Sent.begin(), job.Sent.end(), now)
        || (job.IsInPlace && IsPartOf(*there, job.Replaced, *job.Data));
    if (!isOurs && !job.IsForced)
        return Delivery {Delivery::Result::Changed, *there, SaveFiles::TimeOf(file)};
    // (the app's own is as it was at the game's start, and half a save is no backup)
    const bool isBackedUp = isThere || !job.BacksUp || there->empty() || job.IsInPlace || backups.BackUpOnDisk(link, job.Keep);
    if (!isBackedUp && !isOurs)
        return failed;
    auto isUnchanged = [&] { return ContentAt(file) == there; };
    switch (SaveFiles::Replace(file, *job.Data, isUnchanged))
    {
    case SaveFiles::ReplaceResult::Done: return done();
    case SaveFiles::ReplaceResult::NotFlushed: return failed;
    case SaveFiles::ReplaceResult::Refused: return std::nullopt;
    case SaveFiles::ReplaceResult::Failed: break;
    }
    if (!job.MayWriteInPlace)
        return Delivery {Delivery::Result::InPlace, *there};
    if (!isUnchanged())
        return std::nullopt;
    return SaveFiles::WriteInPlace(file, *job.Data) ? done() : failed;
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
    return {Delivery::Result::Failed};
}

DeliveryJob DeliveryOf(const WorkingSave& save, int keep)
{
    const WorkingState state = save.State();
    DeliveryJob job;
    job.Target = state.Target;
    job.Data = save.Waiting();
    job.Base = state.Base;
    job.Sent = state.Sent;
    job.IsInPlace = job.MayWriteInPlace = state.IsInPlace;
    if (state.IsInPlace)
    {
        // this one to its end first, also when the game saved again
        if (std::optional<std::string> writing = save.Writing())
            job.Data = std::make_shared<const std::string>(std::move(*writing));
        job.Replaced = save.Replaced();
    }
    job.Keep = keep;
    job.Backups = save.Backups();
    return job;
}

bool Settle(WorkingSave& save, const DeliveryJob& job, const Delivery& delivery)
{
    if (delivery.HasBackups)
        save.ForgetBackups(job.Backups);
    return !job.Data || save.MarkDelivered(ContentOf(*job.Data));
}

Delivery::Result BringBack(WorkingSave& save, bool isForced, int keep, const std::function<Delivery(const DeliveryJob& job)>& deliver)
{
    // one that was being written in place comes first, then the newer one
    constexpr int PASSES = 2;
    for (int i = 0; i < PASSES; i++)
    {
        DeliveryJob job = DeliveryOf(save, keep);
        job.IsForced = isForced;
        job.BacksUp = true;
        Delivery delivery = deliver(job);
        if (delivery.What == Delivery::Result::InPlace && job.Data && save.KeepReplaced(delivery.There, *job.Data))
        {
            job.IsInPlace = job.MayWriteInPlace = true;
            job.Replaced = delivery.There;
            delivery = deliver(job);
        }
        if (delivery.What == Delivery::Result::InPlace || (delivery.What == Delivery::Result::Done && !Settle(save, job, delivery)))
            return Delivery::Result::Failed;
        if (delivery.What != Delivery::Result::Done || !save.Waiting())
            return delivery.What;
    }
    return Delivery::Result::Failed;
}

}
