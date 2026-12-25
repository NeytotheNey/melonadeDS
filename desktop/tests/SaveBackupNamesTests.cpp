// The save backups' names and rules (the app's SaveBackupNamesTest.kt)
#include "Test.h"

#include "SaveBackupNames.h"

using namespace Frontend;

namespace
{

using Names = std::vector<std::string>;
constexpr BackupTime TIME {2026, 11, 19, 11, 47, 7};

}

TEST(SaveBackupNames, aNameHasTheSaveNameAndTheTimeAndIsReadBack)
{
    CHECK(BackupName("Game.sav", TIME) == "Game.sav.20261119-114707.bak");
    CHECK(BackupName("Game.sav", {2026, 1, 2, 3, 4, 5}) == "Game.sav.20260102-030405.bak");
    std::string save = "Pokemon (NDSi Enhanced).sav";
    CHECK(ParseBackupTime(save, BackupName(save, TIME)) == TIME);
}

TEST(SaveBackupNames, anotherGamesBackupIsNotRead)
{
    CHECK_NONE(ParseBackupTime("Game.sav", "Game 2.sav.20261119-114707.bak"));
    CHECK_NONE(ParseBackupTime("Game.sav", "Other.sav.20261119-114707.bak"));
    CHECK_NONE(ParseBackupTime("Game", "Game.sav.20261119-114707.bak"));
    CHECK_NONE(ParseBackupTime("Game.sav", "Game.sav.2.sav.20261119-114707.bak"));
}

TEST(SaveBackupNames, otherFilesAreNotRead)
{
    for (const char* name : {"", "Game.sav", "Game.sav.bak", "Game.sav.20261119-114707.bak (1)", "Game.sav.20261119-114707 (1).bak",
             "Game.sav.2026111-114707.bak", "Game.sav.20261119114707.bak", "Game.sav.20261119-114707.tmp", "Game.sav.20261119-114707.bak.tmp",
             "Game.sav.2026111a-114707.bak"})
        CHECK_NONE(ParseBackupTime("Game.sav", name));
}

TEST(SaveBackupNames, aLongNameHasAShortOneOfItsOwn)
{
    const std::string name = std::string(39, 'a') + "\xc3\xa9 (Europe).sav", other = std::string(39, 'a') + "\xc3\xa9 (Japan).sav";
    // not cut in the middle of a character
    CHECK(ShortSaveName(name).starts_with(std::string(39, 'a') + "~") && ShortSaveName(name).ends_with(".sav") && ShortSaveName(name).size() == 39 + 13);
    CHECK(ShortSaveName(name) != ShortSaveName(other) && ShortSaveName(name) == ShortSaveName(name));
    const BackupTime time {2026, 11, 19, 11, 47, 7};
    CHECK(ParseBackupTime(BackupName(name, time)) == time && !ParseBackupTime("a.bak") && !ParseBackupTime(".20261119-114707.bak"));
}

TEST(SaveBackupNames, impossibleDatesAreNotRead)
{
    for (const char* name : {"Game.sav.20261131-114707.bak", "Game.sav.20261119-254707.bak", "Game.sav.20270229-000000.bak",
             "Game.sav.20261119-116007.bak"})
        CHECK_NONE(ParseBackupTime("Game.sav", name));
    CHECK(ParseBackupTime("Game.sav", "Game.sav.20280229-000000.bak").has_value());
}

TEST(SaveBackupNames, theOldestBeyondTheCountArePruned)
{
    Names newestFirst {"g", "f", "e", "d", "c", "b", "a"};
    CHECK((BackupsToPrune(newestFirst, 3, {}) == Names {"d", "c", "b", "a"}));
    CHECK((BackupsToPrune(newestFirst, 5, {}) == Names {"b", "a"}));
    CHECK(BackupsToPrune(newestFirst, 10, {}).empty());
    CHECK(BackupsToPrune({}, 3, {}).empty());
}

TEST(SaveBackupNames, aCountBelowThreeKeepsThree)
{
    for (int keep : {2, 1, 0, -5})
        CHECK((BackupsToPrune({"e", "d", "c", "b", "a"}, keep, {}) == Names {"b", "a"}));
}

TEST(SaveBackupNames, aKeptBackupIsNeverPruned)
{
    CHECK((BackupsToPrune({"e", "d", "c", "b", "a"}, 3, {"a"}) == Names {"b"}));
    CHECK((BackupsToPrune({"d", "c", "b", "a"}, 3, {"d"}) == Names {"a"}));
    CHECK((BackupsToPrune({"e", "d", "c", "new", "b", "a"}, 3, {"", "new"}) == Names {"b", "a"}));
}

TEST(SaveBackupNames, theTextsAreForPeople)
{
    CHECK(BackupTimeText(TIME) == "Nov 19, 2026, 11:47:07 AM");
    CHECK(BackupTimeText({2026, 1, 2, 0, 4, 5}) == "Jan 2, 2026, 12:04:05 AM");
    CHECK(BackupTimeText({2026, 12, 31, 13, 0, 0}) == "Dec 31, 2026, 1:00:00 PM");
    CHECK(BackupSizeText(512 * 1024) == "512 KB");
    CHECK(BackupSizeText(1) == "1 KB");
}

TEST(SaveBackupNames, theTimeNowIsAValidOne)
{
    BackupTime now = LocalBackupTime();
    CHECK(ParseBackupTime("Game.sav", BackupName("Game.sav", now)) == now);
}
