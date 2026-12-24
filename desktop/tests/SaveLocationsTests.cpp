// The save folder's settings, and what a search finds on trees of files that must all be the same afterwards (src/SaveLocations.h, src/SaveSearch.h)
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "FolderProbe.h"
#include "LibraryDb.h"
#include "SaveSearch.h"
#include "SaveSlots.h"
#include "SaveTree.h"
#include "Settings.h"
#include "Test.h"
#include "sqlite/sqlite3.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

using States = SaveSettings::StateLocation;
using Status = OtherGame::Status;

// a search with saves/ as the save folder, which must not change a thing
struct SearchTree : SaveTree
{
    SearchTree()
    {
        Query.Rom = Rom;
        Query.ProfileDir = Profile;
        Query.Settings.IsBesideRom = false;
        Query.Settings.Folder = {Saves, PlaceInFileSystem(Saves)};
    }

    SaveSearch Find()
    {
        auto before = Files();
        SaveSearch search = SearchSaves(Query, Probe);
        if (Files() != before)
            Fail(__FILE__, __LINE__, "the search changed the files");
        return search;
    }

    // the files found, with their state's number
    std::vector<std::string> Found()
    {
        std::vector<std::string> found;
        for (const FoundSave& save : Find().Saves)
            found.push_back(fs::path(save.Id.File).lexically_relative(Root).native() + ":" + std::to_string((int)save.State));
        return found;
    }

    std::vector<fs::path> StateFoldersFound() { return DecideStates(Find()).Folders; }

    FolderProbe Probe;
    SaveQuery Query;
};

using Found = std::vector<std::string>;

}

TEST(SaveSearch, withoutASaveFolderTheSaveIsBesideTheRomUnseen)
{
    SearchTree tree;
    tree.Query.Settings = {};
    SaveTree::Write(tree.InFolder, "folder");
    SaveSearch search = tree.Find();
    CHECK(!IsTouched(tree.Query) && !search.IsTouched && search.Saves.size() == 1 && search.Saves[0].Id.File == tree.Beside && search.Others.empty());
    CHECK(tree.Probe.RunningThreads() == 0);
    tree.Query.Rom = "/melonade-test-none/a.b/Game.1.nds";
    CHECK(tree.Find().Saves[0].Id.File == "/melonade-test-none/a.b/Game.1.sav");
    tree.Query.Rom = "Game";
    CHECK(tree.Find().Saves[0].Id.File == "Game.sav");
    CHECK(tree.Find().States[0].Folder == ".");
}

TEST(SaveSearch, everyPlaceIsLookedInOnceInItsOrder)
{
    SearchTree tree;
    fs::create_directory_symlink(tree.Saves, tree.Root / "link");
    fs::create_directory(tree.Root / "older");
    tree.Query.Settings.Earlier = {{tree.Saves / "", ""}, {tree.Root / "link", ""}, {tree.Roms, ""}, {tree.Root / "older", ""}, {tree.Root / "gone", ""}};
    CHECK((tree.Found() == Found {"saves/Game.sav:1", "roms/Game.sav:1", "older/Game.sav:1", "gone/Game.sav:0"}));
    tree.Query.Settings.IsBesideRom = true;
    SaveTree::Write(tree.InFolder, "folder");
    SaveTree::Write(tree.Beside, "");
    CHECK((tree.Found() == Found {"roms/Game.sav:2", "saves/Game.sav:3", "older/Game.sav:1", "gone/Game.sav:0"}));
    CHECK(tree.Find().RomSize == 3 && tree.Find().RomTime > 0 && tree.Find().Saves[1].Content.Size == 6);
}

TEST(SaveSearch, theRomsOwnFolderAsTheSaveFolderIsBesideTheRom)
{
    SearchTree tree;
    fs::create_directory_symlink(tree.Roms, tree.Root / "link");
    for (const fs::path& folder : {tree.Roms, tree.Root / "link"})
    {
        tree.Query.Settings.Folder = {folder, ""};
        SaveSearch search = tree.Find();
        CHECK(search.Saves.size() == 1 && search.Saves[0].Id.File == tree.Beside && search.Saves[0].Where == SavePlace::Beside);
        CHECK(DecideStates(search).Folders == std::vector {tree.Roms});
    }
}

TEST(SaveSearch, aFolderThatCantBeUsedIsUnreachable)
{
    SearchTree tree;
    SaveTree::Write(tree.InFolder, "folder");
    fs::create_directory_symlink(tree.Root / "gone", tree.Root / "link");
    for (const SaveFolder& folder : {SaveFolder {tree.Root / "gone", ""}, {tree.Rom, ""}, {tree.Root / "link", ""}, {tree.Saves, "."}})
    {
        tree.Query.Settings.Folder = folder;
        SaveSearch search = tree.Find();
        CHECK(search.Saves[0].State == SaveState::Unreachable && !search.Saves[0].Problem.empty());
        CHECK(DecideSave(search, std::nullopt, std::nullopt).What == SaveDecision::Kind::Refuse);
    }
    CHECK(!fs::exists(tree.Root / "gone"));
    tree.Query.Settings.Folder = {tree.Saves, ""};
    for (fs::perms perms : {fs::perms::none, fs::perms::owner_write | fs::perms::owner_exec, fs::perms::owner_read})
    {
        tree.Lock(tree.Saves, perms);
        CHECK(SearchSaves(tree.Query, tree.Probe).Saves[0].State == SaveState::Unreachable);
    }
}

TEST(SaveSearch, aSaveThatCantBeReadIsUnreachable)
{
    for (int kind = 0; kind < 3; kind++)
    {
        SearchTree tree;
        if (kind == 0)
            fs::create_directory(tree.InFolder);
        else if (kind == 1)
            fs::create_symlink(tree.Root / "gone.sav", tree.InFolder);
        else
        {
            SaveTree::Write(tree.InFolder, "data");
            tree.Lock(tree.InFolder, fs::perms::none);
        }
        SaveSearch search = SearchSaves(tree.Query, tree.Probe);
        CHECK(search.Saves[0].State == SaveState::Unreachable);
        CHECK(DecideSave(search, std::nullopt, std::nullopt).What == SaveDecision::Kind::Refuse);
    }
}

TEST(SaveSearch, aReadOnlyFolderKeepsItsSavesAndTakesNoNewOne)
{
    SearchTree tree;
    SaveTree::Write(tree.InFolder, "folder");
    tree.Lock(tree.Saves, fs::perms::owner_read | fs::perms::owner_exec);
    CHECK((tree.Found() == Found {"saves/Game.sav:3", "roms/Game.sav:1"}));
    CHECK(!MakeNewSave(tree.Saves / "Other.sav") && !fs::exists(tree.Saves / "Other.sav"));
}

TEST(SaveSearch, aLinkedSaveIsOneAndEqualSavesHaveOneHash)
{
    SearchTree tree;
    SaveTree::Write(tree.InFolder, "folder");
    fs::create_symlink(tree.InFolder, tree.Beside);
    CHECK((tree.Found() == Found {"saves/Game.sav:3"}));
    fs::remove(tree.Beside);
    SaveTree::Write(tree.Beside, "folder");
    SaveSearch search = tree.Find();
    CHECK(search.Saves.size() == 2 && search.Saves[0].Content == search.Saves[1].Content);
    SaveTree::Write(tree.Beside, "foldes");
    CHECK(tree.Find().Saves[0].Content != tree.Find().Saves[1].Content);
}

TEST(SaveSearch, otherCapitalsAreFoundAsSaves)
{
    SearchTree tree;
    SaveTree::Write(tree.Saves / "GAME.SAV", "folder");
    SaveTree::Write(tree.Saves / "game.sav", "");
    SaveTree::Write(tree.Roms / "Game.SAV", "beside");
    CHECK((tree.Found() == Found {"saves/Game.sav:1", "saves/GAME.SAV:3", "roms/Game.sav:1", "roms/Game.SAV:3"}));
    CHECK(tree.Find().Saves[1].IsOtherSpelling);
    CHECK(DecideSave(tree.Find(), std::nullopt, std::nullopt).What == SaveDecision::Kind::Ask);
    // beside the ROM they can be those of another ROM there
    SaveTree::Write(tree.Roms / "gAME.sav", "of gAME.zip");
    SaveTree::Write(tree.Roms / "gAME.zip", "rom");
    CHECK(tree.Find().Saves.size() == 4);
}

TEST(SaveSearch, namesThatArentAsciiOrVeryLongWork)
{
    SearchTree tree;
    std::string name = "\xe3\x83\x9d\xe3\x82\xb1 \xf0\x9f\x98\x80";
    tree.Query.Rom = tree.Roms / (name + ".nds");
    SaveTree::Write(tree.Query.Rom, "rom");
    SaveTree::Write(tree.Saves / (name + ".sav"), "data");
    CHECK(tree.Find().Saves[0].State == SaveState::Data);
    tree.Query.Rom = tree.Roms / (std::string(251, 'a') + ".nds");
    SaveTree::Write(tree.Query.Rom, "rom");
    CHECK(tree.Find().Saves[0].State == SaveState::Nothing && MakeNewSave(tree.Find().Saves[0].Id.File));
    // one byte too long for a file name, and a folder that makes the path too long
    tree.Query.Rom = tree.Roms / (std::string(252, 'a') + ".7z");
    SaveTree::Write(tree.Query.Rom, "rom");
    CHECK(tree.Find().Saves[0].State == SaveState::Unreachable);
    tree.Query.Rom = tree.Rom;
    for (int i = 0; i < 20; i++)
        tree.Query.Settings.Folder.Path /= std::string(250, 'b');
    CHECK(tree.Find().Saves[0].State == SaveState::Unreachable);
}

TEST(SaveSearch, emptyAndMissingSavesTellOfTheirBackups)
{
    SearchTree tree;
    SaveTree::Write(tree.Saves / "save-backups" / "Game.sav.20261223-100000.bak", "backup");
    SaveTree::Write(tree.Roms / "save-backups" / "Game.sav.20261223-100000.bak", "");
    SaveTree::Write(tree.Roms / "save-backups" / "Other.sav.20261223-100000.bak", "backup");
    CHECK(tree.Find().Saves[0].HasBackups && !tree.Find().Saves[1].HasBackups);
    SaveTree::Write(tree.InFolder, "");
    CHECK(tree.Find().Saves[0].HasBackups && tree.Find().Saves[0].State == SaveState::Empty);
}

TEST(SaveSearch, theLastSaveIsFoundWhereverItIs)
{
    SearchTree tree;
    SaveRecord own;
    own.Used = {(tree.Root / "lost" / "Game.sav").native(), ""};
    own.HadData = true;
    tree.Query.Own = own;
    SaveTree::Write(tree.Root / "lost" / "Game.sav", "data");
    CHECK((tree.Found() == Found {"saves/Game.sav:1", "roms/Game.sav:1", "lost/Game.sav:3"}));
    // also with the settings lost, and with other capitals when it's empty, deleted or away
    tree.Query.Settings = {};
    CHECK(IsTouched(tree.Query) && (tree.Found() == Found {"roms/Game.sav:1", "lost/Game.sav:3"}));
    tree.Query.Own->Used.File = (tree.Root / "lost" / "GAME.sav").native();
    fs::rename(tree.Root / "lost" / "Game.sav", tree.Root / "lost" / "GAME.sav");
    auto reason = [&] { return DecideSave(tree.Find(), tree.Query.Own, std::nullopt).Reason; };
    CHECK(reason() == AskReason::None);
    SaveTree::Write(tree.Root / "lost" / "GAME.sav", "");
    CHECK(reason() == AskReason::LastEmpty);
    fs::remove(tree.Root / "lost" / "GAME.sav");
    CHECK(reason() == AskReason::LastGone);
    fs::remove(tree.Root / "lost");
    CHECK(reason() == AskReason::LastAway);
}

TEST(SaveSearch, aMovedRomsLastFolderIsLookedInToo)
{
    SearchTree tree;
    tree.Query.Settings.Folder = {};
    tree.Query.Settings.Earlier = {{tree.Saves, ""}};
    SaveRecord old;
    old.Used = {(tree.Root / "before" / "Game.sav").native(), ""};
    old.HadData = true;
    SaveTree::Write(old.Used.File, "data");
    int64_t time = SaveFiles::TimeOf(tree.Rom);
    tree.Query.Namesakes = {{(tree.Root / "before" / "Game.nds").native(), 3, time, old}};
    SaveSearch search = tree.Find();
    CHECK(search.Saves.size() == 3 && DecideSave(search, std::nullopt, std::nullopt).Save == 2);
    // of a game that isn't this one, its folder is no business of this start
    tree.Query.Namesakes[0].RomSize = 4;
    CHECK(tree.Find().Saves.size() == 2);
}

TEST(SaveSearch, otherGamesAreThereGoneOrThisOneMoved)
{
    SearchTree tree;
    SaveTree::Write(tree.Root / "more" / "Game.zip", "other");
    fs::create_hard_link(tree.Rom, tree.Roms / "Game.dsi");
    int64_t time = SaveFiles::TimeOf(tree.Rom);
    tree.Query.Namesakes = {{(tree.Root / "more" / "Game.zip").native(), 5, time, std::nullopt}, {(tree.Roms / "Game.dsi").native(), 3, time, std::nullopt},
        {(tree.Root / "old" / "Game.nds").native(), 3, time, std::nullopt}, {(tree.Root / "old" / "Game.7z").native(), 4, time, std::nullopt},
        {"/run/media/nobody-here/Game.nds", 3, time, std::nullopt}};
    std::vector<Status> states;
    for (const OtherGame& other : tree.Find().Others)
        states.push_back(other.State);
    CHECK((states == std::vector {Status::There, Status::Moved, Status::Moved, Status::Gone, Status::There}));
}

TEST(SaveLocations, aMissingRomIsOnAMissingDriveOnlyWhereDrivesAre)
{
    SaveTree tree;
    fs::path table = tree.Root / "fstab", mount = tree.Root / "disk";
    fs::create_directory(mount);
    SaveTree::Write(table, "# UUID=1 " + tree.Roms.native() + " ext4\nUUID=2 " + mount.native() + " ext4 defaults 0 0\nUUID=3 / ext4\n");
    CHECK(IsOnMissingDrive(mount / "ds" / "Game.nds", table.c_str()));
    CHECK(IsOnMissingDrive(mount / "Game.nds", table.c_str()));
    // moved out of a folder, also when it's empty now
    CHECK(!IsOnMissingDrive(tree.Roms / "ds" / "Game.nds", table.c_str()));
    CHECK(!IsOnMissingDrive(tree.Root / "old" / "Game.nds", table.c_str()));
    for (const char* file : {"/run/media/nobody-here/SD/Game.nds", "/media/none-here/Game.nds", "/mnt/none-here/ds/Game.nds"})
        CHECK(IsOnMissingDrive(file, table.c_str()));
}

TEST(SaveLocations, aWindowsPathsDriveIsItsRootOrItsShare)
{
    CHECK(SaveFiles::DriveOf("E:\\roms\\Game.nds") == "E:\\");
    CHECK(SaveFiles::DriveOf("\\\\server\\share\\roms\\Game.nds") == "\\\\server\\share\\");
    CHECK(SaveFiles::DriveOf("//server/share/Game.nds") == "//server/share/");
    CHECK(SaveFiles::DriveOf("\\\\server\\share") == "\\\\server\\share\\");
}

TEST(SaveSearch, statesAreStillListedAfterTheirLocationChanged)
{
    SearchTree tree;
    using Folders = std::vector<fs::path>;
    const fs::path internal = tree.Profile / "savestates", older = tree.Root / "older";
    CHECK(tree.StateFoldersFound() == Folders {tree.Saves} && DecideStates(tree.Find()).IsSaveFolder);
    SaveTree::Write(tree.Roms / "Game.ml0", "rom 0");
    SaveTree::Write(internal / "Game.ml8", "internal 8");
    SaveTree::Write(older / "Game.ml5", "older 5");
    tree.Query.Settings.Earlier = {{older, ""}};
    // another game's and an empty one
    SaveTree::Write(tree.Saves / "Game 2.ml1", "other");
    SaveTree::Write(tree.Saves / "Game.ml0", "");
    CHECK((tree.StateFoldersFound() == Folders {tree.Saves, tree.Roms, internal, older}));
    tree.Query.Settings.States = States::RomFolder;
    CHECK((tree.StateFoldersFound() == Folders {tree.Roms, internal, older}));
    tree.Query.Settings.States = States::Internal;
    CHECK((tree.StateFoldersFound() == Folders {internal, tree.Roms, older}));
    tree.Query.Settings = {};
    CHECK((tree.StateFoldersFound() == Folders {tree.Roms, internal}));
    tree.Query.Settings.States = States::Internal;
    CHECK((tree.StateFoldersFound() == Folders {internal, tree.Roms}));
}

TEST(SaveLocations, theSettingsAreTheAppsOnes)
{
    Settings settings;
    SaveSettings read = SaveSettings::Read(settings);
    CHECK(read.IsBesideRom && read.Folder.Path.empty() && read.States == States::SaveFolder);
    settings.Override("use_rom_dir", picojson::value(false));
    settings.Override("sram_dir", picojson::value("/saves"));
    settings.Override("save_state_location", picojson::value("internal_dir"));
    read = SaveSettings::Read(settings);
    CHECK(!read.IsBesideRom && read.Folder.Path == "/saves" && read.States == States::Internal && read.Folder.Place.empty());
    // the app's kind of value, and a place that's this folder's or another's
    settings.Override("sram_dir", picojson::value(picojson::array {picojson::value("/saves")}));
    settings.Override("save_state_location", picojson::value("rom_dir"));
    settings.Override(SAVE_FOLDER_PLACE_KEY, picojson::value(picojson::array {picojson::value("/saves"), picojson::value("in/it")}));
    read = SaveSettings::Read(settings);
    CHECK(read.Folder.Path == "/saves" && read.States == States::RomFolder && read.Folder.Place == "in/it");
    settings.Override("sram_dir", picojson::value("/others"));
    CHECK(SaveSettings::Read(settings).Folder.Place.empty());
}

TEST(SaveLocations, aFolderThatIsReplacedIsRemembered)
{
    SaveTree tree;
    Settings settings;
    CHECK(settings.Load(tree.Profile));
    auto pick = [&](const std::string& folder)
    {
        RememberSaveFolder(settings, folder);
        settings.Set("sram_dir", picojson::value(folder));
    };
    auto read = [&] { return SaveSettings::Read(settings); };
    std::string a = tree.Saves.native(), b = (tree.Root / "b").native();
    fs::create_directory(b);
    pick(a);
    CHECK(read().Earlier.empty() && read().Folder.Place == PlaceInFileSystem(a));
    pick(a + "/");
    CHECK(read().Earlier.empty() && read().Folder.Place == PlaceInFileSystem(a));
    pick(b);
    CHECK(read().Earlier.size() == 1 && IsSameFolder(read().Earlier[0], {a, ""}) && read().Earlier[0].Place == PlaceInFileSystem(a));
    pick(a);
    CHECK(read().Earlier.size() == 1 && read().Earlier[0].Path == b);
    pick("");
    CHECK(read().Earlier.size() == 2 && read().Folder.Path.empty());
    // none is dropped, however many there are
    for (int i = 0; i < 40; i++)
        pick((tree.Root / std::to_string(i)).native());
    CHECK(read().Earlier.size() == 41 && read().Earlier[0].Path.filename() == "38");
    Settings again;
    CHECK(again.Load(tree.Profile) && SaveSettings::Read(again).Earlier.size() == 41);
    // a value of another kind is none
    settings.Set(EARLIER_SAVE_FOLDERS_KEY, picojson::value(picojson::array {picojson::value("/x"), picojson::value(picojson::array())}));
    CHECK(read().Earlier.empty());
}

TEST(SaveLocations, theSamePathWhileItsDriveIsAwayIsAnotherFolder)
{
    SaveTree tree;
    Settings settings;
    CHECK(settings.Load(tree.Profile));
    std::string s = tree.Saves.native();
    settings.Set("sram_dir", picojson::value(s));
    settings.Set(SAVE_FOLDER_PLACE_KEY, picojson::value(picojson::array {picojson::value(s), picojson::value(".")}));
    RememberSaveFolder(settings, s);
    SaveSettings read = SaveSettings::Read(settings);
    CHECK(read.Folder.Place == PlaceInFileSystem(s) && read.Earlier.size() == 1 && read.Earlier[0].Path == s && read.Earlier[0].Place == ".");
    // picked while it can't be looked at, it's still the same one
    fs::remove(tree.Saves);
    RememberSaveFolder(settings, s);
    CHECK(SaveSettings::Read(settings).Folder.Place == read.Folder.Place && SaveSettings::Read(settings).Earlier.size() == 1);
}

TEST(SaveLocations, aRunsOwnFolderIsNotStored)
{
    SaveTree tree;
    Settings settings;
    CHECK(settings.Load(tree.Profile));
    settings.Override("sram_dir", picojson::value(tree.Saves.native()));
    RememberSaveFolder(settings, tree.Roms.native());
    CHECK(SaveSettings::Read(settings).Earlier.size() == 1);
    CHECK(!settings.FindStored(EARLIER_SAVE_FOLDERS_KEY) && !settings.FindStored(SAVE_FOLDER_PLACE_KEY));
}

TEST(SaveLocations, aNewSaveNeverReplacesAFile)
{
    SaveTree tree;
    CHECK(MakeNewSave(tree.InFolder) && fs::file_size(tree.InFolder) == 0);
    SaveTree::Write(tree.InFolder, "saved meanwhile");
    auto before = tree.Files();
    CHECK(!MakeNewSave(tree.InFolder) && tree.Files() == before);
}

TEST(SaveRecords, theyAreKeptWithoutASchemaVersion)
{
    SaveTree tree;
    int version = 0;
    std::map<std::string, SaveRecord> records;
    {
        LibraryDb db;
        CHECK(db.Open(tree.Profile / "library.db"));
        version = db.SchemaVersion();
        // nothing is made by reading
        CHECK(db.LoadSaveRecords(records) && records.empty());
        SaveRecord record;
        record.Used = {"/S/Pok\xc3\xa9mon \"1\".sav", "."};
        record.Left = {512, 18446744073709551615ull};
        record.Known = {{{"/a.sav", ""}, {1, 2}}, {{"/b.sav", "b"}, {3, 4}}};
        record.Told = "told";
        record.RomSize = 7;
        record.RomTime = 8;
        CHECK(db.StoreSaveRecord("/roms/G.nds", record));
        record.HadData = true;
        CHECK(db.StoreSaveRecord("/roms/G.nds", record) && db.StoreSaveRecord("/roms/g.nds", record));
    }
    LibraryDb db;
    CHECK(db.Open(tree.Profile / "library.db") && db.SchemaVersion() == version);
    CHECK(db.LoadSaveRecords(records) && records.size() == 2);
    const SaveRecord& record = records["/roms/G.nds"];
    CHECK(record.Used.File == "/S/Pok\xc3\xa9mon \"1\".sav" && record.Used.Place == "." && record.HadData && record.Told == "told");
    CHECK((record.Left == SaveContent {512, 18446744073709551615ull}) && record.RomSize == 7 && record.RomTime == 8);
    CHECK(record.Known.size() == 2 && record.Known[1].Id.File == "/b.sav" && (record.Known[1].Content == SaveContent {3, 4}));
    records.clear();
    CHECK(db.DeleteSaveRecords({"/roms/G.nds"}) && db.LoadSaveRecords(records) && records.size() == 1);
}

TEST(SaveRecords, aDamagedTableIsSetAsideOnce)
{
    SaveTree tree;
    std::map<std::string, SaveRecord> records;
    sqlite3* raw = nullptr;
    LibraryDb db;
    CHECK(db.Open(tree.Profile / "library.db"));
    CHECK(sqlite3_open((tree.Profile / "library.db").c_str(), &raw) == SQLITE_OK
        && sqlite3_exec(raw, "CREATE TABLE game_saves (what TEXT)", nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(raw);
    CHECK(!db.LoadSaveRecords(records) && db.SetSaveRecordsAside());
    CHECK(db.LoadSaveRecords(records) && records.empty());
    SaveRecord record;
    record.Used.File = "/a.sav";
    CHECK(db.StoreSaveRecord("/a.nds", record) && db.LoadSaveRecords(records) && records.size() == 1);
}

TEST(SaveLocations, saveNamesAreComparedWithoutExtensionAndCase)
{
    CHECK(SharesSaveName("/a/Game.nds", "/b/Game.zip"));
    CHECK(SharesSaveName("/a/GAME.nds", "game.7z"));
    CHECK(SharesSaveName("/a.b/Game", "/b/Game.nds"));
    CHECK(!SharesSaveName("/a/Game.nds", "/a/Game 2.nds"));
    CHECK(!SharesSaveName("/a/Game.1.nds", "/a/Game.2.nds"));
    CHECK(SharesSaveName("/a/Pok\xc3\xa9mon.nds", "/b/Pok\xc3\xa9mon.nds"));
    CHECK(!SharesSaveName("/a/\xe3\x83\x9d.nds", "/a/\xe3\x82\xbc.nds"));
}

TEST(SaveSlots, eachSlotIsInTheFirstFolderThatHasIt)
{
    SaveTree tree;
    fs::path internal = tree.Profile / "savestates";
    SaveTree::Write(tree.Roms / "Game.ml0", "rom 0");
    SaveTree::Write(tree.Roms / "Game.ml3", "rom 3");
    SaveTree::Write(internal / "Game.ml3", "internal 3");
    SaveTree::Write(internal / "Game.ml8", "internal 8");
    SaveTree::Write(tree.Saves / "Game.ml0", "folder 0");
    SaveTree::Write(tree.Saves / "Game.ml8", "");
    auto before = tree.Files();
    SaveSlots slots;
    slots.SetGame(tree.Rom, tree.Saves, tree.Profile, {tree.Roms, internal});
    CHECK(slots.StatePath(0) == tree.Saves / "Game.ml0");
    CHECK(slots.StatePath(3) == tree.Roms / "Game.ml3");
    CHECK(slots.StatePath(8) == internal / "Game.ml8");
    CHECK(slots.StatePath(5) == tree.Saves / "Game.ml5");
    std::vector<SaveSlots::Slot> listed = slots.List();
    for (int slot = 0; slot < SaveSlots::kCount; slot++)
        CHECK(listed[slot].Exists == (slot == 0 || slot == 3 || slot == 8));
    // a folder that's away isn't looked at
    slots.SetAway(tree.Roms, true);
    CHECK(slots.StatePath(3) == internal / "Game.ml3" && !slots.IsAway(3));
    slots.SetAway(tree.Saves, true);
    CHECK(slots.IsAway(5) && !slots.List()[5].Exists);
    slots.SetAway(tree.Saves, false);
    slots.SetAway(tree.Roms, false);
    // a new state in the configured folder is that slot's from then on
    CHECK(tree.Files() == before);
    SaveTree::Write(tree.Saves / "Game.ml3", "folder 3");
    CHECK(slots.StatePath(3) == tree.Saves / "Game.ml3");
}

TEST(SaveSlots, theirPicturesStayWithTheirFolder)
{
    SaveTree tree;
    SaveSlots before, after;
    before.SetGame(tree.Rom, {}, tree.Profile);
    CHECK(before.StatePath(3) == tree.Roms / "Game.ml3");
    after.SetGame(tree.Rom, tree.Saves, tree.Profile, {tree.Roms});
    CHECK(before.ScreenshotPath(3) != after.ScreenshotPath(3));
    SaveTree::Write(tree.Roms / "Game.ml3", "rom 3");
    CHECK(before.ScreenshotPath(3) == after.ScreenshotPath(3));
    CHECK(before.ScreenshotPath(4) != after.ScreenshotPath(4));
}

}
