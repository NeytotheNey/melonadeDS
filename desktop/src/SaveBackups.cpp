#include "SaveBackups.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <fstream>

#include "FileUtil.h"
#include "SaveLocations.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// larger than any cart's save memory
constexpr uint64_t MAX_SAVE_BYTES = 64 * 1024 * 1024;

enum class ReadResult { Usable, Nothing, Unusable };

// The whole of [file]; a short read, or one of a file that changed meanwhile, is never usable.
ReadResult ReadWhole(const fs::path& file, std::vector<char>& data)
{
    if (IsMissing(file))
        return ReadResult::Nothing;
    std::error_code error;
    uint64_t size = FileSize(file, error);
    if (error || size > MAX_SAVE_BYTES)
        return ReadResult::Unusable;
    std::ifstream in(file, std::ios::binary);
    // one byte more, to see a file that grew
    data.resize((size_t)size + 1);
    in.read(data.data(), (std::streamsize)data.size());
    size_t got = (size_t)in.gcount();
    if (!in.is_open() || in.bad() || got != size)
        return ReadResult::Unusable;
    data.resize(got);
    return got ? ReadResult::Usable : ReadResult::Nothing;
}

fs::path FolderOf(const fs::path& save)
{
    return save.parent_path() / SAVE_BACKUP_FOLDER;
}

fs::path FileOf(const fs::path& folder, const std::string& name)
{
    return LongPath(folder / PathFromUtf8(name));
}

// when [name], a backup of [save], was made; its name can be the short one
std::optional<BackupTime> TimeOfBackup(const std::string& saveName, const std::string& name)
{
    std::optional<BackupTime> time = ParseBackupTime(saveName, name);
    return time ? time : ParseBackupTime(ShortSaveName(saveName), name);
}

// The file name of a backup of the save [saveName], with ShortSaveName where the whole name is too long for one.
std::string BackupNameOf(const std::string& saveName, const BackupTime& time)
{
    constexpr size_t MAX_NAME_BYTES = 255;
    const std::string name = BackupName(saveName, time);
    // (with ".tmp" while it's written)
    return name.size() + 4 > MAX_NAME_BYTES ? BackupName(ShortSaveName(saveName), time) : name;
}

// [wanted], or later when a backup there is of that time or a later one
BackupTime FreeTime(const std::vector<SaveBackup>& newestFirst, const BackupTime& wanted)
{
    return newestFirst.empty() ? wanted : LaterBackupTime(wanted, newestFirst[0].Time);
}

// [save]'s backups in [folder], newest first; false when it can't be listed whole. A folder that isn't there has none.
bool ListFolder(const fs::path& folder, const std::string& saveName, std::vector<SaveBackup>& out)
{
    if (IsMissing(folder))
        return true;
    std::error_code error;
    fs::directory_iterator it(folder, error), end;
    for (; !error && it != end; it.increment(error))
    {
        std::string name = PathToUtf8(it->path().filename());
        std::optional<BackupTime> time = TimeOfBackup(saveName, name);
        const fs::path file = FileOf(folder, name);
        if (!time || !SaveFiles::IsFile(file))
            continue;
        out.push_back({name, *time, ShownBackupTime(*time, LocalBackupTime(SaveFiles::TimeOf(file))), SaveFiles::SizeOf(file).value_or(0), {}});
    }
    std::sort(out.begin(), out.end(), [](const SaveBackup& a, const SaveBackup& b) { return a.Time > b.Time; });
    return !error;
}

// [other] is only there to be used again
bool HasContent(const fs::path& folder, const SaveBackup& backup, const std::vector<char>& data, std::vector<char>& other)
{
    return backup.Size == data.size() && ReadWhole(FileOf(folder, backup.Name), other) == ReadResult::Usable && other == data;
}

void Prune(const fs::path& folder, const std::vector<SaveBackup>& newestFirst, int keep, const std::vector<std::string>& kept)
{
    std::vector<std::string> names;
    for (const SaveBackup& backup : newestFirst)
        names.push_back(backup.Name);
    for (const std::string& name : BackupsToPrune(names, keep, kept))
        (void)SaveFiles::Remove(FileOf(folder, name));
}

// [save] as text to compare, without file work
std::string PathText(const fs::path& save)
{
    std::error_code error;
    fs::path whole = AbsolutePath(save, error);
    std::string text = PathToUtf8(NormalPath(error ? save : whole));
#ifdef _WIN32
    for (char& c : text)
        c = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
#endif
    return text;
}

// What two paths of one file have in common, for a game started by another path than the library's
std::string SaveKey(const fs::path& save)
{
    std::error_code error;
    fs::path whole = ResolvedPath(save, error);
    return PathText(error ? save : whole);
}

}

bool SaveBackups::IsRestoring(const fs::path& save)
{
    std::string text = PathText(save);
    std::lock_guard guard(Lock);
    return RestoringText == text;
}

bool SaveBackups::MarkRunning(const fs::path& save)
{
    // first, as a restore stuck in a folder that doesn't answer would hold up SaveKey too
    if (IsRestoring(save))
        return false;
    std::string key = SaveKey(save);
    std::lock_guard guard(Lock);
    if (Restoring == key)
        return false;
    Running = key;
    return true;
}

void SaveBackups::MarkStopped()
{
    std::lock_guard guard(Lock);
    Running.clear();
}

std::optional<std::vector<SaveBackup>> SaveBackups::List(const fs::path& save) const
{
    std::vector<SaveBackup> backups;
    if (!ListFolder(FolderOf(save), PathToUtf8(save.filename()), backups))
    {
        fprintf(stderr, "save backup: can't list %s\n", PathToUtf8(FolderOf(save)).c_str());
        return std::nullopt;
    }
    for (SaveBackup& backup : backups)
        backup.Save = save;
    return backups;
}

BackupResult SaveBackups::BackUp(const fs::path& save, int keep)
{
    std::string holder;
    return BackUp(save, keep, "", holder, false);
}

BackupResult SaveBackups::BackUp(const fs::path& save, int keep, const std::string& kept, std::string& holder, bool mayShorten)
{
    auto fail = [&](const char* why)
    {
        fprintf(stderr, "save backup: %s isn't backed up: %s\n", PathToUtf8(save).c_str(), why);
        return BackupResult::Failed;
    };
    std::vector<char> data, newest;
    ReadResult read = ReadWhole(save, data);
    if (read == ReadResult::Nothing)
        return BackupResult::NothingToBackUp;
    if (read == ReadResult::Unusable)
        return fail("it can't be read whole");

    fs::path folder = FolderOf(save);
    std::string saveName = PathToUtf8(save.filename());
    std::vector<SaveBackup> backups;
    if (!ListFolder(folder, saveName, backups))
        return fail("the save-backups folder can't be listed");
    if (!backups.empty() && HasContent(folder, backups[0], data, newest))
    {
        Prune(folder, backups, keep, {kept});
        holder = backups[0].Name;
        return BackupResult::Unchanged;
    }

    const BackupTime now = FreeTime(backups, Now());
    std::string name = mayShorten ? BackupNameOf(saveName, now) : BackupName(saveName, now);
    if (!WriteFileAtomically(FileOf(folder, name), data.data(), data.size()))
        return fail("the backup can't be written");
    backups.insert(backups.begin(), {name, now, now, data.size(), {}});
    Prune(folder, backups, keep, {kept});
    holder = name;
    printf("save backup: %s (%zu bytes)\n", name.c_str(), data.size());
    return BackupResult::Created;
}

RestoreResult SaveBackups::Restore(const fs::path& save, const std::string& name, int keep)
{
    {
        std::lock_guard guard(Lock);
        if (!RestoringText.empty())
            return RestoreResult::Failed;
        RestoringText = PathText(save);
    }
    // however this ends, or the game and every restore would be refused from then on
    struct Ending
    {
        SaveBackups& Backups;
        ~Ending()
        {
            std::lock_guard guard(Backups.Lock);
            Backups.Restoring.clear();
            Backups.RestoringText.clear();
        }
    } ending {*this};
    try
    {
        std::string key = SaveKey(save);
        {
            std::lock_guard guard(Lock);
            if (Running == key)
                return RestoreResult::GameRunning;
            Restoring = key;
        }
        return RestoreNow(save, name, keep);
    }
    catch (const std::exception& e)
    {
        fprintf(stderr, "save backup: %s isn't restored: %s\n", name.c_str(), e.what());
        return RestoreResult::Failed;
    }
}

RestoreResult SaveBackups::RestoreNow(const fs::path& save, const std::string& name, int keep)
{
    // read before the new backup is made, so a prune can't take it first
    std::vector<char> data;
    if (!TimeOfBackup(PathToUtf8(save.filename()), name) || ReadWhole(FileOf(FolderOf(save), name), data) != ReadResult::Usable)
    {
        fprintf(stderr, "save backup: %s isn't restored: it can't be read whole\n", name.c_str());
        return RestoreResult::Failed;
    }
    if (!BackUpOnDisk(save, keep, name))
        return RestoreResult::BackupFailed;

    // a link to a save elsewhere stays one
    std::error_code error;
    fs::path target = WriteTarget(save, error);
    if (error || !WriteFileAtomically(target, data.data(), data.size(), ".tmp", true))
    {
        fprintf(stderr, "save backup: %s can't be written, so it's as it was\n", PathToUtf8(save).c_str());
        return RestoreResult::Failed;
    }
    printf("save backup: %s restored (%zu bytes)\n", name.c_str(), data.size());
    fflush(stdout);
    return RestoreResult::Restored;
}

bool SaveBackups::BackUpOnDisk(const fs::path& save, int keep)
{
    return BackUpOnDisk(save, keep, "");
}

bool SaveBackups::BackUpOnDisk(const fs::path& save, int keep, const std::string& kept)
{
    std::string holder;
    BackupResult backup = BackUp(save, keep, kept, holder, true);
    if (backup == BackupResult::Failed)
        return false;
    // the backup, its place in the folder and the folder itself on the disk first, or a power cut could take both saves
    fs::path folder = FolderOf(save), parent = save.has_parent_path() ? save.parent_path() : fs::path(".");
    auto isOnDisk = [&](const fs::path& path)
    {
        FlushResult flushed = FlushToDisk(path);
        // an older backup may be read-only, which Windows doesn't flush
        return flushed == FlushResult::Done || (flushed == FlushResult::NotOpened && backup == BackupResult::Unchanged);
    };
    if (!holder.empty() && !(isOnDisk(FileOf(folder, holder)) && isOnDisk(folder) && isOnDisk(parent)))
    {
        fprintf(stderr, "save backup: %s can't be put on the disk, so the save stays as it is\n", holder.c_str());
        return false;
    }
    return true;
}

bool SaveBackups::Adopt(const fs::path& backup, const fs::path& save, int keep)
{
    const std::optional<BackupTime> time = ParseBackupTime(PathToUtf8(backup.filename()));
    const std::optional<std::string> data = SaveFiles::Read(backup);
    return time && data && Add(save, *data, keep, *time);
}

bool SaveBackups::Add(const fs::path& save, const std::string& text, int keep, const BackupTime& time)
{
    const fs::path folder = FolderOf(save);
    const std::string saveName = PathToUtf8(save.filename());
    const std::vector<char> data(text.begin(), text.end());
    std::vector<char> other;
    std::vector<SaveBackup> backups;
    if (data.empty())
        return true;
    if (!ListFolder(folder, saveName, backups))
        return false;
    if (!backups.empty() && HasContent(folder, backups[0], data, other))
        return SaveFiles::IsOnDisk(FileOf(folder, backups[0].Name));
    const BackupTime now = FreeTime(backups, time);
    const std::string name = BackupNameOf(saveName, now);
    if (!WriteFileAtomically(FileOf(folder, name), data.data(), data.size(), ".tmp", true))
        return false;
    // the same content once more would push out another backup
    std::erase_if(backups, [&](const SaveBackup& old) { return HasContent(folder, old, data, other) && SaveFiles::Remove(FileOf(folder, old.Name)); });
    backups.insert(backups.begin(), {name, now, now, data.size(), {}});
    Prune(folder, backups, keep, {});
    printf("save backup: %s (%zu bytes)\n", name.c_str(), data.size());
    return true;
}

void SaveBackups::Run(std::function<void()> job)
{
    std::erase_if(Jobs, [](const std::future<void>& done) { return done.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    Jobs.push_back(std::async(std::launch::async, std::move(job)));
}

bool SaveBackups::Close(std::chrono::milliseconds limit)
{
    auto until = std::chrono::steady_clock::now() + limit;
    return std::all_of(Jobs.begin(), Jobs.end(), [&](const std::future<void>& job) { return job.wait_until(until) == std::future_status::ready; });
}

}
