// The library schema is in docs/code-notes.md.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;

namespace Frontend
{

struct LibraryEntry;
struct RaGameRow;
struct SaveRecord;

// a file's row in play_history
struct PlayRow
{
    int64_t LastPlayed = 0; // ms since 1970, 0 when never
    int64_t PlayTime = 0;   // ms in all
};

// The save records in a file of their own, for a library.db that can't be used; reading false: there's none, or it's damaged.
bool ReadSaveRecords(const std::filesystem::path& file, std::map<std::string, SaveRecord>& out);
bool WriteSaveRecords(const std::filesystem::path& file, const std::map<std::string, SaveRecord>& records);

class LibraryDb
{
public:
    ~LibraryDb() { Close(); }

    // opens (or makes) [file] and brings its schema up to date; false when it can't, and the library then lives in memory for the run
    bool Open(const std::filesystem::path& file);
    void Close();
    bool IsOpen() const { return Db != nullptr; }
    int SchemaVersion() const { return Version; }

    // every row of roms (icons included)
    bool LoadRoms(std::vector<LibraryEntry>& out);
    // play_history, by lowercased path
    bool LoadPlays(std::map<std::string, PlayRow>& out);
    // Stores [entry] by Id or path, else a new row; false if closed or the write failed.
    bool StoreRom(LibraryEntry& entry);
    // all of them or none
    bool DeleteRoms(const std::vector<int64_t>& ids);
    bool SetPlayed(const std::string& path, int64_t when);
    // [ms] on top of the play time in the row; false at once, with nothing added, while another process has the file locked
    bool AddPlayTime(const std::string& path, int64_t ms);
    // rom_config: each game's fields (key, value), by its lowercased game key (Library::ConfigKey)
    bool LoadConfigs(std::map<std::string, std::map<std::string, std::string>>& out);
    // [game]'s rows for [keys] replaced by [fields] (the ones not in [keys] stay), in one transaction
    bool StoreConfig(const std::string& game, const std::map<std::string, std::string>& fields, const std::vector<std::string>& keys);
    // [from]'s fields put under [to] too, where it has none of its own, and removed from [from] unless [keepFrom]; true too when closed
    bool MoveConfig(const std::string& from, const std::string& to, bool keepFrom);

    // ra_hash_library: hash (lowercase) to game id; replaced for one console id at a time, all or nothing
    bool LoadHashLibrary(std::map<std::string, int64_t>& out);
    bool StoreHashLibrary(int consoleId, const std::vector<std::pair<std::string, int64_t>>& hashes);
    // ra_game_metadata
    bool LoadGames(std::map<int64_t, RaGameRow>& out);
    bool StoreGame(const RaGameRow& row);
    // fetch_status 2 on the rows fetched at or before [cutoff] (ms since 1970), so the next sync fetches them again; how many
    int MarkGamesForRefetch(int64_t cutoff);
    // roms' hashes, by row id, with the file's size and time they're for (only the rows that have them)
    struct RomHashRow { int64_t Id; uint64_t FileSize; int64_t FileTime; std::string Crc32, Md5, Sha1; };
    bool LoadRomHashes(std::vector<RomHashRow>& out);
    // stored only if the row still has that size and time (a rescan that read the file again in the meantime cleared them)
    bool StoreRomHashes(const RomHashRow& row);
    // libretro_art: "name|kind" to when it was found missing
    bool LoadLibretroMissing(std::map<std::string, int64_t>& out);
    bool StoreLibretroMissing(const std::string& name, const std::string& kind, int64_t when);
    // the marks made at or before [cutoff] forgotten (Refresh metadata); how many
    int ForgetLibretroMissing(int64_t cutoff);
    // game_saves, by the ROM's path as it is; the first store makes the table, without a schema version, so other profiles stay as they were
    bool LoadSaveRecords(std::map<std::string, SaveRecord>& out);
    bool StoreSaveRecord(const std::string& path, const SaveRecord& record);
    bool DeleteSaveRecords(const std::vector<std::string>& paths);
    // a table that can't be read is renamed, so the next store starts a new one
    bool SetSaveRecordsAside();
    // sync_state
    std::string GetState(const std::string& key);
    bool SetState(const std::string& key, const std::string& value);

private:
    bool Exec(const char* sql);
    bool Migrate();

    std::mutex Lock;
    sqlite3* Db = nullptr;
    int Version = 0;
};

}
