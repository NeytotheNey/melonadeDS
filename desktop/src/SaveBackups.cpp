#include "SaveBackups.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <fstream>
#include <thread>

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

#ifdef _WIN32
size_t AbsoluteLength(const fs::path& path)
{
    std::error_code error;
    const fs::path whole = AbsolutePath(path, error);
    return (error ? path : whole).native().size();
}
#endif

// when [name], a backup of [save], was made; its name can be the short one
std::optional<BackupTime> TimeOfBackup(const std::string& saveName, const std::string& name)
{
    std::optional<BackupTime> time = ParseBackupTime(saveName, name);
    return time ? time : ParseBackupTime(ShortSaveName(saveName), name);
}

// The file name of [save]'s backup, with ShortSaveName where the whole name is too long for one (or for Windows, the path).
std::string BackupNameOf(const fs::path& save, const BackupTime& time)
{
    const std::string saveName = PathToUtf8(save.filename()), name = BackupName(saveName, time);
    // with ".tmp" while it's written
#ifdef _WIN32
    constexpr size_t MAX_PATH_LENGTH = 259;
    const bool isTooLong = AbsoluteLength(FolderOf(save) / PathFromUtf8(name)) + 4 > MAX_PATH_LENGTH;
#else
    constexpr size_t MAX_NAME_BYTES = 255;
    const bool isTooLong = name.size() + 4 > MAX_NAME_BYTES;
#endif
    return isTooLong ? BackupName(ShortSaveName(saveName), time) : name;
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
        std::error_code fileError;
        if (!time || !it->is_regular_file(fileError))
            continue;
        uint64_t size = it->file_size(fileError);
        out.push_back({name, *time, fileError ? 0 : size});
    }
    std::sort(out.begin(), out.end(), [](const SaveBackup& a, const SaveBackup& b) { return a.Time > b.Time; });
    return !error;
}

// [other] is only there to be used again
bool HasContent(const fs::path& folder, const SaveBackup& backup, const std::vector<char>& data, std::vector<char>& other)
{
    return backup.Size == data.size() && ReadWhole(folder / PathFromUtf8(backup.Name), other) == ReadResult::Usable && other == data;
}

void Prune(const fs::path& folder, const std::vector<SaveBackup>& newestFirst, int keep, const std::vector<std::string>& kept)
{
    std::vector<std::string> names;
    for (const SaveBackup& backup : newestFirst)
        names.push_back(backup.Name);
    for (const std::string& name : BackupsToPrune(names, keep, kept))
    {
        std::error_code error;
        if (!fs::remove(folder / PathFromUtf8(name), error))
            fprintf(stderr, "save backup: can't delete the old %s\n", name.c_str());
    }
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
    if (!backups.empty() && backups[0].Size == data.size()
        && ReadWhole(folder / PathFromUtf8(backups[0].Name), newest) == ReadResult::Usable && newest == data)
    {
        Prune(folder, backups, keep, {kept});
        holder = backups[0].Name;
        return BackupResult::Unchanged;
    }

    BackupTime now = Now();
    std::string name = mayShorten ? BackupNameOf(save, now) : BackupName(saveName, now);
    fs::path file = folder / PathFromUtf8(name);
    std::error_code error;
    if (fs::exists(file, error))
        return BackupResult::Skipped;
    if (!WriteFileAtomically(file, data.data(), data.size()))
        return fail("the backup can't be written");
    auto older = std::find_if(backups.begin(), backups.end(), [&](const SaveBackup& backup) { return backup.Time < now; });
    backups.insert(older, {name, now, data.size()});
    // the new one is kept even if the clock went back
    Prune(folder, backups, keep, {kept, name});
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
    if (!TimeOfBackup(PathToUtf8(save.filename()), name) || ReadWhole(FolderOf(save) / PathFromUtf8(name), data) != ReadResult::Usable)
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
    if (backup == BackupResult::Skipped)
    {
        // a backup made this second may not hold the current save, so it's tried again in the next one
        std::this_thread::sleep_for(std::chrono::seconds(1));
        backup = BackUp(save, keep, kept, holder, true);
    }
    if (backup == BackupResult::Failed || backup == BackupResult::Skipped)
        return false;
    // the backup, its place in the folder and the folder itself on the disk first, or a power cut could take both saves
    fs::path folder = FolderOf(save), parent = save.has_parent_path() ? save.parent_path() : fs::path(".");
    auto isOnDisk = [&](const fs::path& path)
    {
        FlushResult flushed = FlushToDisk(path);
        // an older backup may be read-only, which Windows doesn't flush
        return flushed == FlushResult::Done || (flushed == FlushResult::NotOpened && backup == BackupResult::Unchanged);
    };
    if (!holder.empty() && !(isOnDisk(folder / PathFromUtf8(holder)) && isOnDisk(folder) && isOnDisk(parent)))
    {
        fprintf(stderr, "save backup: %s can't be put on the disk, so the save stays as it is\n", holder.c_str());
        return false;
    }
    return true;
}

BackupTime SaveBackups::FreeTime(const fs::path& save)
{
    const BackupTime now = Now();
    if (IsMissing(FolderOf(save) / PathFromUtf8(BackupNameOf(save, now))))
        return now;
    std::this_thread::sleep_for(std::chrono::seconds(1));
    return Now();
}

bool SaveBackups::Adopt(const fs::path& backup, const fs::path& save, int keep)
{
    const fs::path folder = FolderOf(save);
    std::vector<char> data, other;
    std::vector<SaveBackup> backups;
    const std::optional<BackupTime> time = ParseBackupTime(PathToUtf8(backup.filename()));
    const ReadResult read = time ? ReadWhole(backup, data) : ReadResult::Nothing;
    if (read != ReadResult::Usable)
        return read == ReadResult::Nothing;
    if (!ListFolder(folder, PathToUtf8(save.filename()), backups))
        return false;
    if (std::any_of(backups.begin(), backups.end(), [&](const SaveBackup& there) { return HasContent(folder, there, data, other); }))
        return true;
    fs::path file = folder / PathFromUtf8(BackupNameOf(save, *time));
    if (!IsMissing(file))
        file = folder / PathFromUtf8(BackupNameOf(save, FreeTime(save)));
    if (!IsMissing(file) || !WriteFileAtomically(file, data.data(), data.size(), ".tmp", true))
        return false;
    backups.clear();
    if (ListFolder(folder, PathToUtf8(save.filename()), backups))
        Prune(folder, backups, keep, {PathToUtf8(file.filename())});
    printf("save backup: %s (%zu bytes)\n", PathToUtf8(file.filename()).c_str(), data.size());
    return true;
}

bool SaveBackups::Add(const fs::path& save, const std::string& text, int keep)
{
    const fs::path folder = FolderOf(save);
    const std::vector<char> data(text.begin(), text.end());
    std::vector<char> other;
    std::vector<SaveBackup> backups;
    if (data.empty())
        return true;
    if (!ListFolder(folder, PathToUtf8(save.filename()), backups))
        return false;
    if (!backups.empty() && HasContent(folder, backups[0], data, other))
        return SaveFiles::IsOnDisk(folder / PathFromUtf8(backups[0].Name));
    const BackupTime now = FreeTime(save);
    const std::string name = BackupNameOf(save, now);
    if (!IsMissing(folder / PathFromUtf8(name)) || !WriteFileAtomically(folder / PathFromUtf8(name), data.data(), data.size(), ".tmp", true))
        return false;
    // the same content once more would push out another backup
    std::erase_if(backups, [&](const SaveBackup& old)
    {
        std::error_code error;
        return HasContent(folder, old, data, other) && fs::remove(folder / PathFromUtf8(old.Name), error);
    });
    auto older = std::find_if(backups.begin(), backups.end(), [&](const SaveBackup& backup) { return backup.Time < now; });
    backups.insert(older, {name, now, data.size()});
    Prune(folder, backups, keep, {name});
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
