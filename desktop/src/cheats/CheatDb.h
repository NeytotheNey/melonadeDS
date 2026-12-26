// cheats.db in the profile folder: the imported cheats and the player's own, with the app's tables; its schema is in README-details.md.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "CheatModel.h"

struct sqlite3;

namespace Frontend
{

// One connection, used by one thread at a time; a second one reads on while this one imports.
class CheatDb
{
public:
    CheatDb();
    ~CheatDb();
    CheatDb(const CheatDb&) = delete;
    CheatDb& operator=(const CheatDb&) = delete;

    // false when it can't be used; every other call then finds nothing and changes nothing
    bool Open(const std::filesystem::path& file);
    // for a short look at an existing file beside another connection, which waits for next to nothing and changes nothing
    bool OpenToRead(const std::filesystem::path& file);
    void Close();
    bool IsOpen() const { return Db != nullptr; }

    // by name
    std::vector<CheatGame> Games();
    // the game with [rom]'s code and checksum on its system, 0 without one
    int64_t FindGame(const CheatRom& rom);
    std::vector<CheatFolder> Folders(int64_t gameId);
    std::vector<Cheat> CheatsIn(int64_t folderId);
    // a game's cheats that are on, by folder
    std::vector<Cheat> EnabledCheats(int64_t gameId);
    bool HasGame(int64_t gameId);
    bool HasFolder(int64_t folderId);
    // the codes of [rom]'s cheats that are on, or none when they can't be read
    std::optional<std::vector<std::string>> EnabledCodes(const CheatRom& rom);

    // the changes: false when nothing changed
    bool AddFolder(int64_t gameId, const std::string& name);
    // for a game that has none yet, which it's added with
    bool AddFolder(const CheatRom& rom, const std::string& name);
    // a new folder of the player's own cheats, all off, in one step; false when nothing was added
    bool AddFolder(const CheatRom& rom, const ParsedFolder& folder);
    bool DeleteFolder(int64_t folderId);
    // one of the player's own, off
    bool AddCheat(int64_t folderId, const Cheat& cheat);
    // its name, description and code
    bool UpdateCheat(const Cheat& cheat);
    bool SetEnabled(int64_t cheatId, bool isEnabled);
    bool DeleteCheat(int64_t cheatId);
    // The imported cheats, their folders and their games, unless something of the player's is in them; none on failure, else whether there were any.
    std::optional<bool> DeleteImported();

    // An import, all or nothing: the games go in between Begin and Commit, which removes what was imported before.
    bool BeginImport();
    bool ImportGame(const ParsedGame& game);
    bool CommitImport(const std::string& databaseName);
    void CancelImport();

private:
    struct ImportState;

    bool Connect(const std::filesystem::path& file, int flags, int busyTimeoutMs);
    bool Exec(const char* sql);
    bool Migrate();
    bool Run(const char* sql, int64_t id);
    int64_t AddGame(const CheatRom& rom);
    bool DeleteImportedExcept(int64_t keptDatabaseId);

    sqlite3* Db = nullptr;
    std::unique_ptr<ImportState> Import;
};

}
