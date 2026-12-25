// Save backup rules, the app's SaveBackupNames.kt, so both apps share a save folder: Game.sav becomes save-backups/Game.sav.20261119-114707.bak.
#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Frontend
{

constexpr const char* SAVE_BACKUP_FOLDER = "save-backups";
// the "Backups to keep per game" setting's default
constexpr int SAVE_BACKUPS_KEPT = 10;
// Never fewer: with 1, a start right after a restore would prune both the restored backup and the one made before the restore.
constexpr int MIN_SAVE_BACKUPS_KEPT = 3;

// a local time, as in a backup's name
struct BackupTime
{
    int Year = 0, Month = 0, Day = 0, Hour = 0, Minute = 0, Second = 0;
    auto operator<=>(const BackupTime&) const = default;
};
BackupTime LocalBackupTime();
// the same for [when], in seconds since 1970
BackupTime LocalBackupTime(int64_t when);
// The time for a new backup beside one of [newest]: [wanted], or right after the newest when the clock went back, so the new one is never the oldest.
BackupTime LaterBackupTime(const BackupTime& wanted, const BackupTime& newest);
// When a backup was made, for the list: as its name says, or as its file says when the name is of a later time.
BackupTime ShownBackupTime(const BackupTime& named, const BackupTime& written);
// "Nov 19, 2026, 11:47:07 AM"
std::string BackupTimeText(const BackupTime& time);
// "512 KB", rounded up, so a small save doesn't show as 0 KB
std::string BackupSizeText(uint64_t bytes);

std::string BackupName(const std::string& saveName, const BackupTime& time);
// when the backup was made; nothing if [fileName] isn't one of [saveName]'s backups
std::optional<BackupTime> ParseBackupTime(const std::string& saveName, const std::string& fileName);

// the same for a name whose save isn't known
std::optional<BackupTime> ParseBackupTime(const std::string& fileName);
// [text] (UTF-8) up to [maxBytes], not in the middle of a character
std::string CutText(const std::string& text, size_t maxBytes);
// What stands for [saveName] where that's too long for a file name: its start and a hash of all of it, so no two are the same.
std::string ShortSaveName(const std::string& saveName);

// The backups to delete so only the newest [keep] stay; the [kept] ones are never deleted.
std::vector<std::string> BackupsToPrune(const std::vector<std::string>& newestFirst, int keep, const std::vector<std::string>& kept);

}
