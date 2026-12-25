// The working copy's way to the real save (src/WorkingSave.h, src/SaveKeeper.h, src/SaveStart.h), with a crash between any two of its steps
#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "FileUtil.h"
#include "SaveBackups.h"
#include "SaveKeeper.h"
#include "SaveStart.h"
#include "SaveTree.h"
#include "Settings.h"
#include "Test.h"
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

    std::vector<fs::path> Folders() const { return WorkingSave::FoldersIn(Profile); }

    // the contents of the real save's backups
    std::vector<std::string> BackedUp() const
    {
        std::vector<std::string> contents;
        std::error_code error;
        for (fs::directory_iterator it(Saves / "save-backups", error), end; !error && it != end; it.increment(error))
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
        save = WorkingSave::Open(folder);
        CHECK(save && save->Waiting() && *save->Waiting() == NEW && Text(save->PlayFile()) == NEW);
        save.reset();
#ifdef _WIN32
        for (const char* name : {"waiting.data.tmp", "state.json.tmp"})
            fs::remove(folder / name);
#else
        fs::permissions(folder, fs::perms::owner_all);
#endif
        (void)tree.Start();
        CHECK(Text(tree.InFolder) == NEW && tree.BackedUp() == std::vector {OLD});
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
    CHECK(ListWaitingGames(tree.Profile).empty());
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
    CHECK(save->KeepReplaced(delivery.There));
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
    save = WorkingSave::Open(tree.Folders()[0]);
    CHECK(save && BringBack(*save, false, 10) == Result::Done && Text(tree.InFolder) == NEW && !save->HasAnything());
    CHECK(IsMissing(save->Folder() / "replaced.data"));
}

#ifdef _WIN32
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
    CHECK(!WorkingSave::Open(save->Folder()) && ListWaitingGames(tree.Profile).empty());
    save.reset();
    CHECK(ListWaitingGames(tree.Profile).size() == 1 && ListWaitingGames(tree.Profile)[0].Target.File == tree.InFolder);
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
    CHECK(start.BroughtBack.size() == 1 && !start.Notices.empty());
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

TEST(SaveStart, onlyItsOwnGameSeesAWaitingSave)
{
    WorkTree tree;
    std::shared_ptr<WorkingSave> save = tree.Make(OLD);
    SaveTree::Write(save->PlayFile(), NEW);
    (void)save->Take();
    save.reset();
    // another game of the name: other files
    const fs::path other = tree.Root / "more" / "Game.nds";
    SaveTree::Write(other, "other rom");
    SaveQuery query;
    query.Rom = other;
    query.ProfileDir = tree.Profile;
    CHECK(PrepareStart(query, {}, std::nullopt, {false, 10}, tree.Probe).Search.Waiting.empty());
    CHECK(Text(tree.InFolder) == OLD && ListWaitingGames(tree.Profile).size() == 1);
    // the game itself, moved
    fs::create_directories(tree.Root / "moved");
    fs::rename(tree.Rom, tree.Root / "moved" / "Game.nds");
    query.Rom = tree.Root / "moved" / "Game.nds";
    (void)PrepareStart(query, {}, std::nullopt, {false, 10}, tree.Probe);
    CHECK(Text(tree.InFolder) == NEW);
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
    explicit KeeperRun(WorkTree& tree) : Tree(tree), Save(tree.Make(OLD)) { Keeper.Begin(Save, false, 10); }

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
    SaveKeeper::Ending ending = run.Keeper.End(tree.Probe, 5000ms);
    CHECK(!ending.IsWaiting && ending.Left == ContentOf(NEW) && Text(tree.InFolder) == NEW && tree.Folders().empty());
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
    CHECK(run.Keeper.End(tree.Probe, 300ms).IsWaiting && std::chrono::steady_clock::now() - begin < 2000ms);
    release.set_value();
    CHECK(ListWaitingGames(tree.Profile).size() == 1 && Text(tree.InFolder) == OLD);
}

}
