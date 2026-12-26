// The play history in library.db: the play time's migration, and that it adds up and stays
#include <chrono>
#include <filesystem>
#include <future>
#include <thread>

#include "Library.h"
#include "LibraryDb.h"
#include "Settings.h"
#include "Test.h"
#include "sqlite/sqlite3.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

fs::path MakeProfile(const char* name)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / name;
    fs::remove_all(root, error);
    fs::create_directories(root, error);
    return root;
}

bool RunSql(const fs::path& file, const char* sql)
{
    sqlite3* db = nullptr;
    bool ok = sqlite3_open(PathToUtf8(file).c_str(), &db) == SQLITE_OK && sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
    sqlite3_close(db);
    return ok;
}

PlayRow RowOf(const fs::path& profile, const std::string& path)
{
    LibraryDb db;
    std::map<std::string, PlayRow> plays;
    if (!db.Open(profile / "library.db") || !db.LoadPlays(plays))
        return {-1, -1};
    return plays[path];
}

}

TEST(PlayHistory, anOlderDatabaseKeepsItsRowsAndGetsPlayTimes)
{
    fs::path profile = MakeProfile("melonade-tests-play-migration");
    // schema version 4 as far as this table goes, and one for the later change to roms
    CHECK(RunSql(profile / "library.db", "CREATE TABLE play_history (path TEXT NOT NULL PRIMARY KEY COLLATE NOCASE, last_played INTEGER NOT NULL);"
        "INSERT INTO play_history VALUES ('/roms/a.nds', 123); CREATE TABLE roms (id INTEGER PRIMARY KEY); PRAGMA user_version = 4"));
    {
        LibraryDb db;
        CHECK(db.Open(profile / "library.db"));
        CHECK_EQ(6, db.SchemaVersion());
        std::map<std::string, PlayRow> plays;
        CHECK(db.LoadPlays(plays));
        CHECK(plays.size() == 1 && plays["/roms/a.nds"].LastPlayed == 123 && plays["/roms/a.nds"].PlayTime == 0);
        CHECK(db.AddPlayTime("/roms/A.nds", 1000));
        // an older build's write goes on working, and leaves the play time
        CHECK(RunSql(profile / "library.db", "INSERT INTO play_history (path, last_played) VALUES ('/roms/a.nds', 456)"
            " ON CONFLICT (path) DO UPDATE SET last_played = excluded.last_played"));
    }
    PlayRow row = RowOf(profile, "/roms/a.nds");
    fs::remove_all(profile);
    CHECK(row.LastPlayed == 456);
    CHECK(row.PlayTime == 1000);
}

TEST(PlayHistory, playTimeAddsUpInTheDatabase)
{
    fs::path profile = MakeProfile("melonade-tests-play-adds");
    {
        // two copies of the app on one profile
        LibraryDb first, second;
        CHECK(first.Open(profile / "library.db") && second.Open(profile / "library.db"));
        CHECK(first.SetPlayed("/roms/a.nds", 7));
        CHECK(first.AddPlayTime("/roms/a.nds", 1000));
        CHECK(second.AddPlayTime("/roms/a.nds", 200));
        CHECK(first.AddPlayTime("/roms/a.nds", 30));
        CHECK(second.AddPlayTime("/roms/b.nds", 5));
        CHECK(first.SetPlayed("/roms/a.nds", 8));
        first.Close();
        CHECK(!first.AddPlayTime("/roms/a.nds", 1));
    }
    PlayRow a = RowOf(profile, "/roms/a.nds"), b = RowOf(profile, "/roms/b.nds");
    fs::remove_all(profile);
    CHECK(a.LastPlayed == 8 && a.PlayTime == 1230);
    CHECK(b.LastPlayed == 0 && b.PlayTime == 5);
}

TEST(PlayHistory, aLockedDatabaseIsAnsweredAtOnceAndTheTimeStoredAfterwards)
{
    fs::path profile = MakeProfile("melonade-tests-play-locked");
    std::chrono::steady_clock::duration added {}, closed {};
    {
        Library library;
        library.PostToUi = [](std::function<void()> task) { task(); };
        library.Open(profile, 1);
        sqlite3* other = nullptr;
        CHECK(sqlite3_open(PathToUtf8(profile / "library.db").c_str(), &other) == SQLITE_OK);
        CHECK(sqlite3_exec(other, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
        auto start = std::chrono::steady_clock::now();
        library.AddPlayTime("/roms/a.nds", 1000);
        library.AddPlayTime("/roms/b.nds", 30);
        library.AddPlayTime("/roms/a.nds", 200);
        bool failed = !library.Database().AddPlayTime("/roms/c.nds", 1);
        added = std::chrono::steady_clock::now() - start;
        // let go while the library closes
        std::future<void> unlock = std::async(std::launch::async, [&]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            sqlite3_close(other);
        });
        start = std::chrono::steady_clock::now();
        (void)library.Close();
        closed = std::chrono::steady_clock::now() - start;
        CHECK(failed);
    }
    auto rowOf = [&](const char* rom) { return RowOf(profile, Library::ConfigKey("", rom)); };
    PlayRow a = rowOf("/roms/a.nds"), b = rowOf("/roms/b.nds"), c = rowOf("/roms/c.nds");
    fs::remove_all(profile);
    CHECK(added < std::chrono::milliseconds(500));
    CHECK(closed < std::chrono::milliseconds(1500));
    CHECK(a.PlayTime == 1200 && b.PlayTime == 30 && c.PlayTime == 0);
}

TEST(PlayHistory, theLibrarysGameHasItAtOnceAndAfterARestart)
{
    fs::path profile = MakeProfile("melonade-tests-play-library");
    std::string rom = (profile / "a.nds").string();
    {
        LibraryDb db;
        CHECK(db.Open(profile / "library.db"));
        LibraryEntry entry;
        entry.Path = rom;
        CHECK(db.StoreRom(entry));
    }
    int64_t atOnce = -1, afterwards = -1;
    for (int64_t* seen : {&atOnce, &afterwards})
    {
        Library library;
        library.PostToUi = [](std::function<void()> task) { task(); };
        library.SetFolders({profile.string()}, false);
        library.Open(profile, 1);
        if (seen == &atOnce)
        {
            library.MarkPlayed(rom);
            library.AddPlayTime(rom, 90000);
            library.AddPlayTime(rom, 1);
        }
        auto entries = library.Entries();
        if (entries->size() == 1)
            *seen = entries->front().LastPlayed > 0 ? entries->front().PlayTime : -2;
        (void)library.Close();
    }
    fs::remove_all(profile);
    CHECK(atOnce == 90001);
    CHECK(afterwards == 90001);
}

}
