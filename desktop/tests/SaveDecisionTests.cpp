// Which save a game starts with and when the player is asked (src/SaveDecision.h), without files
#include <optional>
#include <string>
#include <vector>

#include "SaveDecision.h"
#include "Test.h"

using namespace Frontend;

namespace Tests
{

namespace
{

using Kind = SaveDecision::Kind;
using Status = OtherGame::Status;

FoundSave Save(const std::string& folder, SavePlace where, SaveState state, uint64_t content = 0)
{
    FoundSave save;
    save.Id = {folder + "/g.sav", where == SavePlace::Beside ? "" : "place"};
    save.Where = where;
    save.State = state;
    save.Hash = content;
    save.Size = state == SaveState::Data ? 512 : 0;
    save.Problem = state == SaveState::Unreachable ? "The save folder isn't there." : "";
    return save;
}

FoundSave InS(SaveState state, uint64_t content = 0) { return Save("/S", SavePlace::SaveFolder, state, content); }
FoundSave InA(SaveState state, uint64_t content = 0) { return Save("/A", SavePlace::Earlier, state, content); }
FoundSave Beside(SaveState state, uint64_t content = 0) { return Save("/roms", SavePlace::Beside, state, content); }

SaveSearch Search(std::vector<FoundSave> saves)
{
    SaveSearch search;
    search.Rom = "/roms/g.nds";
    search.IsTouched = true;
    search.Saves = std::move(saves);
    return search;
}

SaveRecord Used(const FoundSave& save, std::vector<FoundSave> known = {}, bool hadData = true)
{
    SaveRecord record;
    record.Used = save.Id;
    record.HadData = hadData;
    for (const FoundSave& other : known)
        record.Known.push_back(other.Id);
    return record;
}

std::optional<SaveAnswer> Pick(const SaveSearch& search, const std::optional<SaveRecord>& own, const SaveId& save = {})
{
    return SaveAnswer {save, DecideSave(search, own, std::nullopt).Seen};
}

constexpr SaveState DATA = SaveState::Data, EMPTY = SaveState::Empty, NOTHING = SaveState::Nothing, AWAY = SaveState::Unreachable;

// the file a start uses without asking, or "ask", or "refuse"
std::string Outcome(const SaveSearch& search, const std::optional<SaveRecord>& own = std::nullopt)
{
    SaveDecision decision = DecideSave(search, own, std::nullopt);
    return decision.What == Kind::Ask ? "ask" : decision.What == Kind::Refuse ? "refuse" : search.Saves[decision.Save].Id.File;
}

// what the next start remembers after [own]'s with [search], silent or with [answer]
std::optional<SaveRecord> After(const SaveSearch& search, const std::optional<SaveRecord>& own = std::nullopt, const std::optional<SaveAnswer>& answer = std::nullopt)
{
    return DecideSave(search, own, answer).Remember;
}

}

TEST(SaveDecision, untouchedSettingsAskAndRememberNothing)
{
    SaveSearch search = Search({Beside(NOTHING)});
    search.IsTouched = false;
    SaveDecision decision = DecideSave(search, std::nullopt, std::nullopt);
    CHECK(decision.What == Kind::Use && decision.Save == 0 && !decision.Remember && decision.Notices.empty() && decision.Log.empty());
}

TEST(SaveDecision, oneSaveIsUsedWhereItIs)
{
    CHECK(Outcome(Search({InS(DATA, 1), Beside(NOTHING)})) == "/S/g.sav");
    CHECK(DecideSave(Search({InS(DATA, 1), Beside(NOTHING)}), std::nullopt, std::nullopt).Notices.empty());
    CHECK(Outcome(Search({InS(NOTHING), Beside(DATA, 1)})) == "/roms/g.sav");
    CHECK(DecideSave(Search({InS(EMPTY), Beside(DATA, 1)}), std::nullopt, std::nullopt).Notices.size() == 1);
    CHECK(Outcome(Search({InS(NOTHING), Beside(NOTHING), InA(DATA, 1)})) == "/A/g.sav");
}

TEST(SaveDecision, severalWithNothingRememberedAreAskedAbout)
{
    SaveSearch search = Search({InS(DATA, 1), Beside(DATA, 2), InA(DATA, 3)});
    SaveDecision decision = DecideSave(search, std::nullopt, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::Several);
    CHECK(decision.Choices.size() == 3 && decision.Preselected == -1 && !decision.OffersNew && !decision.Remember);
    // the pick is used and kept
    std::optional<SaveRecord> own = After(search, std::nullopt, Pick(search, std::nullopt, search.Saves[1].Id));
    CHECK(own && own->Used.File == "/roms/g.sav" && own->Known.size() == 3);
    CHECK(Outcome(search, own) == "/roms/g.sav");
    CHECK(DecideSave(search, own, std::nullopt).Notices.size() == 1);
}

TEST(SaveDecision, anAnswerIsOnlyForTheSavesItWasGivenFor)
{
    SaveSearch search = Search({InS(DATA, 1), Beside(DATA, 2)});
    std::optional<SaveAnswer> answer = Pick(search, std::nullopt, search.Saves[1].Id);
    search.Saves[0].Hash = 5;
    CHECK(DecideSave(search, std::nullopt, answer).What == Kind::Ask);
    // nor for a new save where none may begin
    CHECK(DecideSave(search, std::nullopt, Pick(search, std::nullopt)).What == Kind::Ask);
}

TEST(SaveDecision, equalCopiesAreOneSave)
{
    CHECK(Outcome(Search({InS(DATA, 1), Beside(DATA, 1)})) == "/S/g.sav");
    CHECK(DecideSave(Search({InS(DATA, 1), Beside(DATA, 1)}), std::nullopt, std::nullopt).Notices.empty());
    // copied into the new save folder since
    CHECK(Outcome(Search({InS(DATA, 1), Beside(DATA, 1)}), Used(Beside(DATA), {Beside(DATA)})) == "/S/g.sav");
    // without the save folder's copy, the one used last
    CHECK(Outcome(Search({InS(NOTHING), Beside(DATA, 1), InA(DATA, 1)}), Used(InA(DATA), {InA(DATA)})) == "/A/g.sav");
    // then the game goes on in one of them, and both are known
    std::optional<SaveRecord> own = After(Search({InS(DATA, 1), Beside(DATA, 1)}));
    CHECK(Outcome(Search({InS(DATA, 7), Beside(DATA, 1)}), own) == "/S/g.sav");
}

TEST(SaveDecision, twoDevicesWithASyncedFolder)
{
    // this one plays beside its ROM; the other device then starts anew in S
    std::optional<SaveRecord> own = After(Search({InS(NOTHING), Beside(DATA, 60)}));
    SaveSearch synced = Search({InS(DATA, 1), Beside(DATA, 60)});
    SaveDecision decision = DecideSave(synced, own, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::Several);
    CHECK(decision.Preselected >= 0 && decision.Choices[decision.Preselected] == 1);
    own = After(synced, own, Pick(synced, own, synced.Saves[1].Id));
    CHECK(Outcome(synced, own) == "/roms/g.sav");
}

TEST(SaveDecision, theFolderClearedOrChangedKeepsTheSaveInUse)
{
    SaveSearch before = Search({InA(DATA, 9), Beside(DATA, 2)});
    std::optional<SaveRecord> own = After(before, std::nullopt, Pick(before, std::nullopt, before.Saves[0].Id));
    CHECK(Outcome(Search({Beside(DATA, 2), InA(DATA, 9)}), own) == "/A/g.sav");
    CHECK(Outcome(Search({InS(NOTHING), Beside(DATA, 2), InA(DATA, 9)}), own) == "/A/g.sav");
    // "Save next to ROM" switched on: the save folder comes second
    CHECK(Outcome(Search({Beside(DATA, 2), InA(DATA, 9)}), own) == "/A/g.sav");
    // another save in the new folder is asked about
    CHECK(Outcome(Search({InS(DATA, 3), Beside(DATA, 2), InA(DATA, 9)}), own) == "ask");
}

TEST(SaveDecision, anOlderBuildsNewSaveBesideTheRomIsAskedAbout)
{
    std::optional<SaveRecord> own = After(Search({InS(NOTHING), Beside(NOTHING), InA(DATA, 9)}));
    SaveDecision decision = DecideSave(Search({InS(NOTHING), Beside(DATA, 1), InA(DATA, 9)}), own, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Choices[decision.Preselected] == 2);
}

TEST(SaveDecision, theLastSaveOutOfReachIsNeverPassedOverSilently)
{
    std::optional<SaveRecord> own = Used(InA(DATA), {InA(DATA), Beside(DATA)});
    SaveSearch away = Search({InS(NOTHING), Beside(DATA, 2), InA(AWAY)});
    SaveDecision decision = DecideSave(away, own, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::LastAway && decision.Preselected == -1);
    CHECK(decision.Choices.size() == 1 && decision.OffersNew);
    // another one taken meanwhile: asked again when the drive is back
    own = After(away, own, Pick(away, own, away.Saves[1].Id));
    CHECK(Outcome(away, own) == "/roms/g.sav");
    CHECK(Outcome(Search({InS(NOTHING), Beside(DATA, 2), InA(DATA, 9)}), own) == "ask");
    // deleted or moved by hand
    CHECK(DecideSave(Search({InS(DATA, 9), Beside(NOTHING)}), Used(Beside(DATA)), std::nullopt).Reason == AskReason::LastGone);
    CHECK(DecideSave(Search({InS(NOTHING), Beside(NOTHING)}), Used(Beside(DATA)), std::nullopt).Reason == AskReason::LastGone);
}

TEST(SaveDecision, startNewAndThenTheDriveReturns)
{
    SaveSearch away = Search({InS(NOTHING), Beside(NOTHING), InA(AWAY)});
    SaveDecision decision = DecideSave(away, std::nullopt, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::FolderAway && decision.OffersNew && decision.Preselected == -1);
    for (bool hadRecord : {false, true})
    {
        std::optional<SaveRecord> own = hadRecord ? std::optional(Used(InA(DATA), {InA(DATA)})) : std::nullopt;
        own = After(away, own, Pick(away, own));
        CHECK(own && own->Used.File == "/S/g.sav" && !own->HadData);
        // not again while it stays away, saved or not
        CHECK(Outcome(Search({InS(EMPTY), Beside(NOTHING), InA(AWAY)}), own) == "/S/g.sav");
        CHECK(DecideSave(Search({InS(EMPTY), Beside(NOTHING), InA(AWAY)}), own, std::nullopt).IsNew);
        CHECK(Outcome(Search({InS(EMPTY), Beside(NOTHING), InA(DATA, 9)}), own) == "ask");
        own = After(Search({InS(DATA, 1), Beside(NOTHING), InA(AWAY)}), own);
        CHECK(own->HadData);
        SaveDecision back = DecideSave(Search({InS(DATA, 1), Beside(NOTHING), InA(DATA, 9)}), own, std::nullopt);
        CHECK(back.What == Kind::Ask && back.Choices.size() == 2 && back.Choices[back.Preselected] == 0);
    }
}

TEST(SaveDecision, anotherMissingFolderIsOnlyTold)
{
    std::optional<SaveRecord> own = Used(Beside(DATA), {Beside(DATA), InA(DATA)});
    SaveSearch away = Search({InS(NOTHING), Beside(DATA, 2), InA(AWAY)});
    SaveDecision decision = DecideSave(away, own, std::nullopt);
    CHECK(decision.What == Kind::Use && decision.Save == 1 && decision.Notices.size() == 2);
    // its save is still known when it's back, as nobody was asked
    CHECK(Outcome(Search({InS(NOTHING), Beside(DATA, 2), InA(DATA, 9)}), decision.Remember) == "/roms/g.sav");
}

TEST(SaveDecision, theSaveFolderMissingRefusesUnlessTheLastSaveIsElsewhere)
{
    CHECK(Outcome(Search({InS(AWAY), Beside(NOTHING)})) == "refuse");
    CHECK(Outcome(Search({InS(AWAY), Beside(DATA, 2)})) == "refuse");
    CHECK(Outcome(Search({InS(AWAY), Beside(NOTHING)}), Used(InS(DATA))) == "refuse");
    CHECK(Outcome(Search({InS(AWAY), Beside(DATA, 2)}), Used(Beside(DATA), {Beside(DATA)})) == "/roms/g.sav");
    SaveDecision decision = DecideSave(Search({InS(AWAY), Beside(DATA, 2)}), Used(InS(DATA)), std::nullopt);
    CHECK(decision.What == Kind::Ask && !decision.OffersNew && decision.Choices.size() == 1);
}

TEST(SaveDecision, anEmptySaveIsAskedAboutOnlyWhenThereWasOne)
{
    // a new game that hasn't saved yet
    std::optional<SaveRecord> own = After(Search({InS(NOTHING), Beside(NOTHING)}));
    CHECK(own && !own->HadData);
    CHECK(Outcome(Search({InS(EMPTY), Beside(NOTHING)}), own) == "/S/g.sav");
    CHECK(Outcome(Search({InS(NOTHING), Beside(NOTHING)}), own) == "/S/g.sav");
    // one that had something in it
    SaveDecision decision = DecideSave(Search({InS(EMPTY), Beside(DATA, 2)}), Used(InS(DATA), {InS(DATA), Beside(DATA)}), std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::LastEmpty && decision.Preselected == -1);
    // with backups, also when nothing is remembered
    FoundSave zeroed = InS(EMPTY), gone = InS(NOTHING);
    zeroed.HasBackups = gone.HasBackups = true;
    for (const FoundSave& save : {zeroed, gone})
    {
        decision = DecideSave(Search({save, Beside(NOTHING)}), std::nullopt, std::nullopt);
        CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::HasBackups && decision.OffersBackups && decision.OffersNew);
        CHECK(SaveWithBackups(Search({save, Beside(NOTHING)}), std::nullopt).Id.File == "/S/g.sav");
    }
    CHECK(Outcome(Search({zeroed, Beside(DATA, 2)})) == "ask");
    CHECK(SaveWithBackups(Search({zeroed, Beside(DATA, 2)}), std::nullopt).Id.File == "/S/g.sav");
    CHECK(SaveWithBackups(Search({gone, Beside(DATA, 2)}), std::nullopt).Id.File == "/roms/g.sav");
    CHECK(SaveWithBackups(Search({InS(DATA, 1), Beside(DATA, 2)}), Used(Beside(DATA))).Id.File == "/roms/g.sav");
}

TEST(SaveDecision, anotherGamesSaveIsNeverUsed)
{
    SaveSearch search = Search({InS(DATA, 1), Beside(NOTHING)});
    search.Others = {{"/more/g.nds", Status::There, Used(InS(DATA))}};
    CHECK(Outcome(search) == "refuse");
    search.Saves[1] = Beside(DATA, 2);
    CHECK(Outcome(search) == "/roms/g.sav");
    // no record says whose it is
    search.Others[0].Record.reset();
    CHECK(Outcome(search) == "ask");
    CHECK(PossibleOwner(search, std::nullopt, search.Saves[0]) == "/more/g.nds" && PossibleOwner(search, std::nullopt, search.Saves[1]).empty());
    search.Saves[1] = Beside(NOTHING);
    CHECK(Outcome(search) == "refuse");
    CHECK(Outcome(search, Used(InS(DATA), {InS(DATA)})) == "/S/g.sav");
    // nor does a new one begin under a name both have
    search.Saves[0] = InS(NOTHING);
    CHECK(Outcome(search) == "refuse");
    search.Others[0].Record = Used(Save("/more", SavePlace::Beside, DATA));
    CHECK(Outcome(search) == "/S/g.sav");
}

TEST(SaveDecision, aGameThatIsGoneMakesASaveUncertainOnly)
{
    SaveSearch search = Search({InS(DATA, 1), Beside(NOTHING)});
    search.Others = {{"/old/g.nds", Status::Gone, std::nullopt}};
    SaveDecision decision = DecideSave(search, std::nullopt, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::MaybeAnothers && decision.Preselected == -1);
    std::optional<SaveRecord> own = After(search, std::nullopt, Pick(search, std::nullopt, search.Saves[0].Id));
    CHECK(Outcome(search, own) == "/S/g.sav");
    // both say it's theirs: asked, and the answer ends the other's record
    search.Others[0] = {"/old/g.nds", Status::There, Used(InS(DATA))};
    decision = DecideSave(search, own, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::MaybeAnothers);
    CHECK((DecideSave(search, own, Pick(search, own, search.Saves[0].Id)).TakesOver == std::vector<std::string> {"/old/g.nds"}));
}

TEST(SaveDecision, aMovedRomKeepsItsSave)
{
    SaveSearch search = Search({InS(DATA, 1), Beside(DATA, 2)});
    search.Others = {{"/old/g.nds", Status::Moved, Used(InS(DATA), {InS(DATA), Beside(DATA)})}};
    SaveDecision decision = DecideSave(search, std::nullopt, std::nullopt);
    CHECK(decision.What == Kind::Use && decision.Save == 0 && decision.TakesOver.size() == 1);
}

TEST(SaveDecision, secondCopiesWithTheirOwnSavesStart)
{
    SaveSearch search = Search({Beside(DATA, 1), InS(NOTHING)});
    search.Others = {{"/copy/g.nds", Status::There, std::nullopt}};
    CHECK(Outcome(search) == "/roms/g.sav");
    search.Saves[0] = Beside(NOTHING);
    CHECK(Outcome(search) == "/roms/g.sav");
}

TEST(SaveDecision, theSamePathOnAnotherDriveIsAnotherSave)
{
    FoundSave onDrive = InA(AWAY), below = InA(DATA, 1);
    onDrive.Id = {"/S/g.sav", "."};
    below.Id = {"/S/g.sav", "mnt/S"};
    SaveRecord own = Used(onDrive);
    CHECK(Outcome(Search({below, Beside(NOTHING), onDrive}), own) == "ask");
    own.Used.Place.clear();
    CHECK(Outcome(Search({below, Beside(NOTHING)}), own) == "/S/g.sav");
}

TEST(SaveDecision, aSaveKeptByTheAppTurnsUpNext)
{
    std::optional<SaveRecord> own = Used(InS(DATA), {InS(DATA)});
    SaveSearch search = Search({InS(DATA, 1), Beside(NOTHING), Save("/profile/kept-saves/g", SavePlace::Kept, DATA, 2)});
    SaveDecision decision = DecideSave(search, own, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Choices[decision.Preselected] == 2);
    // once decided, it's a save like the others
    own = After(search, own, Pick(search, own, search.Saves[0].Id));
    CHECK(Outcome(search, own) == "/S/g.sav");
}

TEST(SaveDecision, theTextsSayWhatHappens)
{
    std::string text = DecideSave(Search({InS(NOTHING), Beside(NOTHING), InA(AWAY)}), std::nullopt, std::nullopt).Error;
    CHECK(text.find("/A") != std::string::npos && text.find("asks again when the folder is back") != std::string::npos);
    CHECK(text.find("Forget") != std::string::npos);
    SaveSearch search = Search({InS(DATA, 1), Beside(NOTHING)});
    search.Others = {{"/more/g.nds", Status::There, Used(InS(DATA))}};
    text = DecideSave(search, std::nullopt, std::nullopt).Error;
    CHECK(text.find("used by /more/g.nds") != std::string::npos && text.find("Rename this game's ROM file") != std::string::npos);
}

TEST(StartPlan, savAndStateDirWinByThemselves)
{
    SaveSearch search = Search({InS(AWAY), Beside(NOTHING)});
    search.States = {{"/S", "place", false, true, false, false}, {"/roms", "", true, false, true, false}};
    StartRequest request;
    CHECK(PlanStart(search, std::nullopt, std::nullopt, request).Save.What == Kind::Refuse);
    request.SavArg = "/own.sav";
    StartPlan plan = PlanStart(search, std::nullopt, std::nullopt, request);
    CHECK(plan.Save.What == Kind::Use && plan.File == "/own.sav" && plan.MayMake && !plan.Save.Remember && plan.CopyFrom.empty());
    CHECK(plan.States.Folders[0] == "/S");
    request.StateDirArg = "/states";
    plan = PlanStart(search, std::nullopt, std::nullopt, request);
    CHECK(plan.States.Folders == std::vector<std::filesystem::path> {"/states"} && !plan.States.IsSaveFolder);
}

TEST(StartPlan, aTestRunCopiesTheSaveInUse)
{
    SaveSearch search = Search({InS(NOTHING), Beside(NOTHING), InA(DATA, 1)});
    search.States = {{"/S", "place", false, true, true, false}};
    StartRequest request;
    request.TestSave = "/tmp/p/saves/g.sav";
    request.TestStates = "/tmp/p/states";
    StartPlan plan = PlanStart(search, std::nullopt, std::nullopt, request);
    CHECK(plan.CopyFrom == "/A/g.sav" && plan.File == request.TestSave && plan.MayMake);
    CHECK(plan.States.Folders == std::vector<std::filesystem::path> {request.TestStates});
    request.SavArg = "/own.sav";
    plan = PlanStart(search, std::nullopt, std::nullopt, request);
    CHECK(plan.File == "/own.sav" && plan.CopyFrom.empty());
}

TEST(StartPlan, onlyANewSaveMayBeMadeWithASaveFolder)
{
    SaveSearch search = Search({InS(NOTHING), Beside(DATA, 1)});
    search.States = {{"/roms", "", true, false, true, false}};
    CHECK(!PlanStart(search, std::nullopt, std::nullopt, {}).MayMake);
    search.IsTouched = false;
    CHECK(PlanStart(search, std::nullopt, std::nullopt, {}).MayMake);
}

TEST(StatesDecision, eachPlaceWithStatesIsListedAndNoneIsShared)
{
    SaveSearch search = Search({InS(NOTHING), Beside(NOTHING)});
    search.States = {{"/S", "place", false, true, true, false}, {"/roms", "", true, false, true, true}, {"/profile/savestates", "", false, false, true, false},
        {"/A", "place", false, false, true, true}, {"/B", "place", false, false, false, false}};
    using Folders = std::vector<std::filesystem::path>;
    StateFolders states = DecideStates(search);
    CHECK((states.Folders == Folders {"/S", "/roms", "/A"}) && states.IsSaveFolder && states.Place == "place" && states.Notice.empty());
    CHECK(states.Log.find("/B") != std::string::npos);
    // another game of the name: beside the ROM instead of a refused start
    search.Others = {{"/more/g.nds", Status::There, std::nullopt}};
    states = DecideStates(search);
    CHECK(states.Folders == Folders {"/roms"} && !states.IsSaveFolder && !states.Notice.empty());
    search.Others[0].State = Status::Gone;
    CHECK(DecideStates(search).Folders.size() == 3);
}

}
