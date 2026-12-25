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
    // (held here, as the loop doesn't keep a temporary)
    const picojson::value sent = get("sent");
    for (size_t i = 0; sent.is<picojson::array>() && i < sent.get<picojson::array>().size(); i++)
        state.Sent.push_back(ContentFrom(sent.get<picojson::array>()[i]));
    if (!get("file").is<std::string>() || !get("rom").is<std::string>())
        return std::nullopt;
    return state;
}

// [now] is [old] written over with [data] up to some point
bool IsPartOf(const std::string& now, const std::string& old, const std::string& data)
{
    if (now.size() > std::max(old.size(), data.size()))
        return false;
    size_t cut = std::mismatch(now.begin(), now.end(), data.begin(), data.end()).first - now.begin();
    return std::equal(now.begin() + (std::ptrdiff_t)cut, now.end(), old.begin() + (std::ptrdiff_t)std::min(cut, old.size()), old.end())
        || cut == now.size();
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

std::shared_ptr<WorkingSave> WorkingSave::Create(const fs::path& profileDir, const WorkingState& state, const std::string& data)
{
    std::string name = PathToUtf8(PathFromUtf8(state.Target.File).stem()) + "." + std::to_string(time(nullptr));
    fs::path folder = WorkingSavesFolder(profileDir) / PathFromUtf8(name);
    for (int i = 2; !IsMissing(folder); i++)
        folder = WorkingSavesFolder(profileDir) / PathFromUtf8(name + "-" + std::to_string(i));
    std::error_code error;
    MakeFolders(folder, error);
    std::unique_ptr<Lock> lock = Lock::Take(folder / LOCK);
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

std::shared_ptr<WorkingSave> WorkingSave::Open(const fs::path& folder, bool* wasCutOff)
{
    std::unique_ptr<Lock> lock = IsFolder(folder) ? Lock::Take(folder / LOCK) : nullptr;
    if (!lock)
        return nullptr;
    std::optional<WorkingState> state = ReadState(folder);
    std::shared_ptr<WorkingSave> save(new WorkingSave(folder, state.value_or(WorkingState()), std::move(lock)));
    if (!state)
    {
        // a start that was cut off before it had a save; anything else is left for a person
        if (IsMissing(folder / WAITING) && IsMissing(folder / STATE))
            save->Remove();
        return nullptr;
    }
    if (std::optional<std::string> waiting = SaveFiles::Read(folder / WAITING))
    {
        // the real save had it when the app ended before it could clear this
        if (ContentOf(*waiting) == state->Base && !state->IsInPlace)
            SaveFiles::Remove(folder / WAITING);
        else
            save->Data = std::make_shared<const std::string>(std::move(*waiting));
    }
    save->Played = save->Data ? ContentOf(*save->Data) : state->Base;
    // what the core wrote last may not have been taken yet
    const bool isCutOff = save->Take() == Taken::CutOff;
    if (isCutOff)
        fprintf(stderr, "saves: the last save of %s was cut off, so the one before it counts\n", state->Rom.c_str());
    if (wasCutOff)
        *wasCutOff = isCutOff;
    if (save->HasAnything())
        return save;
    save->Remove();
    return nullptr;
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
    return Dir / PathFromUtf8(Now.Target.File).filename();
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
    if (!StoreState())
        fprintf(stderr, "saves: %s can't be written\n", PathToUtf8(Dir / STATE).c_str());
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
        return Taken::Nothing;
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

std::shared_ptr<const std::string> WorkingSave::Waiting() const
{
    std::lock_guard guard(Guard);
    return Data;
}

int64_t WorkingSave::WaitingTime() const
{
    return SaveFiles::TimeOf(Dir / WAITING);
}

bool WorkingSave::KeepReplaced(const std::string& old)
{
    std::lock_guard guard(Guard);
    if (!WriteDurably(Dir / REPLACED, old))
        return false;
    Now.IsInPlace = true;
    if (StoreState())
        return true;
    Now.IsInPlace = false;
    return false;
}

std::string WorkingSave::Replaced() const
{
    return SaveFiles::Read(Dir / REPLACED).value_or("");
}

bool WorkingSave::MarkDelivered(const SaveContent& content)
{
    std::lock_guard guard(Guard);
    WorkingState before = Now;
    Now.Base = content;
    Now.IsInPlace = false;
    const bool isAll = !Data || ContentOf(*Data) == content;
    // a newer one is still on its way
    Now.Sent = isAll ? std::vector<SaveContent>() : std::vector<SaveContent> {ContentOf(*Data)};
    if (!StoreState())
    {
        Now = before;
        return false;
    }
    if (isAll)
    {
        Data.reset();
        SaveFiles::Remove(Dir / WAITING);
    }
    SaveFiles::Remove(Dir / REPLACED);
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
    if (!Now.Target.File.empty())
        SaveFiles::Remove(Dir / PathFromUtf8(Now.Target.File).filename());
    Held.reset();
    std::error_code error;
    (void)RemoveTree(Dir, error); // (what's left has no save in it, and goes with the next start)
}

Delivery Deliver(const DeliveryJob& job)
{
    const fs::path link = PathFromUtf8(job.Target.File);
    if (!IsThere({link.parent_path(), job.Target.Place}))
        return {Delivery::Result::Away};
    // a linked save stays a link
    std::error_code error;
    const fs::path file = WriteTarget(link, error);
    std::optional<std::string> there = error ? std::nullopt : IsMissing(file) ? std::string() : SaveFiles::Read(file);
    if (!there)
        return {Delivery::Result::Failed};
    SaveBackups backups;
    auto done = [&]
    {
        Delivery delivery {Delivery::Result::Done};
        delivery.HasBackups = std::all_of(job.Backups.begin(), job.Backups.end(),
            [&](const fs::path& backup) { return backups.Adopt(backup, link, job.Keep); });
        return delivery;
    };
    const SaveContent now = ContentOf(*there);
    if (!job.Data || *there == *job.Data)
        return done();
    const bool isOurs = now == job.Base || std::count(job.Sent.begin(), job.Sent.end(), now)
        || (job.IsInPlace && IsPartOf(*there, job.Replaced, *job.Data));
    if (!isOurs && !job.IsForced)
        return {Delivery::Result::Changed, *there, SaveFiles::TimeOf(file)};
    // (the app's own is as it was at the game's start, and half a save is no backup)
    const bool isBackedUp = !job.BacksUp || there->empty() || job.IsInPlace || backups.BackUpOnDisk(link, job.Keep);
    if (!isBackedUp && !isOurs)
        return {Delivery::Result::Failed};
    if (SaveFiles::Replace(file, *job.Data))
        return done();
    if (!job.MayWriteInPlace)
        return {Delivery::Result::InPlace, *there};
    return SaveFiles::WriteInPlace(file, *job.Data) ? done() : Delivery {Delivery::Result::Failed};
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
    job.Replaced = state.IsInPlace ? save.Replaced() : "";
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
    DeliveryJob job = DeliveryOf(save, keep);
    job.IsForced = isForced;
    job.BacksUp = true;
    Delivery delivery = deliver(job);
    if (delivery.What == Delivery::Result::InPlace && save.KeepReplaced(delivery.There))
    {
        job.MayWriteInPlace = true;
        delivery = deliver(job);
    }
    if (delivery.What == Delivery::Result::Done && !Settle(save, job, delivery))
        return Delivery::Result::Failed;
    return delivery.What == Delivery::Result::InPlace ? Delivery::Result::Failed : delivery.What;
}

}
