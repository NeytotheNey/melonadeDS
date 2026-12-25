// Which save a game starts with and when the player is asked (src/SaveDecision.h), without files
#include <algorithm>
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
    save.Content = {state == SaveState::Data ? 512ull : 0, content};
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
    record.Left = save.Content;
    record.HadData = hadData;
    for (const FoundSave& other : known)
        record.Known.push_back({other.Id, other.Content});
    return record;
}

std::optional<SaveAnswer> Pick(const SaveSearch& search, const std::optional<SaveRecord>& own, const SaveId& save = {})
{
    return SaveAnswer {save, {}, DecideSave(search, own, std::nullopt).Seen};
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
    // a save nobody said anything about yet is told, also in the settings' place
    CHECK(DecideSave(Search({InS(DATA, 1), Beside(NOTHING)}), std::nullopt, std::nullopt).Notices.size() == 1);
    CHECK(DecideSave(Search({InS(DATA, 1), Beside(NOTHING)}), Used(InS(DATA, 1)), std::nullopt).Notices.empty());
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
    // told once, and again when the settings' folder is another one
    CHECK(DecideSave(search, own, std::nullopt).Notices.empty() && !DecideSave(search, own, std::nullopt).Log.empty());
    search.Saves[0] = Save("/S2", SavePlace::SaveFolder, NOTHING);
    CHECK(DecideSave(search, own, std::nullopt).Notices.size() == 1);
}

TEST(SaveDecision, anAnswerIsOnlyForTheSavesItWasGivenFor)
{
    SaveSearch search = Search({InS(DATA, 1), Beside(DATA, 2)});
    std::optional<SaveAnswer> answer = Pick(search, std::nullopt, search.Saves[1].Id);
    search.Saves[0].Content.Hash = 5;
    CHECK(DecideSave(search, std::nullopt, answer).What == Kind::Ask);
    // nor for a new save where none may begin
    CHECK(DecideSave(search, std::nullopt, Pick(search, std::nullopt)).What == Kind::Ask);
}

TEST(SaveDecision, equalCopiesAreOneSave)
{
    CHECK(Outcome(Search({InS(DATA, 1), Beside(DATA, 1)})) == "/S/g.sav");
    // copied into the new save folder since
    CHECK(Outcome(Search({InS(DATA, 1), Beside(DATA, 1)}), Used(Beside(DATA, 1), {Beside(DATA, 1)})) == "/S/g.sav");
    // without the save folder's copy, the one used last
    CHECK(Outcome(Search({InS(NOTHING), Beside(DATA, 1), InA(DATA, 1)}), Used(InA(DATA, 1), {InA(DATA, 1)})) == "/A/g.sav");
    // then the game goes on in one of them, and both are known
    std::optional<SaveRecord> own = After(Search({InS(DATA, 1), Beside(DATA, 1)}));
    CHECK(Outcome(Search({InS(DATA, 7), Beside(DATA, 1)}), own) == "/S/g.sav");
    // until something else changes the other one
    CHECK(Outcome(Search({InS(DATA, 7), Beside(DATA, 8)}), own) == "ask");
}

TEST(SaveDecision, aKnownSaveThatChangedIsAskedAboutAgain)
{
    SaveRecord own = Used(Beside(DATA, 60), {Beside(DATA, 60), InS(DATA, 1)});
    CHECK(Outcome(Search({InS(DATA, 1), Beside(DATA, 61)}), own) == "/roms/g.sav");
    CHECK(Outcome(Search({InS(DATA, 2), Beside(DATA, 61)}), own) == "ask");
}

TEST(SaveDecision, aSaveMovedByHandIsUsedWithoutAQuestion)
{
    SaveRecord own = Used(Beside(DATA, 5), {Beside(DATA, 5)});
    SaveSearch search = Search({InS(DATA, 5), Beside(NOTHING)});
    SaveDecision decision = DecideSave(search, own, std::nullopt);
    CHECK(decision.What == Kind::Use && decision.Save == 0);
    // also with a second ROM of the name in the library
    search.Others = {{"/copy/g.nds", Status::There, std::nullopt}};
    CHECK(Outcome(search, own) == "/S/g.sav");
    CHECK(Outcome(Search({InS(DATA, 6), Beside(NOTHING)}), own) == "ask");
    CHECK(Outcome(Search({InS(DATA, 5), Beside(NOTHING), InA(DATA, 6)}), own) == "ask");
}

TEST(SaveDecision, twoDevicesWithASyncedFolder)
{
    // this one plays beside its ROM; the other device then starts anew in S
    std::optional<SaveRecord> own = After(Search({InS(NOTHING), Beside(DATA, 60)}));
    SaveSearch synced = Search({InS(DATA, 1), Beside(DATA, 60)});
    SaveDecision decision = DecideSave(synced, own, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::Several);
    CHECK(decision.Preselected >= 0 && decision.Choices[decision.Preselected].Index == 1);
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
    CHECK(decision.What == Kind::Ask && decision.Choices[decision.Preselected].Index == 2);
}

TEST(SaveDecision, theLastSaveOutOfReachIsNeverPassedOverSilently)
{
    std::optional<SaveRecord> own = Used(InA(DATA, 9), {InA(DATA, 9), Beside(DATA, 2)});
    SaveSearch away = Search({InS(NOTHING), Beside(DATA, 2), InA(AWAY)});
    SaveDecision decision = DecideSave(away, own, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::LastAway && decision.Preselected == -1);
    CHECK(decision.Choices.size() == 1 && decision.OffersNew);
    // another one taken meanwhile: asked again when the drive is back
    own = After(away, own, Pick(away, own, away.Saves[1].Id));
    CHECK(Outcome(away, own) == "/roms/g.sav");
    CHECK(Outcome(Search({InS(NOTHING), Beside(DATA, 2), InA(DATA, 9)}), own) == "ask");
    // deleted or moved by hand
    CHECK(DecideSave(Search({InS(DATA, 9), Beside(NOTHING)}), Used(Beside(DATA, 1)), std::nullopt).Reason == AskReason::LastGone);
    CHECK(DecideSave(Search({InS(NOTHING), Beside(NOTHING)}), Used(Beside(DATA)), std::nullopt).Reason == AskReason::LastGone);
}

TEST(SaveDecision, startNewAndThenTheDriveReturns)
{
    SaveSearch away = Search({InS(NOTHING), Beside(NOTHING), InA(AWAY)});
    SaveDecision decision = DecideSave(away, std::nullopt, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::FolderAway && decision.OffersNew && decision.Preselected == -1);
    for (bool hadRecord : {false, true})
    {
        std::optional<SaveRecord> own = hadRecord ? std::optional(Used(InA(DATA, 9), {InA(DATA, 9)})) : std::nullopt;
        own = After(away, own, Pick(away, own));
        CHECK(own && own->Used.File == "/S/g.sav" && !own->HadData);
        // not again while it stays away, saved or not
        CHECK(Outcome(Search({InS(EMPTY), Beside(NOTHING), InA(AWAY)}), own) == "/S/g.sav");
        CHECK(DecideSave(Search({InS(EMPTY), Beside(NOTHING), InA(AWAY)}), own, std::nullopt).IsNew);
        CHECK(Outcome(Search({InS(EMPTY), Beside(NOTHING), InA(DATA, 9)}), own) == "ask");
        own = After(Search({InS(DATA, 1), Beside(NOTHING), InA(AWAY)}), own);
        CHECK(own->HadData);
        SaveDecision back = DecideSave(Search({InS(DATA, 1), Beside(NOTHING), InA(DATA, 9)}), own, std::nullopt);
        CHECK(back.What == Kind::Ask && back.Choices.size() == 2 && back.Choices[back.Preselected].Index == 0);
    }
}

TEST(SaveDecision, anotherMissingFolderIsOnlyTold)
{
    std::optional<SaveRecord> own = Used(Beside(DATA, 2), {Beside(DATA, 2), InA(DATA, 9)});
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
    CHECK(Outcome(Search({InS(AWAY), Beside(DATA, 2)}), Used(Beside(DATA, 2), {Beside(DATA, 2)})) == "/roms/g.sav");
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
    SaveDecision decision = DecideSave(Search({InS(EMPTY), Beside(DATA, 2)}), Used(InS(DATA, 1), {InS(DATA, 1), Beside(DATA, 2)}), std::nullopt);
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
    // one in the folder that has no owner is asked about, though that game has its own
    search.Saves[0] = InS(DATA, 1);
    CHECK(Outcome(search) == "ask");
    // the other game's folder doesn't answer: its save is still its own, and nothing is wrongly refused
    search.Others[0] = {"/more/g.nds", Status::Unknown, std::nullopt};
    CHECK(Outcome(search) == "ask");
    search.Others[0].Record = Used(InS(DATA));
    CHECK(Outcome(search) == "refuse");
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
    search.Others = {{"/old/g.nds", Status::Moved, Used(InS(DATA, 1), {InS(DATA, 1), Beside(DATA, 2)})}};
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

TEST(SaveDecision, aWaitingSaveIsAskedAboutFirst)
{
    using Why = WaitingSave::Why;
    SaveRecord own = Used(InS(DATA, 1), {InS(DATA, 1)});
    SaveSearch search = Search({InS(AWAY), Beside(NOTHING)});
    search.Waiting = {{"/profile/working-saves/g.1", InS(AWAY).Id, Why::Away, {512, 2}, 100}};
    // the folder is away: the kept one has the focus, and no refusal though the settings' folder is gone
    SaveDecision decision = DecideSave(search, own, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Reason == AskReason::Waiting && !decision.OffersNew);
    CHECK(decision.Choices.size() == 1 && decision.Choices[0].IsWaiting && decision.Preselected == 0);
    SaveAnswer kept {{}, "/profile/working-saves/g.1", decision.Seen};
    decision = DecideSave(search, own, kept);
    CHECK(decision.What == Kind::Use && decision.Waiting == 0 && decision.Save == 0 && !decision.IsNew && decision.Remember->HadData);
    // changed by something else: both, the newer one focused; the other one goes to the backups
    search.Saves[0] = InS(DATA, 3);
    search.Waiting[0].Reason = Why::Changed;
    for (int64_t time : {50, 150})
    {
        search.Saves[0].Time = time;
        decision = DecideSave(search, own, std::nullopt);
        CHECK(decision.Choices.size() == 2 && decision.Choices[decision.Preselected].IsWaiting == (time < 100));
    }
    decision = DecideSave(search, own, SaveAnswer {search.Saves[0].Id, {}, decision.Seen});
    CHECK(decision.What == Kind::Use && !decision.Waiting && decision.Outdone == std::vector<size_t> {0});
    // of a save the game doesn't use anymore: no question
    own = Used(Beside(DATA, 4), {Beside(DATA, 4)});
    search = Search({InS(AWAY), Beside(DATA, 4)});
    search.Waiting = {{"/profile/working-saves/g.1", InS(AWAY).Id, Why::Away, {512, 2}, 100}};
    CHECK(Outcome(search, own) == "/roms/g.sav");
}

TEST(SaveDecision, aSaveThatACopyWaitsForIsNeverUsedUnasked)
{
    using Why = WaitingSave::Why;
    // the one used last is beside the ROM, but the equal one in the settings' folder would be used
    SaveSearch search = Search({InS(DATA, 1), Beside(DATA, 1)});
    SaveRecord own = Used(Beside(DATA, 1), {InS(DATA, 1), Beside(DATA, 1)});
    CHECK(Outcome(search, own) == "/S/g.sav");
    search.Waiting = {{"/profile/working-saves/g.1", InS(DATA).Id, Why::Failed, {512, 2}, 100}};
    CHECK(Outcome(search, own) == "ask" && DecideSave(search, own, std::nullopt).Reason == AskReason::Waiting);
    // moved by hand to where another copy waits
    search = Search({InS(DATA, 1), Beside(NOTHING)});
    CHECK(Outcome(search, own) == "/S/g.sav");
    search.Waiting = {{"/profile/working-saves/g.1", InS(DATA).Id, Why::Changed, {512, 2}, 100}};
    CHECK(Outcome(search, own) == "ask");
    // of a ROM that may be another game: nothing has the focus, and a new save can begin
    search = Search({InS(NOTHING), Beside(NOTHING), InA(AWAY)});
    search.Waiting = {{"/profile/working-saves/g.1", InA(AWAY).Id, Why::Away, {512, 2}, 100, {512, 1}, "/old/g.nds"}};
    SaveDecision decision = DecideSave(search, std::nullopt, std::nullopt);
    CHECK(decision.What == Kind::Ask && decision.Preselected == -1 && decision.OffersNew && decision.Error.find("/old/g.nds") != std::string::npos);
}

TEST(SaveDecision, aWaitingSaveCanGoToTheSettingsPlace)
{
    using Why = WaitingSave::Why;
    auto moves = [](const SaveDecision& decision)
    {
        return std::count_if(decision.Choices.begin(), decision.Choices.end(), [](const SaveDecision::Choice& choice) { return choice.IsMoved; });
    };
    const FoundSave before = InA(AWAY);
    SaveRecord own = Used(InA(DATA, 1), {InA(DATA, 1)});
    SaveSearch search = Search({InS(DATA, 5), Beside(NOTHING), before});
    search.Waiting = {{"/profile/working-saves/g.1", before.Id, Why::Away, {512, 2}, 100, {512, 1}}};
    SaveDecision decision = DecideSave(search, own, std::nullopt);
    CHECK(decision.What == Kind::Ask && moves(decision) == 1 && decision.Choices[decision.Preselected].IsWaiting && !decision.Choices[decision.Preselected].IsMoved);
    decision = DecideSave(search, own, SaveAnswer {{}, "/profile/working-saves/g.1", decision.Seen, true});
    CHECK(decision.What == Kind::Use && decision.IsMoved && decision.Save == 0 && decision.Waiting == 0 && decision.Remember->Used.File == "/S/g.sav");
    CHECK(decision.Notices.back().find("in the save folder now") != std::string::npos);
    // the place it left is known as it was
    CHECK(std::any_of(decision.Remember->Known.begin(), decision.Remember->Known.end(),
        [&](const KnownSave& known) { return known.Id.Is(before.Id) && known.Content == SaveContent {512, 1}; }));
    // not over another game's save, not to a folder that's away, and not to its own place
    search.Others = {{"/more/g.nds", Status::There, Used(InS(DATA))}};
    CHECK(moves(DecideSave(search, own, std::nullopt)) == 0 && !PlanPut(search, own).Problem.empty());
    search.Others.clear();
    CHECK(PlanPut(search, own).Problem.empty() && PlanPut(search, own).There == (SaveContent {512, 5}));
    search.Saves[0] = InS(AWAY);
    CHECK(moves(DecideSave(search, own, std::nullopt)) == 0 && !PlanPut(search, own).Problem.empty());
    search = Search({InS(AWAY), Beside(NOTHING)});
    search.Waiting = {{"/profile/working-saves/g.1", InS(AWAY).Id, Why::Away, {512, 2}, 100, {512, 1}}};
    decision = DecideSave(search, Used(InS(DATA, 1)), std::nullopt);
    CHECK(moves(decision) == 0 && decision.Error.find("Pick another save folder") != std::string::npos);
}

TEST(SaveDecision, aSaveThatSomethingElseChangedIsUsedAndTold)
{
    SaveRecord own = Used(InS(DATA, 1), {InS(DATA, 1)});
    SaveSearch search = Search({InS(DATA, 2), Beside(NOTHING)});
    SaveDecision decision = DecideSave(search, own, std::nullopt);
    CHECK(decision.What == Kind::Use && decision.Notices.size() == 1 && decision.Notices[0].find("Something else changed") != std::string::npos);
    // once: the next start has it in its record
    CHECK(DecideSave(search, decision.Remember, std::nullopt).Notices.empty());
    // not when the app itself did
    CHECK(NoteContent(own, {InS(DATA).Id, {512, 2}}) && DecideSave(search, own, std::nullopt).Notices.empty());
    CHECK(!NoteContent(own, {InA(DATA).Id, {512, 3}}) && own.Left == (SaveContent {512, 2}));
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
    CHECK(plan.States.Folders[0] == "/roms");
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

TEST(StatesDecision, eachPlaceWithStatesIsListed)
{
    SaveSearch search = Search({InS(NOTHING), Beside(NOTHING)});
    search.States = {{"/S", "place", false, true, true, false}, {"/roms", "", true, false, true, true}, {"/profile/savestates", "", false, false, true, false},
        {"/A", "place", false, false, true, true}, {"/B", "place", false, false, false, false}};
    using Folders = std::vector<std::filesystem::path>;
    StateFolders states = DecideStates(search);
    CHECK((states.Folders == Folders {"/S", "/roms", "/A"}) && states.IsSaveFolder && states.Place == "place" && states.Notice.empty());
    CHECK(states.Log.find("/B") != std::string::npos);
    // another game of the name: new ones go beside the ROM, and the ones there are stay in sight
    search.States[0].HasStates = true;
    search.Others = {{"/more/g.nds", Status::There, std::nullopt}};
    states = DecideStates(search);
    CHECK((states.Folders == Folders {"/roms", "/S", "/A"}) && !states.IsSaveFolder && !states.Notice.empty());
    search.Others[0].State = Status::Gone;
    CHECK(DecideStates(search).Folders[0] == "/S");
    // a folder that's away is never touched
    search.States[0].IsReachable = false;
    states = DecideStates(search);
    CHECK((states.Folders == Folders {"/roms", "/A"}) && !states.IsSaveFolder && !states.Notice.empty());
}

}
