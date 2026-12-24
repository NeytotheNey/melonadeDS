// cheats.db: imports that replace each other, the player's own cheats beside them, and the matching of a game
#include "Test.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <string>

#include "cheats/CheatDb.h"
#include "cheats/Cheats.h"
#include "CheatTestFiles.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

const CheatRom ROM = {"Sample Game", "ASME", "1234ABCD"};

class CheatFolderFixture
{
public:
    CheatFolderFixture()
    {
        static std::atomic<int> number = 0;
        auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        Dir = fs::temp_directory_path() / ("melonade-cheat-tests-" + std::to_string(now) + "-" + std::to_string(number++));
        fs::create_directories(Dir);
    }
    ~CheatFolderFixture()
    {
        std::error_code error;
        fs::remove_all(Dir, error);
    }
    fs::path Write(const char* name, const std::string& data) const
    {
        std::ofstream(Dir / name, std::ios::binary) << data;
        return Dir / name;
    }
    CheatImportResult::Kind Import(const std::string& data, bool isCancelled = false) const
    {
        std::atomic<bool> cancelled = isCancelled;
        return ImportCheatFile(Write("usrcheat.dat", data), Dir / "cheats.db", cancelled, [](const std::string&, float) {}).Outcome;
    }

    fs::path Dir;
};

// the folder of [rom] called [name], 0 without one
int64_t FolderOf(CheatDb& db, const CheatRom& rom, const std::string& name)
{
    for (const CheatFolder& folder : db.Folders(db.FindGame(rom)))
    {
        if (folder.Name == name)
            return folder.Id;
    }
    return 0;
}

Cheat OwnCheat(const std::string& name)
{
    return {0, name, "", "02000000 00000001", false, ""};
}

}

TEST(CheatDb, aGameIsFoundByCodeAndChecksum)
{
    CheatFolderFixture files;
    CHECK(files.Import(UsrFile({SampleGame()})) == CheatImportResult::Kind::Done);
    CheatDb db;
    CHECK(db.Open(files.Dir / "cheats.db"));
    int64_t id = db.FindGame(ROM);
    CHECK(id != 0 && db.Folders(id).size() == 2);
    CHECK(db.FindGame({"", "ASME", "1234ABCE"}) == 0);
    CHECK(db.FindGame({"", "ASMP", "1234ABCD"}) == 0);
}

TEST(CheatDb, onlyTheCheatsThatAreOnReachTheGame)
{
    CheatFolderFixture files;
    files.Import(UsrFile({SampleGame()}));
    CheatDb db;
    CHECK(db.Open(files.Dir / "cheats.db"));
    CHECK(db.EnabledCodes(ROM)->empty());
    std::vector<Cheat> cheats = db.CheatsIn(FolderOf(db, ROM, "Lives"));
    CHECK(cheats.size() == 2 && !cheats[0].IsEnabled);
    CHECK(db.SetEnabled(cheats[1].Id, true));
    CHECK(db.EnabledCodes(ROM) == std::vector<std::string> {"02000000 00000001"});
    std::vector<Cheat> enabled = db.EnabledCheats(db.FindGame(ROM));
    CHECK(enabled.size() == 1 && enabled[0].Name == "One life" && enabled[0].FolderName == "Lives");
    CHECK(db.SetEnabled(cheats[1].Id, false));
    CHECK(db.EnabledCodes(ROM)->empty());
    CHECK(!db.SetEnabled(99999, true));
}

TEST(CheatDb, aSecondImportReplacesTheFirstAndKeepsOwnCheats)
{
    CheatFolderFixture files;
    UsrGame other {"Other", "BOTE", 2, {}, {{"x", "", {0x02000000, 1}}}};
    files.Import(UsrFile({SampleGame(), other}));
    CheatDb db;
    CHECK(db.Open(files.Dir / "cheats.db"));
    int64_t game = db.FindGame(ROM), lives = FolderOf(db, ROM, "Lives");
    // one of the player's in an imported folder, one in a folder of their own, and an empty folder; an imported cheat that's on
    CHECK(db.AddCheat(lives, OwnCheat("Mine")) && db.AddFolder(game, "My cheats") && db.AddFolder(game, "Empty"));
    CHECK(db.AddCheat(FolderOf(db, ROM, "My cheats"), OwnCheat("Mine too")));
    CHECK(db.SetEnabled(db.CheatsIn(lives)[0].Id, true) && db.SetEnabled(db.CheatsIn(lives)[2].Id, true));

    CHECK(files.Import(UsrFile({SampleGame()})) == CheatImportResult::Kind::Done);
    CHECK(db.FindGame(ROM) == game);
    CHECK(db.FindGame({"", "BOTE", "00000002"}) == 0);
    // the player's in the old folder, still on; the new folders have everything off
    std::vector<Cheat> kept = db.CheatsIn(lives);
    CHECK(kept.size() == 1 && kept[0].Name == "Mine" && kept[0].IsEnabled);
    CHECK(db.EnabledCheats(game).size() == 1);
    CHECK(db.Folders(game).size() == 5);
    CHECK(FolderOf(db, ROM, "Empty") != 0 && db.CheatsIn(FolderOf(db, ROM, "My cheats")).size() == 1);
}

TEST(CheatDb, deletingTheImportedOnesLeavesThePlayers)
{
    CheatFolderFixture files;
    UsrGame other {"Other", "BOTE", 2, {}, {{"x", "", {0x02000000, 1}}}};
    files.Import(UsrFile({SampleGame(), other}));
    CheatDb db;
    CHECK(db.Open(files.Dir / "cheats.db"));
    CHECK(db.AddFolder(db.FindGame(ROM), "My cheats") && db.AddCheat(FolderOf(db, ROM, "My cheats"), OwnCheat("Mine")));
    CHECK(db.DeleteImported() == true);
    CHECK(db.Games().size() == 1 && db.Folders(db.FindGame(ROM)).size() == 1);
    CHECK(db.CheatsIn(FolderOf(db, ROM, "My cheats")).size() == 1);
    CHECK(db.DeleteImported() == false);
}

TEST(CheatDb, aFailedOrCancelledImportChangesNothing)
{
    CheatFolderFixture files;
    files.Import(UsrFile({SampleGame()}));
    CheatDb db;
    CHECK(db.Open(files.Dir / "cheats.db"));
    CHECK(db.SetEnabled(db.CheatsIn(FolderOf(db, ROM, "Lives"))[0].Id, true));
    UsrGame other {"Other", "BOTE", 2, {}, {{"x", "", {0x02000000, 1}}}};
    std::string file = UsrFile({other, SampleGame()});
    CHECK(files.Import(file.substr(0, file.size() - 1)) == CheatImportResult::Kind::Failed);
    CHECK(files.Import(file, true) == CheatImportResult::Kind::Cancelled);
    CHECK(files.Import(UsrFile({})) == CheatImportResult::Kind::Failed);
    CHECK(db.Games().size() == 1 && db.EnabledCodes(ROM)->size() == 1);
}

TEST(CheatDb, thePlayersCheatsAreAddedChangedAndDeleted)
{
    CheatFolderFixture files;
    CheatDb db;
    CHECK(db.Open(files.Dir / "cheats.db"));
    // the game isn't there before its first folder
    CHECK(db.FindGame(ROM) == 0);
    CHECK(db.AddFolder(ROM, "A") && db.AddFolder(ROM, "B"));
    CHECK(db.Games().size() == 1);
    int64_t folder = FolderOf(db, ROM, "A");
    CHECK(db.AddCheat(folder, OwnCheat("One")) && db.AddCheat(folder, OwnCheat("Two")));
    Cheat cheat = db.CheatsIn(folder)[0];
    CHECK(db.SetEnabled(cheat.Id, true));
    cheat.Name = "First";
    cheat.Code = "02000000 00000002";
    CHECK(db.UpdateCheat(cheat));
    CHECK(db.CheatsIn(folder)[0].Name == "First" && db.EnabledCodes(ROM) == std::vector<std::string> {cheat.Code});
    CHECK(db.DeleteCheat(cheat.Id) && !db.DeleteCheat(cheat.Id) && db.CheatsIn(folder).size() == 1);
    CHECK(db.DeleteFolder(folder) && db.CheatsIn(folder).empty() && db.Folders(db.FindGame(ROM)).size() == 1);
    CHECK(!db.AddCheat(folder, OwnCheat("Late")));
}

TEST(CheatDb, aFileThatIsNoDatabaseIsLeftAlone)
{
    CheatFolderFixture files;
    fs::path file = files.Write("cheats.db", std::string(5000, 'x'));
    CheatDb db;
    CHECK(!db.Open(file));
    CHECK(!db.AddFolder(ROM, "A") && db.Games().empty() && !db.DeleteImported().has_value() && !db.EnabledCodes(ROM).has_value());
}

TEST(CheatDb, foldersAndGamesOfAnOldImportAreGone)
{
    CheatFolderFixture files;
    UsrGame other {"Other", "BOTE", 2, {}, {{"x", "", {0x02000000, 1}}}};
    files.Import(UsrFile({SampleGame(), other}));
    CheatDb db;
    CHECK(db.Open(files.Dir / "cheats.db"));
    int64_t lives = FolderOf(db, ROM, "Lives"), game = db.FindGame({"", "BOTE", "00000002"});
    CHECK(db.HasFolder(lives) && db.HasGame(game));
    files.Import(UsrFile({SampleGame()}));
    CHECK(!db.HasFolder(lives) && !db.HasGame(game) && db.HasGame(db.FindGame(ROM)));
}

TEST(Cheats, aBootReadsItsCodesWhileAnImportHoldsTheWorker)
{
    CheatFolderFixture files;
    CHECK(files.Import(UsrFile({SampleGame()})) == CheatImportResult::Kind::Done);
    CheatDb writer;
    CHECK(writer.Open(files.Dir / "cheats.db"));
    int64_t folder = FolderOf(writer, ROM, "Lives");
    int64_t first = writer.CheatsIn(folder)[0].Id, second = writer.CheatsIn(folder)[1].Id;
    CHECK(writer.SetEnabled(first, true));
    CHECK(writer.BeginImport());

    std::atomic<int> answers = 0;
    Cheats cheats;
    cheats.PostToUi = [&](std::function<void()>) { answers++; };
    cheats.Open(files.Dir);
    // this one waits for the import
    cheats.Change([second](CheatDb& db) { return db.SetEnabled(second, true); });
    auto start = std::chrono::steady_clock::now();
    std::optional<std::vector<std::string>> codes = cheats.EnabledCodesNow(ROM);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500));
    CHECK(codes.has_value() && codes->size() == 1 && answers == 0);
    writer.CancelImport();
    CHECK(cheats.Close(std::chrono::seconds(20)));
    CHECK(answers == 1 && cheats.EnabledCodesNow(ROM)->size() == 2);
}

TEST(Cheats, aBootWithoutADatabaseHasNoAnswer)
{
    CheatFolderFixture files;
    Cheats cheats;
    CHECK(!cheats.EnabledCodesNow(ROM).has_value());
    files.Write("cheats.db", std::string(5000, 'x'));
    cheats.PostToUi = [](std::function<void()>) {};
    cheats.Open(files.Dir);
    CHECK(!cheats.EnabledCodesNow(ROM).has_value());
}

TEST(Cheats, answersComeInOrderAndTheImportReports)
{
    CheatFolderFixture files;
    std::string path = files.Write("a.DAT", UsrFile({SampleGame()})).string();
    std::mutex lock;
    std::condition_variable wake;
    std::deque<std::function<void()>> tasks;
    Cheats cheats;
    cheats.PostToUi = [&](std::function<void()> task)
    {
        std::lock_guard guard(lock);
        tasks.push_back(std::move(task));
        wake.notify_all();
    };
    // the UI thread's turn, until [isDone]
    auto runUntil = [&](const bool& isDone)
    {
        while (!isDone)
        {
            std::unique_lock guard(lock);
            if (!wake.wait_for(guard, std::chrono::seconds(20), [&] { return !tasks.empty(); }))
                return false;
            std::function<void()> task = std::move(tasks.front());
            tasks.pop_front();
            guard.unlock();
            task();
        }
        return true;
    };
    cheats.Open(files.Dir);
    bool isImported = false, isAsked = false;
    cheats.OnImportDone = [&](const CheatImportResult& result) { isImported = result.Games == 1 && result.Cheats == 3; };
    CHECK(cheats.StartImport(path));
    CHECK(runUntil(isImported));
    CHECK(cheats.Changes() == 1);
    cheats.Change([](CheatDb& db) { return db.SetEnabled(db.CheatsIn(FolderOf(db, ROM, "Lives"))[0].Id, true); });
    // asked after the change, so it has it
    cheats.Ask<size_t>([](CheatDb& db) { return db.EnabledCodes(ROM)->size(); }, [&](size_t count) { isAsked = count == 1; });
    CHECK(runUntil(isAsked));
    CHECK(cheats.EnabledCodesNow(ROM)->size() == 1);
    CHECK(cheats.Changes() == 2);
    CHECK(cheats.Close(std::chrono::seconds(20)));
}

}
