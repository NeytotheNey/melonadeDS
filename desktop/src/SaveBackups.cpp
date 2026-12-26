#include "SaveBackups.h"

#include <unistd.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdio>
#include <exception>
#include <fstream>
#include <string_view>
#include <thread>

#include "FileUtil.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// larger than any cart's save memory
constexpr uint64_t MAX_SAVE_BYTES = 64 * 1024 * 1024;

// how long a leftover of a save's write lies there first, for a process that can't be seen from here (in a container)
constexpr std::chrono::minutes LEFTOVER_AGE(10);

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
        std::optional<BackupTime> time = ParseBackupTime(saveName, name);
        std::error_code fileError;
        if (!time || !it->is_regular_file(fileError))
            continue;
        uint64_t size = it->file_size(fileError);
        out.push_back({name, *time, fileError ? 0 : size});
    }
    std::sort(out.begin(), out.end(), [](const SaveBackup& a, const SaveBackup& b) { return a.Time > b.Time; });
    return !error;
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

// The process that made [name] when it's the new file of a write of [saveName] (SaveFile.cpp: "<save>.<process id>.tmp"), else nothing
std::optional<int> WriterOf(const std::string& saveName, const std::string& name)
{
    constexpr std::string_view END = ".tmp";
    std::string prefix = saveName + ".";
    if (name.size() <= prefix.size() + END.size() || !name.starts_with(prefix) || !name.ends_with(END))
        return std::nullopt;
    std::string id = name.substr(prefix.size(), name.size() - prefix.size() - END.size());
    int number = 0;
    std::from_chars_result result = std::from_chars(id.data(), id.data() + id.size(), number);
    // (only as std::to_string writes it)
    if (result.ec != std::errc() || number <= 0 || std::to_string(number) != id)
        return std::nullopt;
    return number;
}

// The backup [name] was to become when it's the new file of a backup's write ("<backup>.tmp"), else nothing
std::optional<std::string> BackupOf(const std::string& saveName, const std::string& name)
{
    constexpr std::string_view END = ".tmp";
    std::string backup = name.ends_with(END) ? name.substr(0, name.size() - END.size()) : "";
    return ParseBackupTime(saveName, backup) ? std::optional(backup) : std::nullopt;
}

// Whether nobody can still be writing [file]
bool IsLeftover(const fs::directory_entry& file)
{
    std::error_code error;
    if (file.symlink_status(error).type() != fs::file_type::regular)
        return false;
    fs::file_time_type written = file.last_write_time(error);
    return !error && fs::file_time_type::clock::now() - written >= LEFTOVER_AGE;
}

// Whether a save can have [size] bytes: a save chip's, a power of two, with a GBA cartridge's 16 bytes of clock data or without.
bool IsWholeSize(size_t size)
{
    return std::has_single_bit(size) || (size > 16 && std::has_single_bit(size - 16));
}

// Deletes [leftover] when it holds nothing that [save] doesn't have, makes it the backup [backup] (without one, a backup of its time) when it's
// whole, and leaves it when that can't be told.
void SettleLeftover(const fs::path& save, const fs::path& leftover, fs::path backup = {})
{
    std::string name = PathToUtf8(leftover.filename());
    std::vector<char> data, current;
    if (ReadWhole(leftover, data) == ReadResult::Unusable || ReadWhole(save, current) == ReadResult::Unusable)
        return;
    bool isCut = data.size() < current.size() && !IsWholeSize(data.size());
    std::error_code error;
    if (data.empty() || data == current || isCut)
    {
        if (fs::remove(leftover, error))
            printf("save: deleted %s, left by a write that was cut off\n", name.c_str());
        return;
    }
    if (data.size() != current.size() && !(current.empty() && IsWholeSize(data.size())))
        return;
    auto written = std::chrono::file_clock::to_sys(fs::last_write_time(leftover, error));
    if (error)
        return;
    BackupTime time = BackupTimeOf(std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(written)));
    if (backup.empty())
        backup = FolderOf(save) / PathFromUtf8(BackupName(PathToUtf8(save.filename()), time));
    MakeFolders(backup.parent_path(), error);
    // (a rename would replace a backup of the same second)
    if (error || !IsMissing(backup))
        return;
    fs::rename(leftover, backup, error);
    if (error)
        fprintf(stderr, "save: %s can't be made a backup: %s\n", name.c_str(), error.message().c_str());
    else
        printf("save: %s, a write that was cut off, is now the backup %s\n", name.c_str(), PathToUtf8(backup.filename()).c_str());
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

void SaveBackups::SettleLeftovers(const fs::path& save)
{
    SettleBackupLeftovers(save);
    std::error_code error;
    fs::path target = WriteTarget(save, error);
    fs::path folder = target.has_parent_path() ? target.parent_path() : fs::path(".");
    // (another computer's process ids mean nothing here)
    if (error || !IsOnLocalDisk(folder))
        return;
    std::string saveName = PathToUtf8(target.filename());
    std::vector<fs::path> leftovers;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        std::optional<int> writer = WriterOf(saveName, PathToUtf8(it->path().filename()));
        // (this process's own id is an earlier one's)
        if (writer && (*writer == getpid() || !IsProcessRunning(*writer)) && IsLeftover(*it))
            leftovers.push_back(it->path());
    }
    for (const fs::path& leftover : leftovers)
        SettleLeftover(save, leftover);
}

void SaveBackups::SettleBackupLeftovers(const fs::path& save)
{
    fs::path folder = FolderOf(save);
    if (!IsOnLocalDisk(folder))
        return;
    std::string saveName = PathToUtf8(save.filename());
    std::vector<std::string> backups;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        std::optional<std::string> backup = BackupOf(saveName, PathToUtf8(it->path().filename()));
        if (backup && IsLeftover(*it))
            backups.push_back(*backup);
    }
    for (const std::string& backup : backups)
        SettleLeftover(save, folder / PathFromUtf8(backup + ".tmp"), folder / PathFromUtf8(backup));
}

std::optional<std::vector<SaveBackup>> SaveBackups::List(const fs::path& save) const
{
    std::vector<SaveBackup> backups;
    if (!ListFolder(FolderOf(save), PathToUtf8(save.filename()), backups))
    {
        fprintf(stderr, "save backup: can't list %s\n", PathToUtf8(FolderOf(save)).c_str());
        return std::nullopt;
    }
    return backups;
}

BackupResult SaveBackups::BackUp(const fs::path& save, int keep)
{
    std::string holder;
    return BackUp(save, keep, "", holder);
}

BackupResult SaveBackups::BackUp(const fs::path& save, int keep, const std::string& kept, std::string& holder)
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
    std::string name = BackupName(saveName, now);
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
    if (!ParseBackupTime(PathToUtf8(save.filename()), name) || ReadWhole(FolderOf(save) / PathFromUtf8(name), data) != ReadResult::Usable)
    {
        fprintf(stderr, "save backup: %s isn't restored: it can't be read whole\n", name.c_str());
        return RestoreResult::Failed;
    }
    std::string holder;
    BackupResult backup = BackUp(save, keep, name, holder);
    if (backup == BackupResult::Skipped)
    {
        // a backup made this second may not hold the current save, so it's tried again in the next one
        std::this_thread::sleep_for(std::chrono::seconds(1));
        backup = BackUp(save, keep, name, holder);
    }
    if (backup == BackupResult::Failed || backup == BackupResult::Skipped)
        return RestoreResult::BackupFailed;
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
        fprintf(stderr, "save backup: %s can't be put on the disk, so nothing is restored\n", holder.c_str());
        return RestoreResult::BackupFailed;
    }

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
