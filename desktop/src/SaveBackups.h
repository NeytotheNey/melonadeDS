// Backups of a game's .sav in the save-backups folder next to it, as the app's SaveBackupManager.kt (the rules are in SaveBackupNames.h).
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "SaveBackupNames.h"

namespace Frontend
{

struct SaveBackup
{
    std::string Name;
    BackupTime Time;
    uint64_t Size = 0;
    // the save it's a backup of
    std::filesystem::path Save;
};

enum class BackupResult
{
    Created,
    // the save matches the newest backup
    Unchanged,
    // no save, or an empty one
    NothingToBackUp,
    // a backup with this second's name is already there
    Skipped,
    Failed,
};

enum class RestoreResult
{
    Restored,
    GameRunning,
    // the current save couldn't be backed up, so nothing was changed
    BackupFailed,
    // the game uses another save by now than the one the backup is of
    SaveMoved,
    Failed,
};

// Each backup and restore is given the "Backups to keep per game" setting as it is then.
class SaveBackups
{
public:
    // Before the game reads or makes its [save]; false while that save is being restored, and the game must not start then.
    bool MarkRunning(const std::filesystem::path& save);
    // the same question by the path's text alone, without file work
    bool IsRestoring(const std::filesystem::path& save);
    // once the game's last write to it is done
    void MarkStopped();

    // The calls below do file work. Backs up [save], which nothing may write meanwhile; a failure is logged.
    BackupResult BackUp(const std::filesystem::path& save, int keep);
    // the same, and true only when a backup with the save's content is on the disk itself, or there's nothing to back up
    bool BackUpOnDisk(const std::filesystem::path& save, int keep);
    // The backup file [backup] of another folder among [save]'s; true too when they have its content already.
    bool Adopt(const std::filesystem::path& backup, const std::filesystem::path& save, int keep);
    // [data] as the newest backup of [save], on the disk itself, and an older one of the same content goes; [save] stays as it is
    bool Add(const std::filesystem::path& save, const std::string& data, int keep);
    // newest first; nothing when they can't be read
    std::optional<std::vector<SaveBackup>> List(const std::filesystem::path& save) const;
    // Backs up the current save, then puts the backup [name] in its place in one step; refused while a game uses [save].
    RestoreResult Restore(const std::filesystem::path& save, const std::string& name, int keep);

    // Any file work on a thread of its own (UI thread)
    void Run(std::function<void()> job);
    // False when a job is still stuck in a file system call after [limit]: it may still use this object.
    bool Close(std::chrono::milliseconds limit = std::chrono::seconds(2));

    // the clock, for the tests
    std::function<BackupTime()> Now = LocalBackupTime;

private:
    // Never deletes the backup [kept]; [holder] is the backup that has the save now, with Created and Unchanged. [mayShorten]: see BackupNameOf
    BackupResult BackUp(const std::filesystem::path& save, int keep, const std::string& kept, std::string& holder, bool mayShorten);
    // BackUp once more in the next second when this one's name is taken, and its result on the disk itself; false when that fails
    bool BackUpOnDisk(const std::filesystem::path& save, int keep, const std::string& kept);
    // the time now, or a second later when this second's name is taken
    BackupTime FreeTime(const std::filesystem::path& save);
    RestoreResult RestoreNow(const std::filesystem::path& save, const std::string& name, int keep);

    std::mutex Lock;
    // the saves the running game uses and a restore writes, as SaveKey gives them, and the latter as PathText does (under Lock)
    std::string Running, Restoring, RestoringText;
    // UI thread
    std::vector<std::future<void>> Jobs;
};

}
