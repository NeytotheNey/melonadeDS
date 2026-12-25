#include "LibraryDb.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "FileUtil.h"
#include "Library.h"
#include "Metadata.h"
#include "SaveDecision.h"
#include "SaveLocations.h"
#include "Settings.h"
#include "sqlite/sqlite3.h"

namespace Frontend
{

namespace
{

constexpr int BUSY_TIMEOUT_MS = 2000;

// Schema migrations in order; each runs in a transaction and bumps user_version.
struct Migration { int Version; const char* Sql; };
const Migration kMigrations[] = {
    {1,
        "CREATE TABLE roms ("
        "  id INTEGER PRIMARY KEY,"
        "  path TEXT NOT NULL COLLATE NOCASE,"   // the file (UTF-8, absolute)
        "  entry TEXT NOT NULL DEFAULT '',"      // the ROM inside a zip or 7z, '' for a plain file
        "  file_size INTEGER NOT NULL,"          // what a rescan compares: the file's size
        "  file_time INTEGER NOT NULL,"          // and its last write time (FILETIME)
        "  state INTEGER NOT NULL,"              // 0 read, 1 not a DS ROM, 2 an online-only file not read yet, 3 the read failed
        "  rom_size INTEGER,"                    // the ROM's own size (an archive's entry uncompressed)
        "  game_code TEXT,"
        "  region TEXT,"
        "  header_title TEXT,"
        "  title TEXT,"                          // the banner's title, NULL when it has none
        "  title_language INTEGER,"              // the banner language asked for when it was read (0 Japanese, 1 English, ...)
        "  developer TEXT,"
        "  dsiware INTEGER NOT NULL DEFAULT 0,"
        "  ra_hash TEXT,"                        // rc_hash's Nintendo DS hash, as the app's RomProcessor
        "  crc32 TEXT, md5 TEXT, sha1 TEXT,"     // the whole ROM's hashes, for step C's metadata match; NULL until then
        "  icon BLOB,"                           // 32 x 32 RGBA, NULL without one
        "  scanned_at INTEGER NOT NULL,"         // when it was read (ms since 1970)
        "  UNIQUE (path, entry)"
        ");"
        "CREATE TABLE play_history ("
        "  path TEXT NOT NULL PRIMARY KEY COLLATE NOCASE,"
        "  last_played INTEGER NOT NULL"         // ms since 1970
        ");"},
    {2,
        "CREATE TABLE rom_config ("
        "  game TEXT NOT NULL COLLATE NOCASE,"   // the ROM's RetroAchievements hash, or its path when rc_hash refused it
        "  key TEXT NOT NULL,"                   // the app's RomConfigDto field: runtimeConsoleType, customName, gbaSlotConfig.type, ...
        "  value TEXT NOT NULL,"                 // its value as the app writes it (DS, DSi, RumblePak, ...)
        "  PRIMARY KEY (game, key)"
        ");"},
    {3,
        "CREATE TABLE ra_hash_library ("
        "  hash TEXT NOT NULL PRIMARY KEY COLLATE NOCASE," // rc_hash's MD5, 32 lowercase hex digits
        "  game_id INTEGER NOT NULL,"
        "  console_id INTEGER NOT NULL"               // 18 Nintendo DS, 78 Nintendo DSi
        ");"
        "CREATE TABLE ra_game_metadata ("
        "  game_id INTEGER PRIMARY KEY,"
        "  title TEXT, publisher TEXT, developer TEXT, genre TEXT,"
        "  released TEXT,"                            // YYYY-MM-DD, or with a time after it
        "  released_granularity TEXT,"                // day, month, year or NULL
        "  image_box_art TEXT, image_title TEXT, image_ingame TEXT, image_icon TEXT," // /Images/NNNNNN.png, NULL for none
        "  fetched_at INTEGER NOT NULL,"              // ms since 1970; 0 after an image failed for good
        "  fetch_status INTEGER NOT NULL"             // 0 ok, 1 not found, 2 failed (retried every sync)
        ");"
        "CREATE TABLE libretro_art ("
        "  name TEXT NOT NULL,"                       // the No-Intro name, as in the DAT
        "  kind TEXT NOT NULL,"                       // box or title
        "  missing_at INTEGER NOT NULL,"              // when the server said it has none (ms since 1970)
        "  PRIMARY KEY (name, kind)"
        ");"
        "CREATE TABLE sync_state ("
        "  key TEXT NOT NULL PRIMARY KEY,"            // hash_library_18, hash_library_78, libretro_dat, last_sync
        "  value TEXT NOT NULL"
        ");"},
    {4,
        // scanned_at when stored by a build that checks every read behind it; the rest may hold a short read's hash and are read again once
        "ALTER TABLE roms ADD COLUMN read_checked INTEGER NOT NULL DEFAULT 0;"},
    {5,
        "ALTER TABLE play_history ADD COLUMN play_time INTEGER NOT NULL DEFAULT 0;"}, // ms, unpaused
};

struct Statement
{
    Statement(sqlite3* db, const char* sql)
    {
        if (sqlite3_prepare_v2(db, sql, -1, &S, nullptr) != SQLITE_OK)
            fprintf(stderr, "library: %s: %s\n", sql, sqlite3_errmsg(db));
    }
    ~Statement() { sqlite3_finalize(S); }
    explicit operator bool() const { return S != nullptr; }
    void Text(int i, const std::string& v) { sqlite3_bind_text(S, i, v.c_str(), (int)v.size(), SQLITE_TRANSIENT); }
    void TextOrNull(int i, const std::string& v) { v.empty() ? (void)sqlite3_bind_null(S, i) : Text(i, v); }
    void Int(int i, int64_t v) { sqlite3_bind_int64(S, i, v); }
    std::string ColText(int i)
    {
        const unsigned char* t = sqlite3_column_text(S, i);
        return t ? std::string((const char*)t, sqlite3_column_bytes(S, i)) : std::string();
    }
    int64_t ColInt(int i) { return sqlite3_column_int64(S, i); }
    sqlite3_stmt* S = nullptr;
};

}

bool LibraryDb::Open(const std::filesystem::path& file)
{
    std::lock_guard guard(Lock);
    if (sqlite3_open_v2(PathToUtf8(file).c_str(), &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK)
    {
        fprintf(stderr, "library: can't open %s: %s\n", PathToUtf8(file).c_str(), Db ? sqlite3_errmsg(Db) : "out of memory");
        sqlite3_close(Db);
        Db = nullptr;
        return false;
    }
    sqlite3_busy_timeout(Db, BUSY_TIMEOUT_MS);
    Exec("PRAGMA journal_mode = WAL");
    Exec("PRAGMA synchronous = NORMAL");
    if (!Migrate())
    {
        sqlite3_close(Db);
        Db = nullptr;
        return false;
    }
    return true;
}

void LibraryDb::Close()
{
    std::lock_guard guard(Lock);
    if (Db)
        sqlite3_close(Db);
    Db = nullptr;
}

bool LibraryDb::Exec(const char* sql)
{
    char* error = nullptr;
    if (sqlite3_exec(Db, sql, nullptr, nullptr, &error) != SQLITE_OK)
    {
        fprintf(stderr, "library: %s\n", error ? error : sqlite3_errmsg(Db));
        sqlite3_free(error);
        return false;
    }
    return true;
}

bool LibraryDb::Migrate()
{
    {
        Statement version(Db, "PRAGMA user_version");
        Version = version && sqlite3_step(version.S) == SQLITE_ROW ? (int)version.ColInt(0) : 0;
    }
    int latest = kMigrations[sizeof(kMigrations) / sizeof(kMigrations[0]) - 1].Version;
    if (Version > latest)
    {
        // made by a newer build: its tables are a superset, so it's used as it is
        printf("library: library.db is at schema version %d, newer than this build's %d\n", Version, latest);
        return true;
    }
    for (const Migration& m : kMigrations)
    {
        if (m.Version <= Version)
            continue;
        char setVersion[64];
        snprintf(setVersion, sizeof(setVersion), "PRAGMA user_version = %d", m.Version);
        if (!Exec("BEGIN") || !Exec(m.Sql) || !Exec(setVersion) || !Exec("COMMIT"))
        {
            Exec("ROLLBACK");
            fprintf(stderr, "library: the update to schema version %d failed\n", m.Version);
            return false;
        }
        printf("library: schema version %d\n", m.Version);
        Version = m.Version;
    }
    return true;
}

bool LibraryDb::LoadHashLibrary(std::map<std::string, int64_t>& out)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement q(Db, "SELECT hash, game_id FROM ra_hash_library");
    if (!q)
        return false;
    while (sqlite3_step(q.S) == SQLITE_ROW)
    {
        std::string hash = q.ColText(0);
        for (char& c : hash)
            c = (char)tolower((unsigned char)c);
        out[hash] = q.ColInt(1);
    }
    return true;
}

bool LibraryDb::StoreHashLibrary(int consoleId, const std::vector<std::pair<std::string, int64_t>>& hashes)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    if (!Exec("BEGIN IMMEDIATE"))
        return false;
    bool ok;
    {
        Statement del(Db, "DELETE FROM ra_hash_library WHERE console_id = ?");
        del.Int(1, consoleId);
        ok = del && sqlite3_step(del.S) == SQLITE_DONE;
        // (a hash both consoles list keeps the last one's game)
        Statement ins(Db, "INSERT OR REPLACE INTO ra_hash_library (hash, game_id, console_id) VALUES (?, ?, ?)");
        ok = ok && (bool)ins;
        for (const auto& [hash, game] : hashes)
        {
            if (!ok)
                break;
            sqlite3_reset(ins.S);
            ins.Text(1, hash);
            ins.Int(2, game);
            ins.Int(3, consoleId);
            ok = sqlite3_step(ins.S) == SQLITE_DONE;
        }
    }
    if (ok && Exec("COMMIT"))
        return true;
    fprintf(stderr, "library: can't store the hash library: %s\n", sqlite3_errmsg(Db));
    Exec("ROLLBACK");
    return false;
}

bool LibraryDb::LoadGames(std::map<int64_t, RaGameRow>& out)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement q(Db, "SELECT game_id, title, publisher, developer, genre, released, released_granularity, image_box_art, image_title,"
        " image_ingame, image_icon, fetched_at, fetch_status FROM ra_game_metadata");
    if (!q)
        return false;
    while (sqlite3_step(q.S) == SQLITE_ROW)
    {
        RaGameRow r;
        r.GameId = q.ColInt(0);
        r.Title = q.ColText(1);
        r.Publisher = q.ColText(2);
        r.Developer = q.ColText(3);
        r.Genre = q.ColText(4);
        r.Released = q.ColText(5);
        r.ReleasedGranularity = q.ColText(6);
        r.ImageBoxArt = q.ColText(7);
        r.ImageTitle = q.ColText(8);
        r.ImageIngame = q.ColText(9);
        r.ImageIcon = q.ColText(10);
        r.FetchedAt = q.ColInt(11);
        r.FetchStatus = (int)q.ColInt(12);
        out[r.GameId] = std::move(r);
    }
    return true;
}

bool LibraryDb::StoreGame(const RaGameRow& r)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement up(Db, "INSERT OR REPLACE INTO ra_game_metadata (game_id, title, publisher, developer, genre, released, released_granularity,"
        " image_box_art, image_title, image_ingame, image_icon, fetched_at, fetch_status) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    up.Int(1, r.GameId);
    up.TextOrNull(2, r.Title);
    up.TextOrNull(3, r.Publisher);
    up.TextOrNull(4, r.Developer);
    up.TextOrNull(5, r.Genre);
    up.TextOrNull(6, r.Released);
    up.TextOrNull(7, r.ReleasedGranularity);
    up.TextOrNull(8, r.ImageBoxArt);
    up.TextOrNull(9, r.ImageTitle);
    up.TextOrNull(10, r.ImageIngame);
    up.TextOrNull(11, r.ImageIcon);
    up.Int(12, r.FetchedAt);
    up.Int(13, r.FetchStatus);
    bool ok = up && sqlite3_step(up.S) == SQLITE_DONE;
    if (!ok)
        fprintf(stderr, "library: can't store game %lld: %s\n", (long long)r.GameId, sqlite3_errmsg(Db));
    return ok;
}

int LibraryDb::MarkGamesForRefetch(int64_t cutoff)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return 0;
    Statement up(Db, "UPDATE ra_game_metadata SET fetch_status = 2 WHERE fetched_at <= ? AND fetch_status != 2");
    up.Int(1, cutoff);
    return up && sqlite3_step(up.S) == SQLITE_DONE ? sqlite3_changes(Db) : 0;
}

bool LibraryDb::LoadRomHashes(std::vector<RomHashRow>& out)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement q(Db, "SELECT id, file_size, file_time, crc32, md5, sha1 FROM roms WHERE crc32 IS NOT NULL");
    if (!q)
        return false;
    while (sqlite3_step(q.S) == SQLITE_ROW)
        out.push_back({q.ColInt(0), (uint64_t)q.ColInt(1), q.ColInt(2), q.ColText(3), q.ColText(4), q.ColText(5)});
    return true;
}

bool LibraryDb::StoreRomHashes(const RomHashRow& r)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement up(Db, "UPDATE roms SET crc32 = ?, md5 = ?, sha1 = ? WHERE id = ? AND file_size = ? AND file_time = ?");
    up.Text(1, r.Crc32);
    up.TextOrNull(2, r.Md5);
    up.TextOrNull(3, r.Sha1);
    up.Int(4, r.Id);
    up.Int(5, (int64_t)r.FileSize);
    up.Int(6, r.FileTime);
    return up && sqlite3_step(up.S) == SQLITE_DONE && sqlite3_changes(Db) == 1;
}

bool LibraryDb::LoadLibretroMissing(std::map<std::string, int64_t>& out)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement q(Db, "SELECT name, kind, missing_at FROM libretro_art");
    if (!q)
        return false;
    while (sqlite3_step(q.S) == SQLITE_ROW)
        out[q.ColText(0) + "|" + q.ColText(1)] = q.ColInt(2);
    return true;
}

bool LibraryDb::StoreLibretroMissing(const std::string& name, const std::string& kind, int64_t when)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement up(Db, "INSERT OR REPLACE INTO libretro_art (name, kind, missing_at) VALUES (?, ?, ?)");
    up.Text(1, name);
    up.Text(2, kind);
    up.Int(3, when);
    return up && sqlite3_step(up.S) == SQLITE_DONE;
}

int LibraryDb::ForgetLibretroMissing(int64_t cutoff)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return 0;
    Statement del(Db, "DELETE FROM libretro_art WHERE missing_at <= ?");
    del.Int(1, cutoff);
    return del && sqlite3_step(del.S) == SQLITE_DONE ? sqlite3_changes(Db) : 0;
}

namespace
{

KnownSave SaveFrom(const picojson::value& value)
{
    KnownSave save;
    if (!value.is<picojson::array>() || value.get<picojson::array>().size() != 4)
        return save;
    const picojson::array& fields = value.get<picojson::array>();
    save.Id = {fields[0].to_str(), fields[1].to_str()};
    save.Content = {strtoull(fields[2].to_str().c_str(), nullptr, 10), strtoull(fields[3].to_str().c_str(), nullptr, 10)};
    return save;
}

picojson::value ToJson(const SaveId& id, const SaveContent& content)
{
    return picojson::value(picojson::array {picojson::value(id.File), picojson::value(id.Place), picojson::value(std::to_string(content.Size)),
        picojson::value(std::to_string(content.Hash))});
}

std::vector<KnownSave> KnownFrom(const picojson::value& known)
{
    std::vector<KnownSave> saves;
    for (size_t i = 0; known.is<picojson::array>() && i < known.get<picojson::array>().size(); i++)
        saves.push_back(SaveFrom(known.get<picojson::array>()[i]));
    return saves;
}

picojson::value KnownToJson(const std::vector<KnownSave>& saves)
{
    picojson::array known;
    for (const KnownSave& save : saves)
        known.push_back(ToJson(save.Id, save.Content));
    return picojson::value(known);
}

}

bool ReadSaveRecords(const std::filesystem::path& file, std::map<std::string, SaveRecord>& out)
{
    const std::optional<std::string> text = SaveFiles::Read(file);
    picojson::value root;
    if (!text || !ParseJson(*text, root).empty() || !root.is<picojson::object>())
        return false;
    for (const auto& [path, value] : root.get<picojson::object>())
    {
        if (!value.is<picojson::object>())
            continue;
        auto get = [&, &item = value](const char* key) { return item.contains(key) ? item.get(key) : picojson::value(); };
        const KnownSave last = SaveFrom(get("used"));
        SaveRecord record;
        record.Used = last.Id;
        record.Left = last.Content;
        record.HadData = get("had_data").to_str() == "true";
        record.Known = KnownFrom(get("known"));
        record.Told = get("told").to_str();
        record.RomSize = strtoull(get("rom_size").to_str().c_str(), nullptr, 10);
        record.RomTime = strtoll(get("rom_time").to_str().c_str(), nullptr, 10);
        if (!record.Used.File.empty())
            out[path] = std::move(record);
    }
    return true;
}

bool WriteSaveRecords(const std::filesystem::path& file, const std::map<std::string, SaveRecord>& records)
{
    picojson::object root;
    for (const auto& [path, record] : records)
    {
        picojson::object item;
        item["used"] = ToJson(record.Used, record.Left);
        item["had_data"] = picojson::value(record.HadData);
        item["known"] = KnownToJson(record.Known);
        item["told"] = picojson::value(record.Told);
        item["rom_size"] = picojson::value(std::to_string(record.RomSize));
        item["rom_time"] = picojson::value(std::to_string(record.RomTime));
        root[path] = picojson::value(item);
    }
    const std::string text = picojson::value(root).serialize(true);
    return WriteFileAtomically(file, text.data(), text.size(), ".tmp", true);
}

bool LibraryDb::LoadSaveRecords(std::map<std::string, SaveRecord>& out)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    {
        Statement table(Db, "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'game_saves'");
        if (!table || sqlite3_step(table.S) != SQLITE_ROW)
            return (bool)table;
    }
    Statement q(Db, "SELECT path, used, had_data, known, told, rom_size, rom_time FROM game_saves");
    if (!q)
        return false;
    int step;
    while ((step = sqlite3_step(q.S)) == SQLITE_ROW)
    {
        SaveRecord record;
        picojson::value used, known;
        if (!ParseJson(q.ColText(1), used).empty() || !ParseJson(q.ColText(3), known).empty())
            continue;
        KnownSave last = SaveFrom(used);
        record.Used = last.Id;
        record.Left = last.Content;
        record.HadData = q.ColInt(2) != 0;
        record.Told = q.ColText(4);
        record.RomSize = (uint64_t)q.ColInt(5);
        record.RomTime = q.ColInt(6);
        record.Known = KnownFrom(known);
        if (!record.Used.File.empty())
            out[q.ColText(0)] = std::move(record);
    }
    return step == SQLITE_DONE;
}

bool LibraryDb::StoreSaveRecord(const std::string& path, const SaveRecord& record)
{
    std::lock_guard guard(Lock);
    if (!Db || !Exec("CREATE TABLE IF NOT EXISTS game_saves (path TEXT NOT NULL PRIMARY KEY, used TEXT NOT NULL, had_data INTEGER NOT NULL,"
            " known TEXT NOT NULL, told TEXT NOT NULL, rom_size INTEGER NOT NULL, rom_time INTEGER NOT NULL)"))
        return false;
    Statement up(Db, "INSERT OR REPLACE INTO game_saves (path, used, had_data, known, told, rom_size, rom_time) VALUES (?, ?, ?, ?, ?, ?, ?)");
    if (!up)
        return false;
    up.Text(1, path);
    up.Text(2, ToJson(record.Used, record.Left).serialize());
    up.Int(3, record.HadData);
    up.Text(4, KnownToJson(record.Known).serialize());
    up.Text(5, record.Told);
    up.Int(6, (int64_t)record.RomSize);
    up.Int(7, record.RomTime);
    return sqlite3_step(up.S) == SQLITE_DONE;
}

bool LibraryDb::SetSaveRecordsAside()
{
    std::lock_guard guard(Lock);
    return Db && Exec("DROP TABLE IF EXISTS game_saves_damaged") && Exec("ALTER TABLE game_saves RENAME TO game_saves_damaged");
}

bool LibraryDb::DeleteSaveRecords(const std::vector<std::string>& paths)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    bool ok = true;
    for (const std::string& path : paths)
    {
        Statement del(Db, "DELETE FROM game_saves WHERE path = ?");
        if (del)
            del.Text(1, path);
        ok = del && sqlite3_step(del.S) == SQLITE_DONE && ok;
    }
    return ok;
}

std::string LibraryDb::GetState(const std::string& key)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return "";
    Statement q(Db, "SELECT value FROM sync_state WHERE key = ?");
    q.Text(1, key);
    return q && sqlite3_step(q.S) == SQLITE_ROW ? q.ColText(0) : std::string();
}

bool LibraryDb::SetState(const std::string& key, const std::string& value)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement up(Db, "INSERT OR REPLACE INTO sync_state (key, value) VALUES (?, ?)");
    up.Text(1, key);
    up.Text(2, value);
    return up && sqlite3_step(up.S) == SQLITE_DONE;
}

bool LibraryDb::LoadRoms(std::vector<LibraryEntry>& out)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement q(Db, "SELECT id, path, entry, file_size, file_time, state, rom_size, game_code, region, header_title, title, title_language,"
        " developer, dsiware, ra_hash, icon, scanned_at, read_checked FROM roms");
    if (!q)
        return false;
    while (sqlite3_step(q.S) == SQLITE_ROW)
    {
        LibraryEntry e;
        e.Id = q.ColInt(0);
        e.Path = q.ColText(1);
        e.Entry = q.ColText(2);
        e.FileSize = (uint64_t)q.ColInt(3);
        e.FileTime = q.ColInt(4);
        e.State = (int)q.ColInt(5);
        e.RomSize = (uint64_t)q.ColInt(6);
        e.GameCode = q.ColText(7);
        e.Region = q.ColText(8);
        e.HeaderTitle = q.ColText(9);
        e.Title = q.ColText(10);
        e.TitleLanguage = sqlite3_column_type(q.S, 11) == SQLITE_NULL ? -1 : (int)q.ColInt(11);
        e.Developer = q.ColText(12);
        e.DsiWare = q.ColInt(13) != 0;
        e.RaHash = q.ColText(14);
        if (sqlite3_column_bytes(q.S, 15) == 32 * 32 * 4)
        {
            const uint8_t* blob = (const uint8_t*)sqlite3_column_blob(q.S, 15);
            e.Icon = std::make_shared<std::vector<uint8_t>>(blob, blob + 32 * 32 * 4);
        }
        e.ScannedAt = q.ColInt(16);
        e.ReadChecked = q.ColInt(17) == e.ScannedAt;
        out.push_back(std::move(e));
    }
    return true;
}

bool LibraryDb::LoadPlays(std::map<std::string, PlayRow>& out)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement q(Db, "SELECT path, last_played, play_time FROM play_history");
    if (!q)
        return false;
    while (sqlite3_step(q.S) == SQLITE_ROW)
    {
        std::string path = q.ColText(0);
        for (char& c : path)
            c = (char)tolower((unsigned char)c);
        out[path] = {q.ColInt(1), q.ColInt(2)};
    }
    return true;
}

bool LibraryDb::StoreRom(LibraryEntry& e)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    if (!Exec("BEGIN IMMEDIATE"))
        return false;
    // the row to update: its own, or the one with its path
    int64_t id = e.Id > 0 ? e.Id : 0;
    if (!id)
    {
        Statement find(Db, "SELECT id FROM roms WHERE path = ?");
        find.Text(1, e.Path);
        if (find && sqlite3_step(find.S) == SQLITE_ROW)
            id = find.ColInt(0);
    }
    bool ok;
    {
        // an update keeps the row's id, and the whole ROM's hashes while the file is the same; the columns are the insert's, with the id last
        Statement ins(Db, id
            ? "UPDATE roms SET path = ?, entry = ?, file_size = ?, file_time = ?, state = ?, rom_size = ?, game_code = ?, region = ?,"
              " header_title = ?, title = ?, title_language = ?, developer = ?, dsiware = ?, ra_hash = ?, icon = ?, scanned_at = ?,"
              " crc32 = CASE WHEN file_size = ?3 AND file_time = ?4 THEN crc32 END,"
              " md5 = CASE WHEN file_size = ?3 AND file_time = ?4 THEN md5 END,"
              " sha1 = CASE WHEN file_size = ?3 AND file_time = ?4 THEN sha1 END, read_checked = ?16 WHERE id = ?17"
            : "INSERT INTO roms (path, entry, file_size, file_time, state, rom_size, game_code, region, header_title, title,"
              " title_language, developer, dsiware, ra_hash, icon, scanned_at, read_checked)"
              " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?16)");
        ins.Text(1, e.Path);
        ins.Text(2, e.Entry);
        ins.Int(3, (int64_t)e.FileSize);
        ins.Int(4, e.FileTime);
        ins.Int(5, e.State);
        ins.Int(6, (int64_t)e.RomSize);
        ins.TextOrNull(7, e.GameCode);
        ins.TextOrNull(8, e.Region);
        ins.TextOrNull(9, e.HeaderTitle);
        ins.TextOrNull(10, e.Title);
        if (e.TitleLanguage >= 0)
            ins.Int(11, e.TitleLanguage);
        ins.TextOrNull(12, e.Developer);
        ins.Int(13, e.DsiWare ? 1 : 0);
        ins.TextOrNull(14, e.RaHash);
        if (e.Icon)
            sqlite3_bind_blob(ins.S, 15, e.Icon->data(), (int)e.Icon->size(), SQLITE_TRANSIENT);
        ins.Int(16, e.ScannedAt);
        if (id)
            ins.Int(17, id);
        ok = ins && sqlite3_step(ins.S) == SQLITE_DONE && (!id || sqlite3_changes(Db) == 1);
    }
    if (!ok)
        fprintf(stderr, "library: can't store %s: %s\n", e.Path.c_str(), sqlite3_errmsg(Db));
    if (ok && !Exec("COMMIT"))
        ok = false;
    if (!ok)
    {
        Exec("ROLLBACK");
        return false;
    }
    e.Id = id ? id : sqlite3_last_insert_rowid(Db);
    return true;
}

bool LibraryDb::DeleteRoms(const std::vector<int64_t>& ids)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    if (!Exec("BEGIN IMMEDIATE"))
        return false;
    bool ok = true;
    {
        Statement del(Db, "DELETE FROM roms WHERE id = ?");
        ok = (bool)del;
        for (int64_t id : ids)
        {
            // (a row the database never had, a negative id, is skipped)
            if (!ok || id <= 0)
                continue;
            sqlite3_reset(del.S);
            del.Int(1, id);
            ok = sqlite3_step(del.S) == SQLITE_DONE;
        }
    }
    if (ok && Exec("COMMIT"))
        return true;
    fprintf(stderr, "library: can't remove %zu rows: %s\n", ids.size(), sqlite3_errmsg(Db));
    Exec("ROLLBACK");
    return false;
}

bool LibraryDb::SetPlayed(const std::string& path, int64_t when)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement up(Db, "INSERT INTO play_history (path, last_played) VALUES (?, ?)"
        " ON CONFLICT (path) DO UPDATE SET last_played = excluded.last_played");
    up.Text(1, path);
    up.Int(2, when);
    return up && sqlite3_step(up.S) == SQLITE_DONE;
}

bool LibraryDb::AddPlayTime(const std::string& path, int64_t ms)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement up(Db, "INSERT INTO play_history (path, last_played, play_time) VALUES (?, 0, ?)"
        " ON CONFLICT (path) DO UPDATE SET play_time = play_time + excluded.play_time");
    up.Text(1, path);
    up.Int(2, ms);
    // no wait with Lock held, which the UI thread takes too
    sqlite3_busy_timeout(Db, 0);
    bool ok = up && sqlite3_step(up.S) == SQLITE_DONE;
    sqlite3_busy_timeout(Db, BUSY_TIMEOUT_MS);
    return ok;
}

bool LibraryDb::LoadConfigs(std::map<std::string, std::map<std::string, std::string>>& out)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    Statement q(Db, "SELECT game, key, value FROM rom_config");
    if (!q)
        return false;
    while (sqlite3_step(q.S) == SQLITE_ROW)
    {
        std::string path = q.ColText(0);
        for (char& c : path)
            c = (char)tolower((unsigned char)c);
        out[path][q.ColText(1)] = q.ColText(2);
    }
    return true;
}

bool LibraryDb::StoreConfig(const std::string& game, const std::map<std::string, std::string>& fields, const std::vector<std::string>& keys)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return false;
    if (!Exec("BEGIN IMMEDIATE"))
        return false;
    bool ok = true;
    {
        Statement del(Db, "DELETE FROM rom_config WHERE game = ? AND key = ?");
        ok = (bool)del;
        for (const std::string& key : keys)
        {
            if (!ok)
                break;
            sqlite3_reset(del.S);
            del.Text(1, game);
            del.Text(2, key);
            ok = sqlite3_step(del.S) == SQLITE_DONE;
        }
        Statement ins(Db, "INSERT INTO rom_config (game, key, value) VALUES (?, ?, ?)");
        ok = ok && (bool)ins;
        for (const auto& [key, value] : fields)
        {
            if (!ok)
                break;
            sqlite3_reset(ins.S);
            ins.Text(1, game);
            ins.Text(2, key);
            ins.Text(3, value);
            ok = sqlite3_step(ins.S) == SQLITE_DONE;
        }
    }
    if (ok && Exec("COMMIT"))
        return true;
    fprintf(stderr, "library: can't store the settings of %s: %s\n", game.c_str(), sqlite3_errmsg(Db));
    Exec("ROLLBACK");
    return false;
}

bool LibraryDb::MoveConfig(const std::string& from, const std::string& to, bool keepFrom)
{
    std::lock_guard guard(Lock);
    if (!Db)
        return true;
    if (!Exec("BEGIN IMMEDIATE"))
        return false;
    bool ok;
    {
        Statement copy(Db, "INSERT OR IGNORE INTO rom_config (game, key, value) SELECT ?, key, value FROM rom_config WHERE game = ?");
        copy.Text(1, to);
        copy.Text(2, from);
        ok = copy && sqlite3_step(copy.S) == SQLITE_DONE;
        Statement del(Db, "DELETE FROM rom_config WHERE game = ?");
        del.Text(1, from);
        ok = ok && (keepFrom || (del && sqlite3_step(del.S) == SQLITE_DONE));
    }
    if (ok && Exec("COMMIT"))
        return true;
    fprintf(stderr, "library: can't move the settings of %s to %s: %s\n", from.c_str(), to.c_str(), sqlite3_errmsg(Db));
    Exec("ROLLBACK");
    return false;
}

}
