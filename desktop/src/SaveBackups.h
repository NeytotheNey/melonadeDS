// Backups of a game's .sav in the save-backups folder next to it, as the app's SaveBackupManager.kt (the rules are in SaveBackupNames.h).
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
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
    Failed,
};

class SaveBackups
{
public:
    // Before the game reads or makes its [save]; waits for a restore of that save to finish.
    void MarkRunning(const std::filesystem::path& save);
    // once the game's last write to it is done
    void MarkStopped();

    // The calls below do file work. Backs up [save], which nothing may write meanwhile; a failure is logged.
    BackupResult BackUp(const std::filesystem::path& save) { return BackUp(save, ""); }
    // newest first; nothing when they can't be read
    std::optional<std::vector<SaveBackup>> List(const std::filesystem::path& save) const;
    // Backs up the current save, then puts the backup [name] in its place in one step; refused while a game uses [save].
    RestoreResult Restore(const std::filesystem::path& save, const std::string& name);

    // Any file work on a thread of its own (UI thread)
    void Run(std::function<void()> job);
    // False when a job is still stuck in a file system call after [limit]: it may still use this object.
    bool Close(std::chrono::milliseconds limit = std::chrono::seconds(2));

    // backups kept per game, for the next one made; any thread
    std::atomic<int> Keep = SAVE_BACKUPS_KEPT;
    // the clock, for the tests
    std::function<BackupTime()> Now = LocalBackupTime;

private:
    // never deletes the backup [kept]
    BackupResult BackUp(const std::filesystem::path& save, const std::string& kept);
    RestoreResult RestoreNow(const std::filesystem::path& save, const std::string& name);

    std::mutex Lock;
    std::condition_variable Restored;
    // the saves the running game uses and a restore writes, as SaveKey gives them (under Lock)
    std::string Running, Restoring;
    // UI thread
    std::vector<std::future<void>> Jobs;
};

}
