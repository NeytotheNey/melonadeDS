// The working copy's way to the real save (src/WorkingSave.h, src/SaveKeeper.h, src/SaveStart.h), with a crash between any two of its steps
#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "FileUtil.h"
#include "SaveBackups.h"
#include "SaveKeeper.h"
#include "SaveStart.h"
#include "SaveTree.h"
#include "Settings.h"
#include "Test.h"
#include "TestLinks.h"
#include "WorkingSave.h"

using namespace Frontend;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

using Result = Delivery::Result;
using Trouble = SaveKeeper::Trouble;

const std::string OLD(16, 'o'), NEW(16, 'n'), NEWER(16, 'N'), OTHER(16, 'x');

std::string Text(const fs::path& file)
{
    return SaveFiles::Read(file).value_or("(none)");
}

struct WorkTree : SaveTree
{
    WorkTree() { Write(InFolder, OLD); }

    std::shared_ptr<WorkingSave> Make(const std::string& data)
    {
        WorkingState state;
        state.Rom = PathToUtf8(Rom);
        state.RomSize = 3;
        state.RomTime = SaveFiles::TimeOf(Rom);
        state.Target = {PathToUtf8(InFolder), PlaceInFileSystem(Saves)};
        state.Base = ContentOf(data);
        std::shared_ptr<WorkingSave> save = WorkingSave::Create(Profile, state, data);
        if (save)
            save->SetFullSize(16);
        return save;
    }

    // a save of the game that isn't in the folder yet, which has OLD as far as the app knows
    std::shared_ptr<WorkingSave> Wait(const std::string& data)
    {
        std::shared_ptr<WorkingSave> save = Make(OLD);
        Write(save->PlayFile(), data);
        if (save->Take() != WorkingSave::Taken::New)
            Fail(__FILE__, __LINE__, "nothing waits");
        return save;
    }

    std::vector<fs::path> Folders() const { return WorkingSave::FoldersIn(Profile); }

    // the contents of the real save's backups
    std::vector<std::string> BackedUp() const { return BackedUp(Saves); }
    static std::vector<std::string> BackedUp(const fs::path& folder)
    {
        std::vector<std::string> contents;
        std::error_code error;
        for (fs::directory_iterator it(folder / "save-backups", error), end; !error && it != end; it.increment(error))
            contents.push_back(Text(it->path()));
        return contents;
    }

    // what a start does with S as the save folder
    StartFiles Start(const std::optional<SaveAnswer>& answer = std::nullopt, const std::optional<SaveRecord>& own = std::nullopt, bool backsUp = false)
    {
        SaveQuery query;
        query.Rom = Rom;
        query.ProfileDir = Profile;
        query.Settings.IsBesideRom = false;
        query.Settings.Folder = {Saves, PlaceInFileSystem(fs::exists(Saves) ? Saves : Root / "away")};
#ifndef _WIN32
        if (!fs::exists(Saves))
            query.Settings.Folder.Place = PlaceInFileSystem(Root) + "/saves";
#endif
        query.Own = own;
        return PrepareStart(query, {}, answer, {backsUp, 10}, Probe);
    }

    // the same for another ROM and another folder
    StartFiles StartOf(const fs::path& rom, const std::optional<SaveAnswer>& answer = std::nullopt) { return StartOf(rom, answer, Saves); }
    StartFiles StartOf(const fs::path& rom, const std::optional<SaveAnswer>& answer, const fs::path& folder, const std::vector<SaveFolder>& earlier = {},
        const std::optional<SaveRecord>& own = std::nullopt, bool backsUp = false)
    {
        SaveQuery query;
        query.Rom = rom;
        query.ProfileDir = Profile;
        query.Settings.IsBesideRom = false;
        query.Settings.Folder = {folder, ""};
        query.Settings.Earlier = earlier;
        query.Own = own;
        return PrepareStart(query, {}, answer, {backsUp, 10}, Probe);
    }

    FolderProbe Probe;
};

}

// Every point the app can be killed at while a save is on its way, as the files it leaves; the next start has to end with the new one in place.
TEST(WorkingSave, aCrashAnywhereOnTheWayLosesNothing)
{
    struct Step { const char* Name; std::function<void(WorkTree& tree, WorkingSave& save)> Do; };
    const std::vector<Step> steps = {
        {"the core wrote it", [](WorkTree&, WorkingSave& save) { SaveTree::Write(save.PlayFile(), NEW); }},
        {"it's on the disk as waiting", [](WorkTree&, WorkingSave& save) { (void)save.Take(); }},
        {"a temporary file is in the folder", [](WorkTree& tree, WorkingSave&) { SaveTree::Write(tree.Saves / "Game.sav.tmp", "nn"); }},
        {"the real save is replaced", [](WorkTree&, WorkingSave& save) { (void)Deliver(DeliveryOf(save, 10)); }},
        {"the state says so", [](WorkTree&, WorkingSave& save)
        {
            fs::path waiting = save.Folder() / "waiting.data";
            fs::copy_file(waiting, waiting.string() + "2");
            (void)Settle(save, DeliveryOf(save, 10), {Result::Done});
            fs::rename(waiting.string() + "2", waiting);
        }},
    };
    for (size_t killedAfter = 0; killedAfter < steps.size(); killedAfter++)
    {
        WorkTree tree;
        std::shared_ptr<WorkingSave> save = tree.Make(OLD);
        for (size_t step = 0; step <= killedAfter; step++)
            steps[step].Do(tree, *save);
        save.reset();
        StartFiles start = tree.Start();
        CHECK(start.Plan.Save.What == SaveDecision::Kind::Use && Text(tree.InFolder) == NEW);
        CHECK(start.Working && Text(start.Working->PlayFile()) == NEW);
        // only the new working copy is left
        CHECK(tree.Folders().size() == 1 && tree.Folders()[0] == start.Working->Folder());
        // the old one was backed up before it was replaced by the start
        CHECK(killedAfter >= 3 || tree.BackedUp() == std::vector {OLD});
    }
}

TEST(WorkingSave, withoutRoomInTheProfileTheCoresOwnFileIsKept)
{
    for (bool hasOlder : {false, true})
    {
        WorkTree tree;
        std::shared_ptr<WorkingSave> save = tree.Make(OLD);
        if (hasOlder)
        {
            SaveTree::Write(save->PlayFile(), OTHER);
            CHECK(save->Take() == WorkingSave::Taken::New);
        }
        // nothing can be made in the folder, but the core's file can be written over
        SaveTree::Write(save->PlayFile(), NEW);
        fs::path folder = save->Folder();
#ifdef _WIN32
        // (folders have no permissions there: something is in the way of the temporary files)
        for (const char* name : {"waiting.data.tmp", "state.json.tmp"})
            fs::create_directory(folder / name);
#else
        tree.Lock(folder, fs::perms::owner_read | fs::perms::owner_exec);
#endif
        CHECK(save->Take() == WorkingSave::Taken::New && save->Waiting() && *save->Waiting() == NEW);
        save.reset();
        // a next start that has no room either loses nothing
        save = WorkingSave::Open(folder).Save;
        CHECK(save && save->Waiting() && *save->Waiting() == NEW && Text(save->PlayFile()) == NEW);
        save.reset();
#ifdef _WIN32
        for (const char* name : {"waiting.data.tmp", "state.json.tmp"})
            fs::remove(folder / name);
#else
        fs::permissions(folder, fs::perms::owner_all);
#endif
        (void)tree.Start();
        std::vector<std::string> kept = tree.BackedUp();
        // (the one that waited before it is a backup)
        CHECK(Text(tree.InFolder) == NEW && kept.size() == (hasOlder ? 2 : 1) && std::count(kept.begin(), kept.end(), OLD) == 1);
    }
}

TEST(WorkingSave, aCrashWithNothingSavedLeavesNothing)
{
    WorkTree tree;
    (void)tree.Make(OLD);
    // a start that was cut off before it had the save in it, too
    SaveTree::Write(WorkingSavesFolder(tree.Profile) / "Game.1" / "lock", "");
    CHECK(tree.Folders().size() == 2);
    StartFiles start = tree.Start();
    CHECK(start.Notices.empty() && Text(tree.InFolder) == OLD && tree.BackedUp().empty());
    start.Working.reset();
    CHECK(ListWaitingGames(tree.Profile, tree.Probe).empty());
    // the start's own copy goes when the game never loaded
    CHECK(tree.Folders().size() <= 1);
}

TEST(WorkingSave, aSaveThatWasCutOffIsToldAndTheOneBeforeCounts)
{
    for (bool hasTaken : {false, true})
    {
        WorkTree tree;
        std::shared_ptr<WorkingSave> save = tree.Make(OLD);
        if (hasTaken)
        {
            SaveTree::Write(save->PlayFile(), NEW);
            CHECK(save->Take() == WorkingSave::Taken::New);
        }
        SaveTree::Write(save->PlayFile(), "NNN");
        CHECK(save->Take() == WorkingSave::Taken::CutOff);
        save.reset();
        StartFiles start = tree.Start();
        CHECK(!start.Notices.empty() && Text(tree.InFolder) == (hasTaken ? NEW : OLD));
    }
}

TEST(WorkingSave, withoutARightToReplaceItIsWrittenInPlace)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Make(OLD);
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
#ifdef _WIN32
    // another program has it open, which stops a replace there but no write
    HeldFile held(tree.InFolder, FILE_SHARE_READ | FILE_SHARE_WRITE);
#else
    tree.Lock(tree.Saves, fs::perms::owner_read | fs::perms::owner_exec);
#endif
    // first its content is kept in the profile
    Delivery delivery = Deliver(DeliveryOf(*save, 10));
    CHECK(delivery.What == Result::InPlace && delivery.There == OLD && Text(tree.InFolder) == OLD);
    CHECK(save->KeepReplaced(delivery.There, NEW));
    // killed at any byte of the write, the next start finishes it
    for (size_t bytes = 0; bytes <= NEW.size(); bytes++)
    {
        SaveTree::Write(tree.InFolder, NEW.substr(0, bytes) + OLD.substr(bytes));
        delivery = Deliver(DeliveryOf(*save, 10));
        CHECK(delivery.What == Result::Done && Text(tree.InFolder) == NEW);
    }
    // but not over something else
    SaveTree::Write(tree.InFolder, OTHER);
    CHECK(Deliver(DeliveryOf(*save, 10)).What == Result::Changed && Text(tree.InFolder) == OTHER);
    SaveTree::Write(tree.InFolder, NEW.substr(0, 5) + OLD.substr(5));
    save.reset();
    save = WorkingSave::Open(tree.Folders()[0]).Save;
    CHECK(save && BringBack(*save, false, 10) == Result::Done && Text(tree.InFolder) == NEW && !save->HasAnything());
    CHECK(IsMissing(save->Folder() / "replaced.data"));
}

#ifdef _WIN32
TEST(WorkingSave, aScannerThatHasTheSaveOpenForAMomentIsWaitedFor)
{
    WorkTree tree;
    auto held = std::make_unique<HeldFile>(tree.InFolder, FILE_SHARE_READ | FILE_SHARE_WRITE);
    std::future<void> soon = std::async(std::launch::async, [&] { std::this_thread::sleep_for(100ms); held.reset(); });
    const auto result = SaveFiles::Replace(tree.InFolder, NEW, [] { return true; });
    soon.wait();
    CHECK(result == SaveFiles::ReplaceResult::Done && Text(tree.InFolder) == NEW);
}

TEST(WorkingSave, theLongFormOfAPathWorks)
{
    // as WriteTarget has it for a linked save, also on a network share
    WorkTree tree;
    std::error_code error;
    const fs::path file = L"\\\\?\\" + tree.InFolder.lexically_normal().native();
    CHECK(SaveFiles::IsFile(file) && SaveFiles::Read(file) == OLD && SaveFiles::TimeOf(file) == SaveFiles::TimeOf(tree.InFolder) && !SaveFiles::IsFile(tree.Saves));
    CHECK(SaveFiles::Replace(file, NEW, [] { return true; }) == SaveFiles::ReplaceResult::Done && Text(tree.InFolder) == NEW);
    CHECK(SaveFiles::WriteInPlace(file, OLD + "o") && Text(tree.InFolder) == OLD + "o" && SaveFiles::IsOnDisk(file));
    SaveFiles::Remove(file);
    CHECK(!fs::exists(tree.InFolder) && !fs::exists(tree.Saves / "Game.sav.tmp"));
}

TEST(WorkingSave, aBackupWhosePathIsTooLongHasAShortName)
{
    WorkTree tree;
    // the save's own path still fits, its backup's doesn't
    const size_t room = 250 - tree.Saves.native().size() - 1;
    const std::string stem(std::min<size_t>(room, 200) - 4, 'a');
    const fs::path save = tree.Saves / (stem + ".sav"), rom = tree.Roms / (stem + ".nds");
    SaveTree::Write(save, OLD);
    SaveTree::Write(rom, "rom");
    StartFiles start = tree.StartOf(rom, std::nullopt, tree.Saves, {}, std::nullopt, true);
    std::optional<std::vector<SaveBackup>> backups = SaveBackups().List(save);
    CHECK(start.Working && backups && backups->size() == 1);
    CHECK(SaveBackups().Restore(save, backups->at(0).Name, 10) == RestoreResult::Restored);
}

TEST(WorkingSave, aSaveThatAnotherProgramKeepsShutWaitsAndThenGetsThere)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Make(OLD);
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
    {
        HeldFile held(tree.InFolder, 0);
        CHECK(BringBack(*save, false, 10) == Result::Failed && save->Waiting());
    }
    CHECK(Text(tree.InFolder) == OLD);
    {
        // it can be read, but neither replaced nor written
        HeldFile held(tree.InFolder, FILE_SHARE_READ);
        CHECK(BringBack(*save, false, 10) == Result::Failed && save->Waiting());
        CHECK(Text(tree.InFolder) == OLD);
    }
    CHECK(BringBack(*save, false, 10) == Result::Done && Text(tree.InFolder) == NEW && !save->HasAnything());
}
#endif

TEST(WorkingSave, aSaveThatSomethingElseChangedIsNeverReplacedUnasked)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Make(OLD);
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
    for (const std::string& other : {OTHER, std::string()})
    {
        SaveTree::Write(tree.InFolder, other);
        CHECK(BringBack(*save, false, 10) == Result::Changed && Text(tree.InFolder) == other);
    }
    fs::remove(tree.InFolder);
    CHECK(BringBack(*save, false, 10) == Result::Changed && !fs::exists(tree.InFolder));
    // as the player said, with a backup of the other one, or not at all
    SaveTree::Write(tree.InFolder, OTHER);
    SaveTree::Write(tree.Saves / "save-backups", "in the way");
    CHECK(BringBack(*save, true, 10) == Result::Failed && Text(tree.InFolder) == OTHER);
    fs::remove(tree.Saves / "save-backups");
    CHECK(BringBack(*save, true, 10) == Result::Done && Text(tree.InFolder) == NEW && tree.BackedUp() == std::vector {OTHER});
}

TEST(WorkingSave, permissionsAndLinksStay)
{
    WorkTree tree;
    fs::rename(tree.InFolder, tree.Root / "real.sav");
    if (!MakeLink(tree.Root / "real.sav", tree.InFolder))
        return;
#ifndef _WIN32
    fs::permissions(tree.Root / "real.sav", fs::perms::owner_read | fs::perms::owner_write);
#endif
    std::shared_ptr<WorkingSave> save = tree.Make(OLD);
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
    CHECK(BringBack(*save, false, 10) == Result::Done);
    CHECK(IsLink(tree.InFolder) && Text(tree.Root / "real.sav") == NEW);
#ifndef _WIN32
    CHECK(fs::status(tree.Root / "real.sav").permissions() == (fs::perms::owner_read | fs::perms::owner_write));
#endif
}

TEST(WorkingSave, oneRunOfTheAppHasIt)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Make(OLD);
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
    CHECK(WorkingSave::Open(save->Folder()).IsBusy && ListWaitingGames(tree.Profile, tree.Probe, save->Folder()).empty());
    // of another run of the app it's listed, as in use
    std::vector<WaitingGame> games = ListWaitingGames(tree.Profile, tree.Probe);
    CHECK(games.size() == 1 && games[0].IsBusy && games[0].IsRomThere && !games[0].IsDamaged);
    save.reset();
    CHECK(ListWaitingGames(tree.Profile, tree.Probe).size() == 1 && ListWaitingGames(tree.Profile, tree.Probe)[0].Target.File == tree.InFolder);
}

TEST(SaveStart, aSaveWaitsForItsFolderAndIsAskedAboutMeanwhile)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Make(OLD);
    SaveRecord own;
    own.Used = save->State().Target;
    own.Left = ContentOf(OLD);
    own.HadData = true;
    own.Known = {{own.Used, own.Left}};
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
    save.reset();
    tree.Move(tree.Saves, tree.Root / "away");
    StartFiles start = tree.Start(std::nullopt, own);
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Ask && start.Plan.Save.Reason == AskReason::Waiting && !start.Working);
    // played on with it, it goes on waiting
    start = tree.Start(SaveAnswer {{}, start.Search.Waiting[0].Folder, start.Plan.Save.Seen}, own);
    CHECK(start.Working && start.HasData && Text(start.Working->PlayFile()) == NEW && !fs::exists(tree.Saves));
    start = {};
    // the drive is back: it's put there without a question, and the record knows
    tree.Move(tree.Root / "away", tree.Saves);
    start = tree.Start(std::nullopt, own);
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Use && Text(tree.InFolder) == NEW && tree.BackedUp() == std::vector {OLD});
    CHECK(start.LeftAs.size() == 1 && !start.Notices.empty());
}

TEST(SaveStart, theSaveThatIsntPickedGoesToTheBackups)
{
    for (bool takesWaiting : {true, false})
    {
        WorkTree tree;
        std::shared_ptr<WorkingSave> save = tree.Make(OLD);
        SaveTree::Write(save->PlayFile(), NEW);
        (void)save->Take();
        // from a state load during play
        SaveTree::Write(save->Folder() / "save-backups" / "Game.sav.20261119-114707.bak", "before the load");
        save.reset();
        // an older build, or another device, wrote the real save meanwhile
        SaveTree::Write(tree.InFolder, OTHER);
        StartFiles start = tree.Start();
        CHECK(start.Plan.Save.What == SaveDecision::Kind::Ask && start.Plan.Save.Choices.size() == 2 && Text(tree.InFolder) == OTHER);
        SaveAnswer answer;
        answer.Seen = start.Plan.Save.Seen;
        if (takesWaiting)
            answer.Waiting = start.Search.Waiting[0].Folder;
        else
            answer.Picked = start.Search.Saves[0].Id;
        start = tree.Start(answer);
        CHECK(start.Working && Text(start.Working->PlayFile()) == (takesWaiting ? NEW : OTHER) && Text(tree.InFolder) == (takesWaiting ? NEW : OTHER));
        std::vector<std::string> kept = tree.BackedUp();
        CHECK(kept.size() == 2 && std::count(kept.begin(), kept.end(), "before the load") == 1 && std::count(kept.begin(), kept.end(), takesWaiting ? OTHER : NEW) == 1);
        CHECK(tree.Folders().size() == 1);
    }
}

TEST(SaveStart, withoutRoomForItsSavesNoGameStarts)
{
    WorkTree tree;
    SaveQuery query;
    query.Rom = tree.Rom;
    query.ProfileDir = tree.Profile;
    query.Settings.IsBesideRom = false;
    query.Settings.Folder = {tree.Saves, ""};
    StartFiles start = PrepareStart(query, {}, std::nullopt, {false, 10, UINT64_MAX}, tree.Probe);
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Refuse && !start.Working && start.Plan.Save.Error.find("full") != std::string::npos);
    CHECK(tree.Folders().empty() && Text(tree.InFolder) == OLD);
    // no empty new one is left either
    fs::remove(tree.InFolder);
    CHECK(PrepareStart(query, {}, std::nullopt, {false, 10, UINT64_MAX}, tree.Probe).Plan.Save.What == SaveDecision::Kind::Refuse && !fs::exists(tree.InFolder));
    // with untouched settings nothing is kept in the profile
    query.Settings = {};
    CHECK(PrepareStart(query, {}, std::nullopt, {false, 10, UINT64_MAX}, tree.Probe).Plan.Save.What == SaveDecision::Kind::Use);
}

TEST(SaveStart, withoutItsBackupOnTheDiskNoGameStarts)
{
    WorkTree tree;
    StartFiles start = tree.Start(std::nullopt, std::nullopt, true);
    CHECK(start.Working && tree.BackedUp() == std::vector {OLD});
    start = {};
    // something else has the folder's name
    fs::remove_all(tree.Saves / "save-backups");
    SaveTree::Write(tree.Saves / "save-backups", "a file");
    start = tree.Start(std::nullopt, std::nullopt, true);
    CHECK(!start.Working && start.Plan.Save.What == SaveDecision::Kind::Refuse && Text(tree.InFolder) == OLD);
    // the player's own choice
    CHECK(tree.Start().Working);
    // an empty save has nothing to lose
    SaveTree::Write(tree.InFolder, "");
    start = tree.Start(std::nullopt, std::nullopt, true);
    CHECK(start.Working || start.Plan.Save.What == SaveDecision::Kind::Ask);
}

TEST(SaveStart, aSaveOfTheSameNameGoesWhereItBelongs)
{
    WorkTree tree;
    tree.Wait(NEW);
    // another game of the name, or a copy of the ROM with another time
    const fs::path other = tree.Root / "more" / "Game.nds";
    SaveTree::Write(other, "other rom");
    SaveQuery query;
    query.Rom = other;
    query.ProfileDir = tree.Profile;
    StartFiles start = PrepareStart(query, {}, std::nullopt, {false, 10}, tree.Probe);
    CHECK(start.Search.Waiting.empty() && start.Plan.File == tree.Root / "more" / "Game.sav" && !start.Working);
    CHECK(Text(tree.InFolder) == NEW && tree.BackedUp() == std::vector {OLD} && tree.Folders().empty());
    CHECK(start.LeftAs.size() == 1 && start.LeftAs[0].Content == ContentOf(NEW));
    // it's the other game's save, though neither the library nor a record knows that one
    query.Settings.IsBesideRom = false;
    query.Settings.Folder = {tree.Saves, ""};
    SaveTree::Write(tree.InFolder, OLD);
    tree.Wait(NEW);
    start = PrepareStart(query, {}, std::nullopt, {false, 10}, tree.Probe);
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Refuse && !start.Working && Text(tree.InFolder) == NEW);
}

TEST(SaveStart, theMovedRomHasItsWaitingSave)
{
    WorkTree tree;
    tree.Wait(NEW);
    fs::create_directories(tree.Root / "moved");
    fs::rename(tree.Rom, tree.Root / "moved" / "Game.nds");
    SaveQuery query;
    query.Rom = tree.Root / "moved" / "Game.nds";
    query.ProfileDir = tree.Profile;
    (void)PrepareStart(query, {}, std::nullopt, {false, 10}, tree.Probe);
    CHECK(Text(tree.InFolder) == NEW);
}

TEST(SaveStart, theSameRomThroughALinkHasItsWaitingSave)
{
    WorkTree tree;
    // (with another name too, as a Steam shortcut's)
    const fs::path link = tree.Root / "links" / "Shortcut.nds";
    fs::create_directories(link.parent_path());
    if (!MakeLink(tree.Rom, link))
        return;
    tree.Wait(NEW);
    StartFiles start = tree.StartOf(link);
    CHECK(Text(tree.InFolder) == NEW && tree.BackedUp() == std::vector {OLD});
    // while the folder is away it's asked about
    SaveTree::Write(tree.InFolder, OLD);
    tree.Wait(NEW);
    start = {};
    tree.Move(tree.Saves, tree.Root / "away");
    start = tree.StartOf(link);
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Ask && start.Search.Waiting.size() == 1 && start.Search.Waiting[0].OtherRom.empty());
}

TEST(SaveStart, aCopiedRomIsAskedAboutTheSaveThatWaits)
{
    WorkTree tree;
    tree.Wait(NEW);
    // the folder has something else by now, and the ROM was copied: a new time, the old one deleted
    SaveTree::Write(tree.InFolder, OTHER);
    const fs::path copy = tree.Root / "copy" / "Game.nds";
    SaveTree::Write(copy, "rom");
    fs::last_write_time(copy, fs::last_write_time(copy) - 1h);
    fs::remove(tree.Rom);
    StartFiles start = tree.StartOf(copy);
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Ask && start.Plan.Save.Reason == AskReason::Waiting && Text(tree.InFolder) == OTHER);
    CHECK(start.Search.Waiting.size() == 1 && start.Search.Waiting[0].OtherRom == PathToUtf8(tree.Rom) && start.Plan.Save.Preselected == -1);
    CHECK(start.Plan.Save.Error.find(PathToUtf8(tree.Rom)) != std::string::npos);
    start = tree.StartOf(copy, SaveAnswer {{}, start.Search.Waiting[0].Folder, start.Plan.Save.Seen});
    CHECK(start.Working && Text(start.Working->PlayFile()) == NEW && Text(tree.InFolder) == NEW && tree.BackedUp() == std::vector {OTHER});
}

TEST(SaveStart, aRenamedRomIsAskedAboutTheSaveThatWaits)
{
    for (bool isAway : {false, true})
    {
        WorkTree tree;
        tree.Wait(NEW);
        const fs::path renamed = tree.Roms / "My Game.nds";
        fs::rename(tree.Rom, renamed);
        if (isAway)
            tree.Move(tree.Saves, tree.Root / "away");
        StartFiles start = tree.StartOf(renamed);
        CHECK(start.Plan.Save.What == SaveDecision::Kind::Ask && start.Search.Waiting.size() == 1 && start.Plan.Save.Preselected == -1);
        CHECK(isAway || (Text(tree.InFolder) == OLD && start.Plan.Save.OffersNew));
        start = tree.StartOf(renamed, SaveAnswer {{}, start.Search.Waiting[0].Folder, start.Plan.Save.Seen});
        CHECK(start.Working && Text(start.Working->PlayFile()) == NEW && start.Working->State().Rom == PathToUtf8(renamed));
        CHECK(isAway || (Text(tree.InFolder) == NEW && !fs::exists(tree.Saves / "My Game.sav")));
    }
    // while the old ROM is there it's another game
    WorkTree tree;
    tree.Wait(NEW);
    SaveTree::Write(tree.Roms / "My Game.nds", "rom");
    fs::last_write_time(tree.Roms / "My Game.nds", fs::last_write_time(tree.Rom));
    CHECK(tree.StartOf(tree.Roms / "My Game.nds").Plan.Save.What == SaveDecision::Kind::Use && Text(tree.InFolder) == OLD);
}

TEST(SaveStart, aDeadFolderOfAnotherSaveHoldsAStartUpForAMomentOnly)
{
    WorkTree tree;
    const fs::path second = tree.Root / "second";
    SaveTree::Write(second / "Game.sav", OTHER);
    tree.Wait(NEW);
    SaveRecord own;
    own.Used = {PathToUtf8(second / "Game.sav"), ""};
    own.Left = ContentOf(OTHER);
    own.HadData = true;
    own.Known = {{own.Used, own.Left}};
    std::promise<void> release;
    std::shared_future<void> released = release.get_future().share();
    CHECK(tree.Probe.Start({PathToUtf8(tree.Saves), [released]() -> std::any { released.wait(); return 1; }}).has_value());
    auto begin = std::chrono::steady_clock::now();
    StartFiles start = tree.StartOf(tree.Rom, std::nullopt, second, {}, own);
    const auto took = std::chrono::steady_clock::now() - begin;
    release.set_value();
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Use && start.Working && Text(start.Working->PlayFile()) == OTHER);
    // the search looks into that folder too
    CHECK(start.Search.Waiting.size() == 1 && took < 8s);
}

TEST(SaveStart, aWaitingSaveThatIsInUseStopsTheStart)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> held = tree.Wait(NEW);
    StartFiles start = tree.Start();
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Refuse && !start.Working && start.Plan.Save.Error.find("using") != std::string::npos);
    CHECK(Text(tree.InFolder) == OLD);
    // in use for a moment only: the start waits for it
    std::future<void> soon = std::async(std::launch::async, [&] { std::this_thread::sleep_for(200ms); held.reset(); });
    start = tree.Start();
    soon.wait();
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Use && Text(tree.InFolder) == NEW);
    start = {};
    // the running game's own isn't one that waits
    held = tree.Wait(NEWER);
    SaveQuery query;
    query.Rom = tree.Rom;
    query.ProfileDir = tree.Profile;
    query.Playing = held->Folder();
    CHECK(PrepareStart(query, {}, std::nullopt, {false, 10}, tree.Probe).Plan.Save.What == SaveDecision::Kind::Use);
}

#ifndef _WIN32
TEST(WorkingSave, aFileThatCantBeReadIsNeverTakenForNone)
{
    if (geteuid() == 0)
        return;
    for (const char* name : {"waiting.data", "Game.sav", "state.json"})
    {
        WorkTree tree;
        const fs::path folder = tree.Wait(NEW)->Folder();
        // (the core's file is only needed when it's the only one)
        if (std::string(name) == "Game.sav")
            fs::remove(folder / "waiting.data");
        fs::permissions(folder / name, fs::perms::none);
        CHECK(WorkingSave::Open(folder).IsBusy && !IsMissing(folder / name));
        CHECK(ListWaitingGames(tree.Profile, tree.Probe).size() == 1);
        CHECK(tree.Start().Plan.Save.What == SaveDecision::Kind::Refuse && Text(tree.InFolder) == OLD);
        fs::permissions(folder / name, fs::perms::owner_all);
        CHECK(tree.Start().Working && Text(tree.InFolder) == NEW);
    }
}
#endif

TEST(SaveStart, theCoresFileIsWholeBeforeTheGameHasIt)
{
    struct Case { const char* Name; std::string Played; bool IsNewer; };
    // cut off, longer than the save memory, without its bytes after a power cut, an older one brought back by the file system, gone, and a newer one
    for (const Case& now : {Case {"cut", "NNN", false}, {"long", NEWER + "N", false}, {"blank", std::string(16, '\0'), false}, {"older", OLD, false},
            {"gone", "", false}, {"newer", NEWER, true}})
    {
        for (bool isAway : {true, false})
        {
            WorkTree tree;
            const fs::path played = tree.Wait(NEW)->PlayFile();
            SaveTree::Write(played, now.Played);
            if (now.Played.empty())
                fs::remove(played);
            if (isAway)
                tree.Move(tree.Saves, tree.Root / "away");
            const std::string& wanted = now.IsNewer ? NEWER : NEW;
            StartFiles start = tree.Start();
            if (isAway)
                start = tree.Start(SaveAnswer {{}, start.Search.Waiting.at(0).Folder, start.Plan.Save.Seen});
            CHECK(start.Working && Text(start.Working->PlayFile()) == wanted);
            if (isAway)
                CHECK(start.Working->Waiting() && *start.Working->Waiting() == wanted);
            else
                CHECK(Text(tree.InFolder) == wanted);
            // the one that waited is kept when a newer one takes its place
            std::vector<std::string> kept = tree.BackedUp();
            CHECK(isAway ? start.Working->Backups().size() == (now.IsNewer ? 1u : 0u) : std::count(kept.begin(), kept.end(), NEW) == (now.IsNewer ? 1 : 0));
        }
    }
}

// Every state a kept save can be found in: the right save is in play, or the player is asked, and nothing is gone.
TEST(SaveStart, everyStateOfAKeptSaveEndsInTheRightOneOrAQuestion)
{
    enum class Copy { Whole, Cut, Newer };
    enum class Target { There, Away, Changed, Locked };
    enum class Rom { Same, Link, Moved, Copied, Renamed };
    for (Copy copy : {Copy::Whole, Copy::Cut, Copy::Newer})
    for (Target target : {Target::There, Target::Away, Target::Changed, Target::Locked})
    for (Rom rom : {Rom::Same, Rom::Link, Rom::Moved, Rom::Copied, Rom::Renamed})
    for (bool isNewFolder : {false, true})
    {
        WorkTree tree;
        fs::path started = tree.Rom;
        const fs::path played = tree.Wait(NEW)->PlayFile();
        const std::string& last = copy == Copy::Newer ? NEWER : NEW;
        if (copy != Copy::Whole)
            SaveTree::Write(played, copy == Copy::Cut ? "NNN" : NEWER);
        if (rom == Rom::Link && !MakeLink(tree.Rom, started = tree.Root / "Game.nds"))
            continue;
        if (rom == Rom::Moved || rom == Rom::Renamed)
            fs::rename(tree.Rom, started = rom == Rom::Moved ? tree.Root / "Game.nds" : tree.Roms / "Other.nds");
        if (rom == Rom::Copied)
        {
            SaveTree::Write(started = tree.Root / "Game.nds", "rom");
            fs::last_write_time(started, fs::last_write_time(started) - 1h);
            fs::remove(tree.Rom);
        }
        if (target == Target::Changed)
            SaveTree::Write(tree.InFolder, OTHER);
        fs::path folder = tree.Saves;
        if (target == Target::Away)
            tree.Move(tree.Saves, folder = tree.Root / "away");
#ifndef _WIN32
        if (target == Target::Locked && geteuid() != 0)
        {
            tree.Lock(tree.InFolder, fs::perms::owner_read);
            tree.Lock(tree.Saves, fs::perms::owner_read | fs::perms::owner_exec);
        }
#endif
        std::vector<SaveFolder> earlier;
        const fs::path second = tree.Root / "second";
        if (isNewFolder)
        {
            fs::create_directories(second);
            earlier.push_back({tree.Saves, ""});
        }
        StartFiles start = tree.StartOf(started, std::nullopt, isNewFolder ? second : tree.Saves, earlier);
        const std::string inFolder = Text(folder / "Game.sav");
        const bool isAsked = start.Plan.Save.What == SaveDecision::Kind::Ask;
        const std::string name = std::to_string((int)copy) + std::to_string((int)target) + std::to_string((int)rom) + std::to_string(isNewFolder);
        // the last one the game saved is in play and in its place, or it's one of the picks
        const bool isInPlay = start.Working && Text(start.Working->PlayFile()) == last && inFolder == last;
        const bool isOffered = isAsked && std::any_of(start.Plan.Save.Choices.begin(), start.Plan.Save.Choices.end(), [&](const SaveDecision::Choice& choice)
        {
            return (choice.IsWaiting ? start.Search.Waiting[choice.Index].Content : start.Search.Saves[choice.Index].Content) == ContentOf(last);
        });
        if (!isInPlay && !isOffered)
            Fail(__FILE__, __LINE__, ("the last save is neither in play nor offered: " + name).c_str());
        // what something else put there is still there
        if (target == Target::Changed && inFolder != OTHER)
            Fail(__FILE__, __LINE__, ("replaced without a question: " + name).c_str());
    }
}

TEST(SaveStart, aSaveWhoseFolderIsGoneForGoodGoesToTheNewOne)
{
    for (bool hasSave : {false, true})
    {
        WorkTree tree;
        const SaveId target = tree.Wait(NEW)->State().Target;
        const fs::path second = tree.Root / "second";
        fs::create_directories(second);
        if (hasSave)
            SaveTree::Write(second / "Game.sav", OTHER);
        tree.Move(tree.Saves, tree.Root / "away");
        const std::vector<SaveFolder> earlier {{tree.Saves, target.Place}};
        StartFiles start = tree.StartOf(tree.Rom, std::nullopt, second, earlier);
        const SaveDecision& asked = start.Plan.Save;
        CHECK(asked.What == SaveDecision::Kind::Ask && std::count_if(asked.Choices.begin(), asked.Choices.end(), [](const auto& choice) { return choice.IsMoved; }) == 1);
        SaveAnswer answer {{}, start.Search.Waiting[0].Folder, asked.Seen, true};
        start = tree.StartOf(tree.Rom, answer, second, earlier);
        CHECK(start.Working && Text(second / "Game.sav") == NEW && Text(start.Working->PlayFile()) == NEW && tree.Folders().size() == 1);
        CHECK(start.Working->State().Target.File == second / "Game.sav" && start.Plan.Save.Remember->Used.File == second / "Game.sav");
        std::vector<std::string> kept = tree.BackedUp(second);
        CHECK(kept == (hasSave ? std::vector {OTHER} : std::vector<std::string>()));
        // the old folder is back as it was: no news; with another save it is
        SaveRecord own = *start.Plan.Save.Remember;
        own.Known.push_back({own.Used, ContentOf(NEW)});
        own.Left = ContentOf(NEW);
        start = {};
        tree.Move(tree.Root / "away", tree.Saves);
        start = tree.StartOf(tree.Rom, std::nullopt, second, earlier, own);
        CHECK(start.Plan.Save.What == SaveDecision::Kind::Use && start.Working->State().Target.File == second / "Game.sav");
        start = {};
        SaveTree::Write(tree.InFolder, NEWER);
        CHECK(tree.StartOf(tree.Rom, std::nullopt, second, earlier, own).Plan.Save.What == SaveDecision::Kind::Ask);
    }
}

TEST(SaveStart, theSettingsPutAWaitingSaveIntoTheNamedPlace)
{
    WorkTree tree;
    fs::path folder = tree.Wait(NEW)->Folder();
    const fs::path second = tree.Root / "second";
    SaveTree::Write(second / "Game.sav", OTHER);
    PutPlan plan;
    plan.Target = {PathToUtf8(second / "Game.sav"), PlaceInFileSystem(second)};
    plan.There = ContentOf(OLD);
    // not over a save the player wasn't told of
    CHECK(!PutWaitingSave(folder, plan, 10, tree.Probe).Error.empty() && Text(second / "Game.sav") == OTHER);
    plan.There = ContentOf(OTHER);
    // nor without its backup
    SaveTree::Write(second / "save-backups", "in the way");
    CHECK(!PutWaitingSave(folder, plan, 10, tree.Probe).Error.empty() && Text(second / "Game.sav") == OTHER);
    fs::remove(second / "save-backups");
    CHECK(ListWaitingGames(tree.Profile, tree.Probe).size() == 1 && ListWaitingGames(tree.Profile, tree.Probe)[0].Target.File == tree.InFolder);
    PutResult result = PutWaitingSave(folder, plan, 10, tree.Probe);
    CHECK(result.Error.empty() && result.Content == ContentOf(NEW) && Text(second / "Game.sav") == NEW);
    CHECK(tree.BackedUp(second) == std::vector {OTHER} && tree.Folders().empty() && Text(tree.InFolder) == OLD);
    // into its own place it goes the same way
    folder = tree.Wait(NEWER)->Folder();
    plan.Target = {PathToUtf8(tree.InFolder), ""};
    plan.There = ContentOf(OLD);
    CHECK(PutWaitingSave(folder, plan, 10, tree.Probe).Error.empty() && Text(tree.InFolder) == NEWER && tree.BackedUp() == std::vector {OLD});
}

TEST(SaveStart, aMoveThatIsCutOffGoesOnAtTheNextStart)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Wait(NEW);
    const fs::path second = tree.Root / "second";
    SaveTree::Write(second / "Game.sav", OTHER);
    // killed right after the state says where it goes now
    CHECK(save->MoveTo({PathToUtf8(second / "Game.sav"), PlaceInFileSystem(second)}, ContentOf(OTHER)));
    save.reset();
    StartFiles start = tree.StartOf(tree.Rom, std::nullopt, second);
    CHECK(start.Working && Text(second / "Game.sav") == NEW && tree.BackedUp(second) == std::vector {OTHER});
}

TEST(SaveStart, aRestoredBackupIsNotReplacedUnasked)
{
    WorkTree tree;
    tree.Wait(NEW);
    SaveBackups backups;
    CHECK(backups.BackUp(tree.InFolder, 10) == BackupResult::Created);
    // back to exactly what the app left there
    CHECK(AskBeforeReplacing(tree.Profile, tree.InFolder));
    CHECK(backups.Restore(tree.InFolder, backups.List(tree.InFolder)->at(0).Name, 10) == RestoreResult::Restored);
    StartFiles start = tree.Start();
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Ask && Text(tree.InFolder) == OLD && start.Plan.Save.Choices.size() == 2);
    CHECK(start.Plan.Save.Error.find("restoring a backup") != std::string::npos && start.Plan.Save.Error.find("newest 10 save backups") != std::string::npos);
    // and none is restored while the kept one is in use
    std::shared_ptr<WorkingSave> held = WorkingSave::Open(tree.Folders()[0]).Save;
    CHECK(held && !AskBeforeReplacing(tree.Profile, tree.InFolder) && AskBeforeReplacing(tree.Profile, tree.Beside));
}

TEST(SaveStart, aCrashIsNoChangeBySomethingElse)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Make(OLD);
    SaveRecord own;
    own.Used = save->State().Target;
    own.Left = ContentOf(OLD);
    own.HadData = true;
    own.Known = {{own.Used, own.Left}};
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
    CHECK(BringBack(*save, false, 10) == Result::Done);
    // killed with all of it there, and the settings' list was open since
    save.reset();
    CHECK(ListWaitingGames(tree.Profile, tree.Probe).empty() && tree.Folders().size() == 1);
    StartFiles start = tree.Start(std::nullopt, own);
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Use && start.Plan.Save.Notices.empty() && start.LeftAs.size() == 1);
    start = {};
    // (made again, as that start took it along)
    save = tree.Make(OLD);
    SaveTree::Write(save->PlayFile(), NEW);
    CHECK(save->Take() == WorkingSave::Taken::New && save->MarkDelivered(ContentOf(NEW)));
    save.reset();
    // a sync changed the real save since: what the game left is only in the profile, and goes to the backups
    SaveTree::Write(tree.InFolder, OTHER);
    start = tree.Start(std::nullopt, own, true);
    std::vector<std::string> kept = tree.BackedUp();
    CHECK(start.Working && std::count(kept.begin(), kept.end(), NEW) == 1 && std::count(kept.begin(), kept.end(), OTHER) == 1 && tree.Folders().size() == 1);
    CHECK(start.Plan.Save.Notices.size() == 1);
    start = {};
    // something else did change it
    own.Left = own.Known[0].Content = ContentOf(NEW);
    SaveTree::Write(tree.InFolder, OTHER);
    start = tree.Start(std::nullopt, own);
    CHECK(start.Plan.Save.What == SaveDecision::Kind::Use && start.Plan.Save.Notices.size() == 1
        && start.Plan.Save.Notices[0].find("Something else changed") != std::string::npos);
}

#ifndef _WIN32
TEST(SaveStart, aSaveBesideTheRomHasItsDriveChecked)
{
    WorkTree tree;
    fs::remove(tree.InFolder);
    // a set folder that isn't used now, so the save is beside the ROM
    SaveQuery query;
    query.Rom = tree.Rom;
    query.ProfileDir = tree.Profile;
    query.Settings.Folder = {tree.Saves, PlaceInFileSystem(tree.Saves)};
    StartFiles start = PrepareStart(query, {}, std::nullopt, {true, 10}, tree.Probe);
    const std::string place = PlaceInFileSystem(tree.Roms);
    CHECK(start.Working && start.Plan.Save.IsNew && start.Working->State().Target.File == tree.Beside && !place.empty()
        && start.Working->State().Target.Place == place);
    // the drive goes: the folder that's left is another one
    start.Working->SetFullSize(16);
    SaveTree::Write(start.Working->PlayFile(), NEW);
    CHECK(start.Working->Take() == WorkingSave::Taken::New);
    DeliveryJob job = DeliveryOf(*start.Working, 10);
    job.Target.Place = "another/" + place;
    CHECK(Deliver(job).What == Result::Away && Text(tree.Beside).empty());
}

TEST(WorkingSave, veryLongNamesHaveShortOnesInTheProfileAndForBackups)
{
    WorkTree tree;
    // too long for its backup's name, and so long that even the temporary file beside it has no name
    for (size_t length : {60, 228, 240, 251})
    {
        const std::string stem = "\xc3\xa9" + std::string(length - 6, 'a');
        const fs::path save = tree.Saves / (stem + ".sav"), rom = tree.Roms / (stem + ".nds");
        SaveTree::Write(save, OLD);
        SaveTree::Write(rom, "rom");
        StartFiles start = tree.StartOf(rom, std::nullopt, tree.Saves, {}, std::nullopt, true);
        CHECK(start.Working && start.Plan.Save.What == SaveDecision::Kind::Use);
        if (!start.Working)
            continue;
        std::optional<std::vector<SaveBackup>> backups = SaveBackups().List(save);
        CHECK(backups && backups->size() == 1);
        start.Working->SetFullSize(16);
        // a state load's backup finds its way too
        CHECK(SaveBackups().BackUp(start.Working->PlayFile(), 10) == BackupResult::Created);
        SaveTree::Write(start.Working->PlayFile(), NEW);
        CHECK(start.Working->Take() == WorkingSave::Taken::New && BringBack(*start.Working, false, 10) == Result::Done && Text(save) == NEW);
        CHECK(!start.Working->HasAnything());
        backups = SaveBackups().List(save);
        CHECK(backups && !backups->empty() && SaveBackups().Restore(save, backups->back().Name, 10) == RestoreResult::Restored && Text(save) == OLD);
    }
}
#endif

TEST(WorkingSave, aSaveWrittenInPlaceIsKnownWhileTheGameSavesAgain)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Wait(NEW);
    CHECK(save->KeepReplaced(OLD, NEW));
    for (const std::string& torn : {NEW.substr(0, 5) + OLD.substr(5), OLD.substr(0, 4) + NEW.substr(4, 6) + OLD.substr(10)})
    {
        SaveTree::Write(tree.InFolder, torn);
        // the write was cut off, and the game has saved again since
        SaveTree::Write(save->PlayFile(), NEWER);
        (void)save->Take();
        CHECK(Deliver(DeliveryOf(*save, 10)).What == Result::Done && Text(tree.InFolder) == NEW);
    }
    // found there, but the disk may not have it: written again, then the newer one
    CHECK(BringBack(*save, false, 10) == Result::Done && Text(tree.InFolder) == NEWER && !save->Waiting());
    CHECK(IsMissing(save->Folder() / "writing.data") && IsMissing(save->Folder() / "replaced.data"));
    // a half-written one doesn't get lost when the save goes elsewhere
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
    CHECK(save->KeepReplaced(OTHER, NEW) && save->MoveTo({PathToUtf8(tree.Beside), ""}, {}) && save->Backups().size() == 1);
}

TEST(SaveFiles, aSaveThatChangesRightBeforeTheReplaceStays)
{
    SaveTree tree;
    SaveTree::Write(tree.InFolder, OLD);
    bool isAsked = false;
    auto change = [&]
    {
        // the new one is ready beside it
        isAsked = Text(tree.Saves / "Game.sav.tmp") == NEW;
        SaveTree::Write(tree.InFolder, OTHER);
        return SaveFiles::Read(tree.InFolder) == OLD;
    };
    CHECK(SaveFiles::Replace(tree.InFolder, NEW, change) == SaveFiles::ReplaceResult::Refused && isAsked);
    CHECK(Text(tree.InFolder) == OTHER && !fs::exists(tree.Saves / "Game.sav.tmp"));
    CHECK(SaveFiles::Replace(tree.InFolder, NEW, [] { return true; }) == SaveFiles::ReplaceResult::Done && Text(tree.InFolder) == NEW);
}

#ifdef _WIN32
TEST(SaveStart, theRomWithOtherCapitalsHasItsWaitingSave)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Make(OLD);
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
    save.reset();
    SaveQuery query;
    query.Rom = tree.Root / "ROMS" / "game.NDS";
    query.ProfileDir = tree.Profile;
    query.Settings.IsBesideRom = false;
    query.Settings.Folder = {tree.Root / "SAVES", ""};
    StartFiles start = PrepareStart(query, {}, std::nullopt, {false, 10}, tree.Probe);
    CHECK(start.Working && Text(start.Working->PlayFile()) == NEW && Text(tree.InFolder) == NEW);
}
#endif

TEST(SaveStart, untouchedSettingsMakeNothing)
{
    WorkTree tree;
    SaveQuery query;
    query.Rom = tree.Rom;
    query.ProfileDir = tree.Profile;
    auto before = tree.Files();
    StartFiles start = PrepareStart(query, {}, std::nullopt, {true, 10}, tree.Probe);
    CHECK(!start.Working && start.Plan.File == tree.Beside && start.Plan.MayMake && tree.Files() == before && tree.Probe.RunningThreads() == 0);
}

namespace
{

// a keeper with its own clock
struct KeeperRun
{
    explicit KeeperRun(WorkTree& tree, const std::string& data = OLD) : Tree(tree), Save(tree.Make(data)) { Keeper.Begin(Save, false, 10); }

    // until [isDone], for a while at most
    bool Until(const std::function<bool()>& isDone)
    {
        for (int pass = 0; pass < 2000; pass++)
        {
            if (isDone())
                return true;
            Now += SaveKeeper::STEP_MS;
            Keeper.Update(Tree.Probe, Now, false);
            std::this_thread::sleep_for(1ms);
        }
        return false;
    }

    WorkTree& Tree;
    std::shared_ptr<WorkingSave> Save;
    SaveKeeper Keeper;
    int64_t Now = 1;
};

}

TEST(SaveKeeper, aGameThatCantSaveIsNoticed)
{
    WorkTree tree;
    SaveTree::Write(tree.InFolder, "");
    KeeperRun run(tree, "");
    // the core tries and tries, and its file stays empty
    run.Keeper.Update(tree.Probe, 1, true);
    CHECK(!run.Keeper.IsProfileFull(SaveKeeper::STUCK_MS));
    run.Keeper.Update(tree.Probe, SaveKeeper::STUCK_MS + 2, true);
    CHECK(run.Keeper.IsProfileFull(SaveKeeper::STUCK_MS + 2));
    run.Save.reset();
    CHECK(run.Keeper.End(tree.Probe, 300ms, true).IsCutOff && tree.BackedUp().empty());
}

TEST(SaveKeeper, eachSaveOfTheGameGetsToTheRealOne)
{
    WorkTree tree;
    KeeperRun run(tree);
    for (const std::string& data : {NEW, NEWER})
    {
        SaveTree::Write(run.Save->PlayFile(), data);
        CHECK(run.Until([&] { return Text(tree.InFolder) == data && !run.Save->HasAnything(); }));
    }
    // a state load's backup goes beside the real save
    CHECK(SaveBackups().BackUp(run.Save->PlayFile(), 10) == BackupResult::Created);
    CHECK(run.Until([&] { return !run.Save->HasAnything(); }) && tree.BackedUp() == std::vector {NEWER});
    // one that comes right before the end, too; then nothing is left in the profile
    SaveTree::Write(run.Save->PlayFile(), NEW);
    run.Save.reset();
    SaveKeeper::Ending ending = run.Keeper.End(tree.Probe, 5000ms, true);
    CHECK(!ending.IsWaiting && ending.Left == ContentOf(NEW) && Text(tree.InFolder) == NEW && tree.Folders().empty());
}

TEST(SaveKeeper, whatTheGameLeftIsInTheBackupsOnce)
{
    for (bool isSaved : {true, false})
    {
        WorkTree tree;
        SaveBackups backups;
        int second = 0;
        backups.Now = [&] { return BackupTime {2026, 1, 1, 0, 0, second++}; };
        // the start's, and an older one with what the game leaves
        CHECK(backups.Add(tree.InFolder, NEW, 3) && backups.Add(tree.InFolder, OTHER, 3) && backups.Add(tree.InFolder, OLD, 3));
        KeeperRun run(tree);
        if (isSaved)
        {
            SaveTree::Write(run.Save->PlayFile(), NEW);
            CHECK(run.Until([&] { return Text(tree.InFolder) == NEW && !run.Save->HasAnything(); }));
        }
        run.Save.reset();
        run.Keeper.SetKeep(3);
        CHECK(!run.Keeper.End(tree.Probe, 5000ms, true).IsWaiting);
        std::vector<SaveBackup> now = *backups.List(tree.InFolder);
        // it's the newest now, and pushed nothing out
        CHECK(now.size() == 3 && Text(tree.Saves / "save-backups" / now[0].Name) == (isSaved ? NEW : OLD));
        std::vector<std::string> kept = tree.BackedUp();
        CHECK(std::count(kept.begin(), kept.end(), OTHER) == 1 && std::count(kept.begin(), kept.end(), NEW) == 1);
        // the next start's backup is that one
        CHECK(backups.BackUpOnDisk(tree.InFolder, 3) && tree.BackedUp().size() == 3);
    }
}

TEST(SaveKeeper, aBackupThatCantBeMadeHoldsNothingUp)
{
    WorkTree tree;
    KeeperRun run(tree);
    SaveTree::Write(tree.Saves / "save-backups", "in the way");
    CHECK(SaveBackups().BackUp(run.Save->PlayFile(), 10) == BackupResult::Created);
    // tried once, and not again and again
    CHECK(run.Until([&] { return !run.Save->Backups().empty() && run.Now > 3000; }));
    int looks = 0;
    CHECK(run.Until([&] { return ++looks > 50; }) && run.Keeper.State() == Trouble::None);
    // the game's save goes on
    SaveTree::Write(run.Save->PlayFile(), NEW);
    CHECK(run.Until([&] { return Text(tree.InFolder) == NEW && !run.Save->Waiting(); }));
    run.Save.reset();
    auto begin = std::chrono::steady_clock::now();
    CHECK(!run.Keeper.End(tree.Probe, 5000ms, false).IsWaiting && std::chrono::steady_clock::now() - begin < 1500ms);
    // it's kept for later
    CHECK(tree.Folders().size() == 1 && Text(tree.InFolder) == NEW);
    fs::remove(tree.Saves / "save-backups");
    CHECK(tree.Start().Working && tree.BackedUp() == std::vector {OLD});
}

TEST(SaveKeeper, aDriveThatReturnsWithAnotherSaveIsNotWrittenOver)
{
    for (bool isChanged : {false, true})
    {
        WorkTree tree;
        KeeperRun run(tree);
        tree.Move(tree.Saves, tree.Root / "away");
        CHECK(run.Until([&] { return run.Keeper.State() == Trouble::Away; }));
        SaveTree::Write(run.Save->PlayFile(), NEW);
        CHECK(run.Until([&] { return run.Save->Waiting() != nullptr; }) && !fs::exists(tree.Saves));
        if (isChanged)
            SaveTree::Write(tree.Root / "away" / "Game.sav", OTHER);
        tree.Move(tree.Root / "away", tree.Saves);
        CHECK(run.Until([&] { return run.Keeper.State() == (isChanged ? Trouble::Changed : Trouble::None); }));
        CHECK(Text(tree.InFolder) == (isChanged ? OTHER : NEW));
        if (!isChanged)
            continue;
        // the game goes on meanwhile, and the player may say that its save replaces the other
        SaveTree::Write(run.Save->PlayFile(), NEWER);
        CHECK(run.Until([&] { return ContentOf(*run.Save->Waiting()) == ContentOf(NEWER); }) && Text(tree.InFolder) == OTHER);
        run.Keeper.Overwrite();
        CHECK(run.Until([&] { return run.Keeper.State() == Trouble::None; }));
        CHECK(Text(tree.InFolder) == NEWER && tree.BackedUp() == std::vector {OTHER});
    }
}

TEST(SaveKeeper, aFolderThatHangsHoldsNothingUp)
{
    WorkTree tree;
    KeeperRun run(tree);
    std::promise<void> release;
    std::shared_future<void> released = release.get_future().share();
    CHECK(run.Until([&] { return tree.Probe.Start({PathToUtf8(tree.Saves), [released]() -> std::any { released.wait(); return 1; }}).has_value(); }));
    SaveTree::Write(run.Save->PlayFile(), NEW);
    CHECK(run.Until([&] { return run.Save->Waiting() != nullptr; }));
    run.Now += SaveKeeper::SILENCE_MS;
    CHECK(run.Until([&] { return run.Keeper.State() == Trouble::Away; }));
    run.Save.reset();
    auto begin = std::chrono::steady_clock::now();
    CHECK(run.Keeper.End(tree.Probe, 300ms, true).IsWaiting && std::chrono::steady_clock::now() - begin < 2000ms);
    release.set_value();
    CHECK(ListWaitingGames(tree.Profile, tree.Probe).size() == 1 && Text(tree.InFolder) == OLD);
}

}
