// Save backups made, listed and restored on real files in a temporary folder
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <stdexcept>

#include "FileUtil.h"
#include "SaveBackups.h"
#include "Test.h"
#include "TestLinks.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

// a folder with a game's save, and a clock that goes a second forward with each backup
class Folder
{
public:
    explicit Folder(const char* name)
    {
        std::error_code error;
        Root = fs::temp_directory_path(error) / name;
        RemoveTree(Root, error);
        fs::create_directories(Root, error);
        Save = Root / "Game.sav";
        Backups.Now = [this] { return BackupTime {2026, 11, 19, 11, 47, Second++}; };
    }
    ~Folder()
    {
        std::error_code error;
        fs::permissions(Root / "save-backups", fs::perms::owner_all, error);
        RemoveTree(Root, error);
    }

    static void Write(const fs::path& file, const std::string& text)
    {
        std::ofstream(file, std::ios::binary) << text;
    }
    static std::string Read(const fs::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    // the files in save-backups, oldest first
    std::vector<std::string> Files() const
    {
        std::vector<std::string> names;
        std::error_code error;
        for (const fs::directory_entry& entry : fs::directory_iterator(Root / "save-backups", error))
            names.push_back(entry.path().filename().string());
        std::sort(names.begin(), names.end());
        return names;
    }
    BackupResult BackUp() { return Backups.BackUp(Save, Keep); }
    RestoreResult Restore(const std::string& name) { return Backups.Restore(Save, name, Keep); }
    std::string BackupText(const std::string& name) const { return Read(Root / "save-backups" / name); }

    fs::path Root, Save;
    int Second = 0, Keep = SAVE_BACKUPS_KEPT;
    SaveBackups Backups;
};

using Names = std::vector<std::string>;

}

TEST(SaveBackups, aChangedSaveIsCopiedOnce)
{
    Folder f("melonade-tests-backup-copied");
    Folder::Write(f.Save, "one");
    CHECK(f.BackUp() == BackupResult::Created);
    CHECK(f.BackUp() == BackupResult::Unchanged);
    Folder::Write(f.Save, "two");
    CHECK(f.BackUp() == BackupResult::Created);
    CHECK((f.Files() == Names {"Game.sav.20261119-114700.bak", "Game.sav.20261119-114701.bak"}));
    CHECK(f.BackupText("Game.sav.20261119-114700.bak") == "one");
    CHECK(f.BackupText("Game.sav.20261119-114701.bak") == "two");
    CHECK(Folder::Read(f.Save) == "two");
}

TEST(SaveBackups, aMissingOrEmptySaveMakesNoBackup)
{
    Folder f("melonade-tests-backup-empty");
    CHECK(f.BackUp() == BackupResult::NothingToBackUp);
    Folder::Write(f.Save, "");
    CHECK(f.BackUp() == BackupResult::NothingToBackUp);
    CHECK(!fs::exists(f.Root / "save-backups"));
    auto list = f.Backups.List(f.Save);
    CHECK(list && list->empty());
}

TEST(SaveBackups, aSaveThatCantBeReadIsAFailureNotAnEmptyOne)
{
    Folder f("melonade-tests-backup-unreadable");
    // a folder in its place can't be read, whoever runs the tests
    fs::create_directories(f.Save);
    CHECK(f.BackUp() == BackupResult::Failed);
    CHECK(f.Files().empty());
}

TEST(SaveBackups, aBackupFolderThatCantBeMadeIsAFailure)
{
    Folder f("melonade-tests-backup-blocked");
    Folder::Write(f.Save, "one");
    Folder::Write(f.Root / "save-backups", "a file");
    CHECK(f.BackUp() == BackupResult::Failed);
    CHECK(!f.Backups.List(f.Save));
    CHECK(Folder::Read(f.Save) == "one");
}

TEST(SaveBackups, onlyTheNewestAreKeptAndOtherFilesStay)
{
    Folder f("melonade-tests-backup-pruned");
    fs::create_directories(f.Root / "save-backups");
    Folder::Write(f.Root / "save-backups" / "Other.sav.20200101-000000.bak", "other");
    f.Keep = 3;
    for (int i = 0; i < 6; i++)
    {
        Folder::Write(f.Save, "save " + std::to_string(i));
        CHECK(f.BackUp() == BackupResult::Created);
    }
    CHECK((f.Files() == Names {"Game.sav.20261119-114703.bak", "Game.sav.20261119-114704.bak", "Game.sav.20261119-114705.bak",
        "Other.sav.20200101-000000.bak"}));
    auto list = f.Backups.List(f.Save);
    CHECK(list && list->size() == 3);
    CHECK((*list)[0].Name == "Game.sav.20261119-114705.bak" && (*list)[0].Size == 6);
}

TEST(SaveBackups, aBackupMadeWithTheClockBackIsKept)
{
    Folder f("melonade-tests-backup-clock");
    f.Keep = 3;
    f.Second = 30;
    for (int i = 0; i < 3; i++)
    {
        Folder::Write(f.Save, "save " + std::to_string(i));
        CHECK(f.BackUp() == BackupResult::Created);
    }
    f.Second = 5;
    Folder::Write(f.Save, "after");
    CHECK(f.BackUp() == BackupResult::Created);
    CHECK(f.Files().size() == 4);
    CHECK(f.BackupText("Game.sav.20261119-114705.bak") == "after");
}

TEST(SaveBackups, aRestoreBacksUpTheCurrentSaveFirst)
{
    Folder f("melonade-tests-backup-restored");
    f.Keep = 3;
    for (const char* text : {"one", "two", "three", "four"})
    {
        Folder::Write(f.Save, text);
        (void)f.BackUp();
    }
    // the oldest one left, which the backup of the current save would push out
    Folder::Write(f.Save, "now");
    CHECK(f.Restore("Game.sav.20261119-114701.bak") == RestoreResult::Restored);
    CHECK(Folder::Read(f.Save) == "two");
    CHECK((f.Files() == Names {"Game.sav.20261119-114701.bak", "Game.sav.20261119-114702.bak", "Game.sav.20261119-114703.bak",
        "Game.sav.20261119-114704.bak"}));
    CHECK(f.BackupText("Game.sav.20261119-114704.bak") == "now");
    CHECK(!fs::exists(f.Root / "Game.sav.tmp"));
}

TEST(SaveBackups, aRestoreWorksWithoutASave)
{
    Folder f("melonade-tests-backup-no-save");
    Folder::Write(f.Save, "one");
    CHECK(f.BackUp() == BackupResult::Created);
    fs::remove(f.Save);
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::Restored);
    CHECK(Folder::Read(f.Save) == "one");
}

TEST(SaveBackups, aRestoreWaitsForTheNextSecondWhenThisOnesNameIsTaken)
{
    Folder f("melonade-tests-backup-same-second");
    Folder::Write(f.Save, "one");
    CHECK(f.BackUp() == BackupResult::Created);
    f.Second = 0;
    Folder::Write(f.Save, "two");
    CHECK(f.BackUp() == BackupResult::Skipped);
    f.Second = 0;
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::Restored);
    CHECK(Folder::Read(f.Save) == "one");
    CHECK(f.BackupText("Game.sav.20261119-114701.bak") == "two");
}

TEST(SaveBackups, nothingIsRestoredOverASaveThatCantBeBackedUp)
{
    Folder f("melonade-tests-backup-refused");
    Folder::Write(f.Save, "one");
    CHECK(f.BackUp() == BackupResult::Created);
    fs::remove(f.Save);
    fs::create_directories(f.Save);
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::BackupFailed);
    CHECK(fs::is_directory(f.Save));
}

TEST(SaveBackups, aDamagedOrForeignBackupIsNotRestored)
{
    Folder f("melonade-tests-backup-damaged");
    Folder::Write(f.Save, "now");
    fs::create_directories(f.Root / "save-backups");
    Folder::Write(f.Root / "save-backups" / "Game.sav.20261119-000000.bak", "");
    Folder::Write(f.Root / "other", "other");
    for (const char* name : {"Game.sav.20261119-000000.bak", "Game.sav.20261118-000000.bak", "../other", "Other.sav.20261119-000000.bak"})
        CHECK(f.Restore(name) == RestoreResult::Failed);
    CHECK(Folder::Read(f.Save) == "now");
}

TEST(SaveBackups, aLinkedSaveStaysALink)
{
    Folder f("melonade-tests-backup-link");
    fs::create_directories(f.Root / "sync");
    Folder::Write(f.Root / "sync" / "real.sav", "one");
    if (!MakeLink("sync/real.sav", f.Save))
        return;
    CHECK(f.BackUp() == BackupResult::Created);
    Folder::Write(f.Save, "two");
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::Restored);
    CHECK(IsLink(f.Save));
    CHECK(Folder::Read(f.Root / "sync" / "real.sav") == "one");
    CHECK(f.BackupText("Game.sav.20261119-114701.bak") == "two");
    // the game started by the save's own path
    CHECK(f.Backups.MarkRunning(f.Root / "sync" / "real.sav"));
    CHECK(f.Restore("Game.sav.20261119-114701.bak") == RestoreResult::GameRunning);
}

// the save a link leads to made by the game's start, which marks it again then
TEST(SaveBackups, aSaveMadeThroughALinkIsTheRunningGames)
{
    Folder f("melonade-tests-backup-made-by-link");
    Folder::Write(f.Save, "one");
    CHECK(f.BackUp() == BackupResult::Created);
    fs::remove(f.Save);
    fs::create_directories(f.Root / "sync");
    if (!MakeLink("sync/real.sav", f.Save))
        return;
    CHECK(f.Backups.MarkRunning(f.Save));
    Folder::Write(f.Root / "sync" / "real.sav", "two");
    CHECK(f.Backups.MarkRunning(f.Save));
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::GameRunning);
    CHECK(Folder::Read(f.Save) == "two");
}

// a target that is away (an unplugged drive), and one that can't be read (a folder)
TEST(SaveBackups, nothingIsRestoredThroughALinkThatLeadsToNoSave)
{
    for (bool isFolder : {false, true})
    {
        Folder f("melonade-tests-backup-dead-link");
        Folder::Write(f.Save, "one");
        CHECK(f.BackUp() == BackupResult::Created);
        fs::remove(f.Save);
        if (isFolder)
            fs::create_directories(f.Root / "away");
        if (!MakeLink(f.Root / "away", f.Save, isFolder))
            return;
        RestoreResult result = f.Restore("Game.sav.20261119-114700.bak");
        CHECK(result == RestoreResult::BackupFailed || result == RestoreResult::Failed);
        CHECK(IsLink(f.Save));
        CHECK(isFolder ? fs::is_empty(f.Root / "away") : !fs::exists(f.Root / "away"));
        CHECK(f.BackupText("Game.sav.20261119-114700.bak") == "one");
    }
}

TEST(SaveBackups, theRunningGamesSaveIsNotRestored)
{
    Folder f("melonade-tests-backup-running");
    Folder::Write(f.Save, "one");
    CHECK(f.BackUp() == BackupResult::Created);
    Folder::Write(f.Save, "two");
    // started by another path than the library's
    if (!MakeLink(f.Root, f.Root / "link", true))
        return;
    CHECK(f.Backups.MarkRunning(f.Root / "link" / "." / "Game.sav"));
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::GameRunning);
    CHECK(Folder::Read(f.Save) == "two");
    CHECK(f.Backups.MarkRunning(f.Root / "Another.sav"));
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::Restored);
    CHECK(f.Backups.MarkRunning(f.Save));
    f.Backups.MarkStopped();
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::Restored);
}

TEST(SaveBackups, aRestoreKeepsAsManyAsItIsToldTo)
{
    Folder f("melonade-tests-backup-restore-keeps");
    Folder::Write(f.Save, "now");
    fs::create_directories(f.Root / "save-backups");
    for (int i = 10; i < 50; i++)
        Folder::Write(f.Root / "save-backups" / ("Game.sav.20261101-0000" + std::to_string(i) + ".bak"), "backup " + std::to_string(i));
    // the first thing done with the backups in this run
    CHECK(f.Backups.Restore(f.Save, "Game.sav.20261101-000010.bak", 50) == RestoreResult::Restored);
    CHECK(f.Files().size() == 41);
    CHECK(Folder::Read(f.Save) == "backup 10");
}

TEST(SaveBackups, aRestoreThatThrowsFailsAndTheNextOneWorks)
{
    Folder f("melonade-tests-backup-throws");
    Folder::Write(f.Save, "one");
    CHECK(f.BackUp() == BackupResult::Created);
    Folder::Write(f.Save, "two");
    f.Backups.Now = []() -> BackupTime { throw std::runtime_error("no clock"); };
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::Failed);
    CHECK(Folder::Read(f.Save) == "two");
    CHECK(!f.Backups.IsRestoring(f.Save));
    f.Backups.Now = [] { return BackupTime {2026, 11, 20, 0, 0, 0}; };
    CHECK(f.Restore("Game.sav.20261119-114700.bak") == RestoreResult::Restored);
    CHECK(Folder::Read(f.Save) == "one");
}

TEST(SaveBackups, aGameDoesntStartWhileItsSaveIsRestored)
{
    Folder f("melonade-tests-backup-start");
    Folder::Write(f.Save, "one");
    CHECK(f.BackUp() == BackupResult::Created);
    Folder::Write(f.Save, "two");
    if (!MakeLink(f.Root, f.Root / "link", true))
        return;
    CHECK(!f.Backups.IsRestoring(f.Save));
    // the restore is held where it backs up the current save
    std::promise<void> reached, goOn;
    f.Backups.Now = [&] { reached.set_value(); goOn.get_future().wait(); return BackupTime {2026, 11, 20, 0, 0, 0}; };
    f.Backups.Run([&] { (void)f.Restore("Game.sav.20261119-114700.bak"); });
    reached.get_future().wait();
    bool closed = f.Backups.Close(std::chrono::milliseconds(20));
    bool isRestoring = f.Backups.IsRestoring(f.Root / "." / "Game.sav"), isOther = f.Backups.IsRestoring(f.Root / "Another.sav");
    bool started = f.Backups.MarkRunning(f.Save), startedByLink = f.Backups.MarkRunning(f.Root / "link" / "Game.sav");
    bool otherStarted = f.Backups.MarkRunning(f.Root / "Another.sav");
    std::string during = Folder::Read(f.Save);
    goOn.set_value();
    CHECK(f.Backups.Close());
    CHECK(!closed);
    CHECK(isRestoring && !isOther);
    CHECK(!started && !startedByLink && otherStarted);
    CHECK(during == "two");
    CHECK(Folder::Read(f.Save) == "one");
    CHECK(!f.Backups.IsRestoring(f.Save));
    CHECK(f.Backups.MarkRunning(f.Save));
}

}
