#include "CheatDb.h"

#include <cstdio>
#include <string_view>

#include "Settings.h"
#include "sqlite/sqlite3.h"

namespace Frontend
{

namespace
{

constexpr int SCHEMA_VERSION = 2;
// an import can hold the database for some seconds on a slow disk
constexpr int BUSY_TIMEOUT_MS = 30000;
constexpr int READ_TIMEOUT_MS = 250;
// the database row of the player's own cheats, as in the app
constexpr int64_t OWN_DATABASE = 0;

const char* const SCHEMA =
    "CREATE TABLE game ("
    "  id INTEGER PRIMARY KEY,"
    "  name TEXT NOT NULL,"
    "  game_code TEXT NOT NULL,"
    "  game_checksum TEXT NOT NULL,"
    "  UNIQUE (game_code, game_checksum)"
    ");"
    "CREATE TABLE cheat_folder ("
    "  id INTEGER PRIMARY KEY,"
    "  game_id INTEGER NOT NULL REFERENCES game (id) ON DELETE CASCADE,"
    "  name TEXT NOT NULL"
    ");"
    "CREATE INDEX cheat_folder_game ON cheat_folder (game_id);"
    "CREATE TABLE cheat_database ("
    "  id INTEGER PRIMARY KEY,"
    "  name TEXT NOT NULL"
    ");"
    "INSERT INTO cheat_database (id, name) VALUES (0, '__custom_cheat_database');"
    "CREATE TABLE cheat ("
    "  id INTEGER PRIMARY KEY,"
    "  cheat_folder_id INTEGER NOT NULL REFERENCES cheat_folder (id) ON DELETE CASCADE,"
    "  cheat_database_id INTEGER NOT NULL,"
    "  name TEXT NOT NULL,"
    "  description TEXT NOT NULL,"
    "  code TEXT NOT NULL,"
    "  enabled INTEGER NOT NULL DEFAULT 0"
    ");"
    "CREATE INDEX cheat_by_folder ON cheat (cheat_folder_id);"
    "CREATE INDEX cheat_enabled ON cheat (cheat_folder_id) WHERE enabled = 1;";
// The app's tables stay as they are: which of the games are GBA ones is in a table of its own.
const char* const SCHEMA_2 = "CREATE TABLE gba_game (game_id INTEGER PRIMARY KEY REFERENCES game (id) ON DELETE CASCADE);";

struct Statement
{
    Statement(sqlite3* db, const char* sql)
    {
        if (db && sqlite3_prepare_v2(db, sql, -1, &S, nullptr) != SQLITE_OK)
            fprintf(stderr, "cheats: %s: %s\n", sql, sqlite3_errmsg(db));
    }
    ~Statement() { sqlite3_finalize(S); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    explicit operator bool() const { return S != nullptr; }
    void Text(int i, const std::string& v) { sqlite3_bind_text(S, i, v.c_str(), (int)v.size(), SQLITE_TRANSIENT); }
    void Int(int i, int64_t v) { sqlite3_bind_int64(S, i, v); }
    bool Row()
    {
        Result = S ? sqlite3_step(S) : SQLITE_ERROR;
        return Result == SQLITE_ROW;
    }
    // the last Row() was past the last one, not an error
    bool IsAtEnd() const { return Result == SQLITE_DONE; }
    // runs a change, and is ready for the next one
    bool Done()
    {
        bool isDone = S && sqlite3_step(S) == SQLITE_DONE;
        sqlite3_reset(S);
        return isDone;
    }
    std::string ColText(int i)
    {
        const unsigned char* t = sqlite3_column_text(S, i);
        return t ? std::string((const char*)t, sqlite3_column_bytes(S, i)) : std::string();
    }
    int64_t ColInt(int i) { return sqlite3_column_int64(S, i); }
    sqlite3_stmt* S = nullptr;
    int Result = SQLITE_OK;
};

}

struct CheatDb::ImportState
{
    explicit ImportState(sqlite3* db)
        : Folder(db, "INSERT INTO cheat_folder (game_id, name) VALUES (?, ?)"),
          Entry(db, "INSERT INTO cheat (cheat_folder_id, cheat_database_id, name, description, code) VALUES (?, ?, ?, ?, ?)")
    {
    }
    Statement Folder, Entry;
    int64_t DatabaseId = 0;
};

CheatDb::CheatDb() = default;

CheatDb::~CheatDb()
{
    Close();
}

bool CheatDb::Connect(const std::filesystem::path& file, int flags, int busyTimeoutMs)
{
    if (sqlite3_open_v2(PathToUtf8(file).c_str(), &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX | flags, nullptr) != SQLITE_OK)
    {
        fprintf(stderr, "cheats: can't open %s: %s\n", PathToUtf8(file).c_str(), Db ? sqlite3_errmsg(Db) : "out of memory");
        Close();
        return false;
    }
    sqlite3_busy_timeout(Db, busyTimeoutMs);
    return true;
}

bool CheatDb::OpenToRead(const std::filesystem::path& file)
{
    return Connect(file, 0, READ_TIMEOUT_MS);
}

bool CheatDb::Open(const std::filesystem::path& file)
{
    if (!Connect(file, SQLITE_OPEN_CREATE, BUSY_TIMEOUT_MS))
        return false;
    // without write-ahead logging it only waits longer
    (void)Exec("PRAGMA journal_mode = WAL");
    (void)Exec("PRAGMA synchronous = NORMAL");
    if (Exec("PRAGMA foreign_keys = ON") && Migrate())
        return true;
    Close();
    return false;
}

void CheatDb::Close()
{
    CancelImport();
    sqlite3_close(Db);
    Db = nullptr;
}

bool CheatDb::Exec(const char* sql)
{
    if (!Db)
        return false;
    char* error = nullptr;
    if (sqlite3_exec(Db, sql, nullptr, nullptr, &error) == SQLITE_OK)
        return true;
    fprintf(stderr, "cheats: %s\n", error ? error : sqlite3_errmsg(Db));
    sqlite3_free(error);
    return false;
}

bool CheatDb::Migrate()
{
    if (!Exec("BEGIN IMMEDIATE"))
        return false;
    int64_t version = 0;
    {
        Statement q(Db, "PRAGMA user_version");
        if (q.Row())
            version = q.ColInt(0);
    }
    bool isOk = version >= SCHEMA_VERSION || ((version >= 1 || Exec(SCHEMA)) && Exec(SCHEMA_2) && Exec("PRAGMA user_version = 2"));
    if (isOk && Exec("COMMIT"))
        return true;
    (void)Exec("ROLLBACK");
    return false;
}

std::vector<CheatGame> CheatDb::Games()
{
    std::vector<CheatGame> games;
    Statement q(Db, "SELECT id, name, id IN (SELECT game_id FROM gba_game) FROM game ORDER BY name COLLATE NOCASE, id");
    while (q.Row())
        games.push_back({q.ColInt(0), q.ColText(1), q.ColInt(2) != 0});
    return games;
}

int64_t CheatDb::FindGame(const CheatRom& rom)
{
    Statement q(Db, "SELECT id FROM game WHERE game_code = ? AND game_checksum = ? AND id IN (SELECT game_id FROM gba_game) = ?");
    if (!q)
        return 0;
    q.Text(1, rom.GameCode);
    q.Text(2, rom.Checksum);
    q.Int(3, rom.IsGba);
    return q.Row() ? q.ColInt(0) : 0;
}

std::vector<CheatFolder> CheatDb::Folders(int64_t gameId)
{
    std::vector<CheatFolder> folders;
    Statement q(Db, "SELECT id, name FROM cheat_folder WHERE game_id = ? ORDER BY id");
    if (!q)
        return folders;
    q.Int(1, gameId);
    while (q.Row())
        folders.push_back({q.ColInt(0), q.ColText(1)});
    return folders;
}

std::vector<Cheat> CheatDb::CheatsIn(int64_t folderId)
{
    std::vector<Cheat> cheats;
    Statement q(Db, "SELECT id, name, description, code, enabled FROM cheat WHERE cheat_folder_id = ? ORDER BY id");
    if (!q)
        return cheats;
    q.Int(1, folderId);
    while (q.Row())
        cheats.push_back({q.ColInt(0), q.ColText(1), q.ColText(2), q.ColText(3), q.ColInt(4) != 0, ""});
    return cheats;
}

std::vector<Cheat> CheatDb::EnabledCheats(int64_t gameId)
{
    std::vector<Cheat> cheats;
    Statement q(Db, "SELECT c.id, c.name, c.description, f.name FROM cheat_folder f JOIN cheat c ON c.cheat_folder_id = f.id AND c.enabled = 1"
        " WHERE f.game_id = ? ORDER BY f.id, c.id");
    if (!q)
        return cheats;
    q.Int(1, gameId);
    while (q.Row())
        cheats.push_back({q.ColInt(0), q.ColText(1), q.ColText(2), "", true, q.ColText(3)});
    return cheats;
}

bool CheatDb::HasGame(int64_t gameId)
{
    Statement q(Db, "SELECT 1 FROM game WHERE id = ?");
    if (q)
        q.Int(1, gameId);
    return q.Row();
}

bool CheatDb::HasFolder(int64_t folderId)
{
    Statement q(Db, "SELECT 1 FROM cheat_folder WHERE id = ?");
    if (q)
        q.Int(1, folderId);
    return q.Row();
}

std::optional<std::vector<std::string>> CheatDb::EnabledCodes(const CheatRom& rom)
{
    std::vector<std::string> codes;
    Statement q(Db, "SELECT c.code FROM game g JOIN cheat_folder f ON f.game_id = g.id JOIN cheat c ON c.cheat_folder_id = f.id AND c.enabled = 1"
        " WHERE g.game_code = ? AND g.game_checksum = ? AND g.id IN (SELECT game_id FROM gba_game) = ? ORDER BY f.id, c.id");
    if (!q)
        return std::nullopt;
    q.Text(1, rom.GameCode);
    q.Text(2, rom.Checksum);
    q.Int(3, rom.IsGba);
    while (q.Row())
        codes.push_back(q.ColText(0));
    if (!q.IsAtEnd())
        return std::nullopt;
    return codes;
}

bool CheatDb::Run(const char* sql, int64_t id)
{
    Statement change(Db, sql);
    if (!change)
        return false;
    change.Int(1, id);
    if (change.Done())
        return sqlite3_changes(Db) > 0;
    fprintf(stderr, "cheats: %s\n", sqlite3_errmsg(Db));
    return false;
}

int64_t CheatDb::AddGame(const CheatRom& rom)
{
    Statement add(Db, "INSERT OR IGNORE INTO game (name, game_code, game_checksum) VALUES (?, ?, ?)");
    if (!add)
        return 0;
    add.Text(1, rom.Name);
    add.Text(2, rom.GameCode);
    add.Text(3, rom.Checksum);
    if (!add.Done())
        return 0;
    // 0 too for a game of the other system with the same code and checksum, whose cheats stay its own
    if (sqlite3_changes(Db) == 0 || !rom.IsGba)
        return FindGame(rom);
    int64_t gameId = sqlite3_last_insert_rowid(Db);
    return Run("INSERT INTO gba_game (game_id) VALUES (?)", gameId) ? gameId : 0;
}

bool CheatDb::AddFolder(int64_t gameId, const std::string& name)
{
    Statement add(Db, "INSERT INTO cheat_folder (game_id, name) VALUES (?, ?)");
    if (!add)
        return false;
    add.Int(1, gameId);
    add.Text(2, name);
    return add.Done();
}

bool CheatDb::AddFolder(const CheatRom& rom, const std::string& name)
{
    if (!Exec("BEGIN IMMEDIATE"))
        return false;
    int64_t gameId = AddGame(rom);
    if (gameId && AddFolder(gameId, name) && Exec("COMMIT"))
        return true;
    (void)Exec("ROLLBACK");
    return false;
}

bool CheatDb::AddFolder(const CheatRom& rom, const ParsedFolder& folder)
{
    if (!Exec("BEGIN IMMEDIATE"))
        return false;
    int64_t gameId = AddGame(rom);
    bool isOk = gameId && AddFolder(gameId, folder.Name);
    int64_t folderId = isOk ? sqlite3_last_insert_rowid(Db) : 0;
    for (const ParsedCheat& cheat : folder.Cheats)
        isOk = isOk && AddCheat(folderId, {0, cheat.Name, cheat.Description, cheat.Code, false, ""});
    if (isOk && Exec("COMMIT"))
        return true;
    (void)Exec("ROLLBACK");
    return false;
}

bool CheatDb::DeleteFolder(int64_t folderId)
{
    return Run("DELETE FROM cheat_folder WHERE id = ?", folderId);
}

bool CheatDb::AddCheat(int64_t folderId, const Cheat& cheat)
{
    Statement add(Db, "INSERT INTO cheat (cheat_folder_id, cheat_database_id, name, description, code) VALUES (?, ?, ?, ?, ?)");
    if (!add)
        return false;
    add.Int(1, folderId);
    add.Int(2, OWN_DATABASE);
    add.Text(3, cheat.Name);
    add.Text(4, cheat.Description);
    add.Text(5, cheat.Code);
    return add.Done();
}

bool CheatDb::UpdateCheat(const Cheat& cheat)
{
    Statement update(Db, "UPDATE cheat SET name = ?, description = ?, code = ? WHERE id = ?");
    if (!update)
        return false;
    update.Text(1, cheat.Name);
    update.Text(2, cheat.Description);
    update.Text(3, cheat.Code);
    update.Int(4, cheat.Id);
    return update.Done() && sqlite3_changes(Db) == 1;
}

bool CheatDb::SetEnabled(int64_t cheatId, bool isEnabled)
{
    return Run(isEnabled ? "UPDATE cheat SET enabled = 1 WHERE id = ?" : "UPDATE cheat SET enabled = 0 WHERE id = ?", cheatId);
}

bool CheatDb::DeleteCheat(int64_t cheatId)
{
    return Run("DELETE FROM cheat WHERE id = ?", cheatId);
}

// The app's deleteImportedGames and deleteImportedFolders: while the cheats still say whose a folder is, so an empty one of the player's stays.
bool CheatDb::DeleteImportedExcept(int64_t keptDatabaseId)
{
    const char* const steps[] = {
        "CREATE TEMP TABLE old_folder AS SELECT DISTINCT cheat_folder_id AS id FROM cheat WHERE cheat_database_id NOT IN (0, ?)",
        "DELETE FROM old_folder WHERE id IN (SELECT cheat_folder_id FROM cheat WHERE cheat_database_id IN (0, ?))",
        "CREATE TEMP TABLE old_game AS SELECT DISTINCT game_id AS id FROM cheat_folder WHERE id IN (SELECT id FROM old_folder)",
        "DELETE FROM old_game WHERE id IN (SELECT game_id FROM cheat_folder WHERE id NOT IN (SELECT id FROM old_folder))",
        "DELETE FROM cheat WHERE cheat_database_id NOT IN (0, ?)",
        "DELETE FROM cheat_folder WHERE id IN (SELECT id FROM old_folder)",
        "DELETE FROM game WHERE id IN (SELECT id FROM old_game)",
        "DROP TABLE old_folder",
        "DROP TABLE old_game",
        "DELETE FROM cheat_database WHERE id NOT IN (0, ?)",
    };
    for (const char* sql : steps)
    {
        Statement step(Db, sql);
        if (!step)
            return false;
        if (sqlite3_bind_parameter_count(step.S) > 0)
            step.Int(1, keptDatabaseId);
        if (!step.Done())
        {
            fprintf(stderr, "cheats: can't delete the imported cheats: %s\n", sqlite3_errmsg(Db));
            return false;
        }
    }
    return true;
}

std::optional<bool> CheatDb::DeleteImported()
{
    if (!Exec("BEGIN IMMEDIATE"))
        return std::nullopt;
    if (DeleteImportedExcept(OWN_DATABASE))
    {
        // the last step's count: the databases
        bool wasThere = sqlite3_changes(Db) > 0;
        if (Exec("COMMIT"))
            return wasThere;
    }
    (void)Exec("ROLLBACK");
    return std::nullopt;
}

bool CheatDb::BeginImport()
{
    if (Import || !Exec("BEGIN IMMEDIATE"))
        return false;
    Import = std::make_unique<ImportState>(Db);
    if (Import->Folder && Import->Entry && Exec("INSERT INTO cheat_database (name) VALUES ('')"))
    {
        Import->DatabaseId = sqlite3_last_insert_rowid(Db);
        return true;
    }
    CancelImport();
    return false;
}

bool CheatDb::ImportGame(const ParsedGame& game)
{
    int64_t gameId = Import ? AddGame(game.Rom) : 0;
    // a GBA game has that code and checksum: this one is left out
    if (Import && !gameId && FindGame({"", game.Rom.GameCode, game.Rom.Checksum, true}))
        return true;
    if (!gameId)
        return false;
    for (const ParsedFolder& folder : game.Folders)
    {
        Import->Folder.Int(1, gameId);
        Import->Folder.Text(2, folder.Name);
        if (!Import->Folder.Done())
            return false;
        int64_t folderId = sqlite3_last_insert_rowid(Db);
        for (const ParsedCheat& cheat : folder.Cheats)
        {
            Statement& add = Import->Entry;
            add.Int(1, folderId);
            add.Int(2, Import->DatabaseId);
            add.Text(3, cheat.Name);
            add.Text(4, cheat.Description);
            add.Text(5, cheat.Code);
            if (!add.Done())
                return false;
        }
    }
    return true;
}

bool CheatDb::CommitImport(const std::string& databaseName)
{
    if (!Import)
        return false;
    bool isOk = DeleteImportedExcept(Import->DatabaseId);
    if (isOk)
    {
        Statement rename(Db, "UPDATE cheat_database SET name = ? WHERE id = ?");
        isOk = (bool)rename;
        if (isOk)
        {
            rename.Text(1, databaseName);
            rename.Int(2, Import->DatabaseId);
            isOk = rename.Done();
        }
    }
    if (!isOk || !Exec("COMMIT"))
    {
        CancelImport();
        return false;
    }
    Import.reset();
    // or the log stays as large as the import; a reader that's busy now only puts it off
    sqlite3_busy_timeout(Db, 0);
    (void)Exec("PRAGMA wal_checkpoint(TRUNCATE)");
    sqlite3_busy_timeout(Db, BUSY_TIMEOUT_MS);
    return true;
}

void CheatDb::CancelImport()
{
    if (!Import)
        return;
    Import.reset();
    (void)Exec("ROLLBACK");
}

}
