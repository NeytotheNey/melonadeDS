// Where saves and savestates are found, on trees of files that must all be the same afterwards (src/SaveLocations.h, src/SaveSlots.h)
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "SaveLocations.h"
#include "SaveSlots.h"
#include "Settings.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

using States = SaveSettings::StateLocation;

// roms/, saves/ and profile/ in a folder of its own, removed at the end
struct Tree
{
    Tree()
    {
        std::error_code error;
        fs::remove_all(Root, error);
        for (const fs::path& folder : {Roms, Saves, Profile})
            fs::create_directories(folder, error);
        Write(Rom, "rom");
        Query.Rom = Rom;
        Query.Settings.IsBesideRom = false;
        Query.Settings.Folder = Saves;
    }

    ~Tree()
    {
        std::error_code error;
        for (const fs::path& locked : Locked)
            fs::permissions(locked, fs::perms::owner_all, error);
        fs::remove_all(Root, error);
    }

    static void Write(const fs::path& file, const std::string& text)
    {
        std::error_code error;
        fs::create_directories(file.parent_path(), error);
        std::ofstream(file, std::ios::binary) << text;
    }

    void Lock(const fs::path& path, fs::perms perms)
    {
        Locked.push_back(path);
        fs::permissions(path, perms);
    }

    // every path with its file's bytes, or what else it is
    std::map<std::string, std::string> Files() const
    {
        std::map<std::string, std::string> files;
        std::error_code error;
        for (fs::recursive_directory_iterator it(Root, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error))
        {
            std::ifstream in(it->path(), std::ios::binary);
            bool isFile = it->is_regular_file(error);
            files[it->path().native()] = isFile ? "=" + std::string(std::istreambuf_iterator<char>(in), {}) : it->is_symlink(error) ? "link" : "other";
        }
        return files;
    }

    // FindSave, which must not change a thing
    SaveLocation Find()
    {
        auto before = Files();
        SaveLocation save = FindSave(Query);
        if (Files() != before)
            Fail(__FILE__, __LINE__, "FindSave changed the files");
        return save;
    }

    StateFolders FindStateFolders()
    {
        auto before = Files();
        StateFolders states = FindStates(Query, Profile);
        if (Files() != before)
            Fail(__FILE__, __LINE__, "FindStates changed the files");
        return states;
    }

    bool IsRefused()
    {
        SaveLocation save = Find();
        return !save.Error.empty() && save.File.empty() && !save.Log.empty();
    }

    const fs::path Root = fs::temp_directory_path() / "melonade-tests-save-locations";
    const fs::path Roms = Root / "roms", Saves = Root / "saves", Profile = Root / "profile";
    const fs::path Rom = Roms / "Game.nds", Beside = Roms / "Game.sav", InFolder = Saves / "Game.sav";
    SaveQuery Query;
    std::vector<fs::path> Locked;
};

}

TEST(SaveLocations, withoutAFolderTheSaveIsBesideTheRomUnseen)
{
    Tree tree;
    Tree::Write(tree.InFolder, "folder");
    for (bool isBesideRom : {true, false})
    {
        tree.Query.Settings = {};
        tree.Query.Settings.IsBesideRom = isBesideRom;
        SaveLocation save = tree.Find();
        CHECK(save.File == tree.Beside && save.Places.size() == 1);
        CHECK(!save.IsNew && save.Error.empty() && save.Notice.empty() && save.Log.empty());
    }
    tree.Query.Rom = "/melonade-test-none/a.b/Game.1.nds";
    CHECK(tree.Find().File == "/melonade-test-none/a.b/Game.1.sav");
    tree.Query.Rom = "Game";
    CHECK(tree.Find().File == "Game.sav");
}

TEST(SaveLocations, theSettingsAreTheAppsOnes)
{
    Settings settings;
    SaveSettings read = SaveSettings::Read(settings);
    CHECK(read.IsBesideRom && read.Folder.empty() && read.States == States::SaveFolder);
    settings.Override("use_rom_dir", picojson::value(false));
    settings.Override("sram_dir", picojson::value("/saves"));
    settings.Override("save_state_location", picojson::value("internal_dir"));
    read = SaveSettings::Read(settings);
    CHECK(!read.IsBesideRom && read.Folder == "/saves" && read.States == States::Internal && read.FolderPlace.empty());
    // the app's kind of value, and a place that's this folder's or another's
    settings.Override("sram_dir", picojson::value(picojson::array {picojson::value("/saves")}));
    settings.Override("save_state_location", picojson::value("rom_dir"));
    settings.Override(SAVE_FOLDER_PLACE_KEY, picojson::value(picojson::array {picojson::value("/saves"), picojson::value("in/it")}));
    read = SaveSettings::Read(settings);
    CHECK(read.Folder == "/saves" && read.States == States::RomFolder && read.FolderPlace == "in/it");
    settings.Override("sram_dir", picojson::value("/others"));
    settings.Override("save_state_location", picojson::value("what"));
    read = SaveSettings::Read(settings);
    CHECK(read.States == States::SaveFolder && read.FolderPlace.empty());
}

TEST(SaveLocations, theFoldersSaveWinsAndTheOtherIsTold)
{
    Tree tree;
    Tree::Write(tree.InFolder, "folder");
    SaveLocation save = tree.Find();
    CHECK(save.File == tree.InFolder && !save.IsNew && save.Notice.empty() && save.Log.empty());
    Tree::Write(tree.Beside, "beside");
    save = tree.Find();
    CHECK(save.File == tree.InFolder && !save.Notice.empty());
    CHECK(save.Log.find(tree.Beside.native()) != std::string::npos);
}

TEST(SaveLocations, aSaveBesideTheRomIsUsedWhereItIs)
{
    Tree tree;
    Tree::Write(tree.Beside, "beside");
    SaveLocation save = tree.Find();
    CHECK(save.File == tree.Beside && !save.IsNew && !save.Notice.empty() && !save.Log.empty());
}

TEST(SaveLocations, onlyAGameWithNoSaveGetsANewOneInTheFolder)
{
    Tree tree;
    SaveLocation save = tree.Find();
    CHECK(save.File == tree.InFolder && save.IsNew && !save.Notice.empty() && !save.Log.empty());
    CHECK(MakeNewSave(save.File));
    CHECK(fs::file_size(tree.InFolder) == 0);
    // never over something that's there by now
    Tree::Write(tree.InFolder, "saved meanwhile");
    auto before = tree.Files();
    CHECK(!MakeNewSave(tree.InFolder));
    CHECK(tree.Files() == before);
}

TEST(SaveLocations, anEmptySaveIsNoSave)
{
    Tree tree;
    Tree::Write(tree.InFolder, "");
    CHECK(tree.Find().File == tree.InFolder && tree.Find().IsNew);
    Tree::Write(tree.Beside, "beside");
    CHECK(tree.Find().File == tree.Beside && !tree.Find().IsNew);
    Tree::Write(tree.Beside, "");
    CHECK(tree.Find().File == tree.InFolder && tree.Find().IsNew);
    Tree::Write(tree.InFolder, "folder");
    SaveLocation save = tree.Find();
    CHECK(save.File == tree.InFolder && !save.IsNew && save.Notice.empty());
}

TEST(SaveLocations, aFolderThatIsntThereRefusesTheGame)
{
    Tree tree;
    Tree::Write(tree.Beside, "beside");
    tree.Query.Settings.Folder = tree.Root / "gone" / "saves";
    CHECK(tree.IsRefused());
    CHECK(!fs::exists(tree.Root / "gone"));
    // a file, and a link to nothing
    tree.Query.Settings.Folder = tree.Rom;
    CHECK(tree.IsRefused());
    fs::create_directory_symlink(tree.Root / "gone", tree.Root / "link");
    tree.Query.Settings.Folder = tree.Root / "link";
    CHECK(tree.IsRefused());
    CHECK(tree.FindStateFolders().Folders.empty() && !tree.FindStateFolders().Error.empty());
}

TEST(SaveLocations, aFolderThatCantBeReadRefusesTheGame)
{
    Tree tree;
    Tree::Write(tree.InFolder, "folder");
    Tree::Write(tree.Beside, "beside");
    for (fs::perms perms : {fs::perms::none, fs::perms::owner_write | fs::perms::owner_exec, fs::perms::owner_read})
    {
        tree.Lock(tree.Saves, perms);
        SaveLocation save = FindSave(tree.Query);
        CHECK(!save.Error.empty() && save.File.empty());
    }
}

TEST(SaveLocations, aReadOnlyFolderKeepsItsSavesAndTakesNoNewOne)
{
    Tree tree;
    Tree::Write(tree.InFolder, "folder");
    tree.Lock(tree.Saves, fs::perms::owner_read | fs::perms::owner_exec);
    CHECK(tree.Find().File == tree.InFolder && !tree.Find().IsNew);
    tree.Query.Rom = tree.Roms / "Other.nds";
    SaveLocation save = tree.Find();
    CHECK(save.IsNew && !MakeNewSave(save.File) && !fs::exists(save.File));
}

TEST(SaveLocations, aLinkToTheFolderIsFollowed)
{
    Tree tree;
    fs::create_directory_symlink(tree.Saves, tree.Root / "link");
    tree.Query.Settings.Folder = tree.Root / "link";
    Tree::Write(tree.InFolder, "folder");
    CHECK(tree.Find().File == tree.Root / "link" / "Game.sav" && !tree.Find().IsNew);
}

TEST(SaveLocations, aFolderLeftBehindByItsDriveRefusesTheGame)
{
    Tree tree;
    std::string place = PlaceInFileSystem(tree.Saves);
    CHECK(!place.empty() && place == PlaceInFileSystem(tree.Saves));
    CHECK(PlaceInFileSystem(tree.Root / "gone").empty());
    CHECK(PlaceInFileSystem("/proc/self/..") == ".");
    CHECK(PlaceInFileSystem("/proc/sys") == "sys");
    tree.Query.Settings.FolderPlace = place;
    CHECK(tree.Find().IsNew);
    // the folder was picked as the drive's own root, and now it's an empty one on the drive below
    tree.Query.Settings.FolderPlace = ".";
    CHECK(tree.IsRefused());
}

TEST(SaveLocations, aSaveThatCantBeReadIsNotReplacedByANewOne)
{
    for (int kind = 0; kind < 3; kind++)
    {
        for (bool isInFolder : {true, false})
        {
            Tree tree;
            fs::path save = isInFolder ? tree.InFolder : tree.Beside;
            if (kind == 0)
                fs::create_directory(save);
            else if (kind == 1)
                fs::create_symlink(tree.Root / "gone.sav", save);
            else
            {
                Tree::Write(save, "data");
                tree.Lock(save, fs::perms::none);
            }
            SaveLocation found = FindSave(tree.Query);
            CHECK(!found.Error.empty() && found.File.empty());
            // the folder's own save is still used when only the one beside the ROM is bad
            if (!isInFolder)
            {
                Tree::Write(tree.InFolder, "folder");
                CHECK(FindSave(tree.Query).File == tree.InFolder);
            }
        }
    }
}

TEST(SaveLocations, aLinkFromOnePlaceToTheOtherIsOneSave)
{
    Tree tree;
    Tree::Write(tree.InFolder, "folder");
    fs::create_symlink(tree.InFolder, tree.Beside);
    SaveLocation save = tree.Find();
    CHECK(save.File == tree.InFolder && save.Notice.empty());
}

TEST(SaveLocations, gamesOfOneNameNeverShareTheFoldersSave)
{
    Tree tree;
    fs::path other = tree.Root / "more" / "Game.zip";
    Tree::Write(other, "other rom");
    tree.Query.LibraryGames = {other};
    CHECK(tree.IsRefused());
    Tree::Write(tree.InFolder, "whose?");
    CHECK(tree.IsRefused());
    // each with a save beside it goes on with that one while the folder has none
    fs::remove(tree.InFolder);
    Tree::Write(tree.Beside, "beside");
    CHECK(tree.Find().File == tree.Beside);
    // a recent game that isn't in the library
    fs::remove(tree.Beside);
    tree.Query.LibraryGames.clear();
    tree.Query.RecentGames = {other};
    CHECK(tree.IsRefused());
}

TEST(SaveLocations, aGameThatMovedOrIsTheSameFileIsNoOtherGame)
{
    Tree tree;
    fs::create_directory_symlink(tree.Roms, tree.Root / "link");
    tree.Query.LibraryGames = {tree.Root / "link" / "Game.nds", tree.Roms / "Game.dsi"};
    tree.Query.RecentGames = {tree.Root / "gone" / "Game.nds"};
    CHECK(tree.Find().IsNew);
    // but one on a drive that isn't connected is
    tree.Query.LibraryGames = {tree.Root / "gone" / "Game.nds"};
    CHECK(tree.IsRefused());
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

TEST(SaveLocations, aSaveWithOtherCapitalsIsNotPassedOver)
{
    Tree tree;
    Tree::Write(tree.Saves / "GAME.sav", "folder");
    CHECK(tree.IsRefused());
    // an empty one says nothing, and one of the right name wins
    Tree::Write(tree.Saves / "GAME.sav", "");
    CHECK(tree.Find().IsNew);
    Tree::Write(tree.Saves / "GAME.sav", "folder");
    Tree::Write(tree.InFolder, "folder");
    CHECK(tree.Find().File == tree.InFolder);
}

TEST(SaveLocations, namesThatArentAsciiOrVeryLongWork)
{
    Tree tree;
    tree.Query.Rom = tree.Roms / "\xe3\x83\x9d\xe3\x82\xb1 \xf0\x9f\x98\x80.nds";
    Tree::Write(tree.Query.Rom, "rom");
    SaveLocation save = tree.Find();
    CHECK(save.IsNew && MakeNewSave(save.File));
    CHECK(fs::exists(tree.Saves / "\xe3\x83\x9d\xe3\x82\xb1 \xf0\x9f\x98\x80.sav"));
    tree.Query.Rom = tree.Roms / (std::string(251, 'a') + ".nds");
    Tree::Write(tree.Query.Rom, "rom");
    CHECK(tree.Find().IsNew && MakeNewSave(tree.Find().File));
    // one byte too long for a file name
    tree.Query.Rom = tree.Roms / (std::string(252, 'a') + ".7z");
    Tree::Write(tree.Query.Rom, "rom");
    CHECK(tree.IsRefused());
    // the folder makes the path too long
    tree.Query.Rom = tree.Rom;
    fs::path deep = tree.Saves;
    for (int i = 0; i < 20; i++)
        deep /= std::string(250, 'b');
    tree.Query.Settings.Folder = deep;
    CHECK(tree.IsRefused());
}

TEST(SaveLocations, aFolderThatsSwitchedOffStillKeepsItsSaves)
{
    Tree tree;
    tree.Query.Settings.IsBesideRom = true;
    SaveLocation save = tree.Find();
    CHECK(save.File == tree.Beside && save.IsNew);
    Tree::Write(tree.InFolder, "folder");
    save = tree.Find();
    CHECK(save.File == tree.InFolder && !save.IsNew && !save.Notice.empty());
    Tree::Write(tree.Beside, "beside");
    save = tree.Find();
    CHECK(save.File == tree.Beside && !save.Notice.empty());
    // it isn't needed while the ROM has a save, but it could have the only one
    tree.Query.Settings.Folder = tree.Root / "gone";
    CHECK(tree.Find().File == tree.Beside && tree.Find().Notice.empty());
    fs::remove(tree.Beside);
    CHECK(tree.IsRefused());
}

TEST(SaveLocations, theRomsOwnFolderAsTheSaveFolderIsOnePlace)
{
    Tree tree;
    fs::create_directory_symlink(tree.Roms, tree.Root / "link");
    tree.Query.LibraryGames = {tree.Root / "more" / "Game.nds"};
    for (const fs::path& folder : {tree.Roms, tree.Root / "link"})
    {
        tree.Query.Settings.Folder = folder;
        SaveLocation save = tree.Find();
        CHECK(save.File == tree.Beside && save.Places.size() == 1 && save.Error.empty() && save.Notice.empty());
        CHECK(tree.FindStateFolders().Error.empty() && tree.FindStateFolders().Folders.size() == 1);
    }
}

TEST(SaveLocations, theFolderChangedLeavesTheFilesAndFindsTheOnesBesideTheRom)
{
    Tree tree;
    Tree::Write(tree.InFolder, "folder");
    Tree::Write(tree.Beside, "beside");
    CHECK(tree.Find().File == tree.InFolder);
    tree.Query.Settings.Folder = tree.Root / "saves2";
    fs::create_directory(tree.Query.Settings.Folder);
    CHECK(tree.Find().File == tree.Beside);
}

TEST(SaveLocations, statesAreBesideTheRomByDefault)
{
    Tree tree;
    tree.Query.Settings = {};
    StateFolders states = tree.FindStateFolders();
    CHECK(states.Folders == std::vector {tree.Roms} && !states.IsSaveFolder && states.Log.empty());
    tree.Query.Rom = "Game.nds";
    CHECK(tree.FindStateFolders().Folders == std::vector<fs::path> {"."});
}

TEST(SaveLocations, statesAreStillListedAfterTheirLocationChanged)
{
    Tree tree;
    CHECK(tree.FindStateFolders().Folders == std::vector {tree.Saves} && tree.FindStateFolders().IsSaveFolder);
    Tree::Write(tree.Roms / "Game.ml0", "rom 0");
    Tree::Write(tree.Roms / "Game.ml3", "rom 3");
    fs::path internal = tree.Profile / "savestates";
    Tree::Write(internal / "Game.ml8", "internal 8");
    Tree::Write(internal / "Game.ml3", "internal 3");
    // another game's, an empty one and a slot that isn't there
    Tree::Write(tree.Saves / "Game 2.ml1", "other");
    Tree::Write(tree.Saves / "Game.ml0", "");
    CHECK((tree.FindStateFolders().Folders == std::vector {tree.Saves, tree.Roms, internal}));
    tree.Query.Settings.States = States::RomFolder;
    CHECK((tree.FindStateFolders().Folders == std::vector {tree.Roms, internal}));
    CHECK(!tree.FindStateFolders().IsSaveFolder);
    tree.Query.Settings.States = States::Internal;
    CHECK((tree.FindStateFolders().Folders == std::vector {internal, tree.Roms}));
    tree.Query.Settings.States = States::SaveFolder;
    tree.Query.Settings.IsBesideRom = true;
    Tree::Write(tree.Saves / "Game.ml1", "folder 1");
    CHECK((tree.FindStateFolders().Folders == std::vector {tree.Roms, tree.Saves, internal}));
}

TEST(SaveLocations, gamesOfOneNameNeverShareStates)
{
    Tree tree;
    tree.Query.LibraryGames = {tree.Root / "more" / "game.nds"};
    CHECK(!tree.FindStateFolders().Error.empty());
    tree.Query.Settings.States = States::Internal;
    CHECK(!tree.FindStateFolders().Error.empty());
    // beside the ROM there's no other game, and the ones elsewhere could be its
    tree.Query.Settings.States = States::RomFolder;
    Tree::Write(tree.Profile / "savestates" / "Game.ml3", "whose?");
    StateFolders states = tree.FindStateFolders();
    CHECK(states.Error.empty() && states.Folders == std::vector {tree.Roms} && !states.Log.empty());
}

TEST(SaveSlots, eachSlotIsInTheFirstFolderThatHasIt)
{
    Tree tree;
    fs::path internal = tree.Profile / "savestates";
    Tree::Write(tree.Roms / "Game.ml0", "rom 0");
    Tree::Write(tree.Roms / "Game.ml3", "rom 3");
    Tree::Write(internal / "Game.ml3", "internal 3");
    Tree::Write(internal / "Game.ml8", "internal 8");
    Tree::Write(tree.Saves / "Game.ml0", "folder 0");
    Tree::Write(tree.Saves / "Game.ml8", "");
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
    // a new state in the configured folder is that slot's from then on
    CHECK(tree.Files() == before);
    Tree::Write(tree.Saves / "Game.ml3", "folder 3");
    CHECK(slots.StatePath(3) == tree.Saves / "Game.ml3");
}

TEST(SaveSlots, theirPicturesStayWithTheirFolder)
{
    Tree tree;
    SaveSlots before, after;
    before.SetGame(tree.Rom, {}, tree.Profile);
    CHECK(before.StatePath(3) == tree.Roms / "Game.ml3");
    after.SetGame(tree.Rom, tree.Saves, tree.Profile, {tree.Roms});
    CHECK(before.ScreenshotPath(3) != after.ScreenshotPath(3));
    Tree::Write(tree.Roms / "Game.ml3", "rom 3");
    CHECK(before.ScreenshotPath(3) == after.ScreenshotPath(3));
    CHECK(before.ScreenshotPath(4) != after.ScreenshotPath(4));
}

}
