#include "SaveDecision.h"

#include <algorithm>

#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

enum class Ownership { Ours, MaybeGone, MaybeOther, Shared, Other };

// Whose save it is by the records; without one, a game of the same name makes it uncertain.
Ownership OwnerOf(const SaveSearch& search, const std::optional<SaveRecord>& own, const FoundSave& save, const OtherGame** who)
{
    *who = nullptr;
    // the save beside the ROM is as it always was
    if (save.Where == SavePlace::Beside && !save.IsOtherSpelling)
        return Ownership::Ours;
    const bool isOurs = own && own->Used.Is(save.Id);
    const OtherGame* maybe = nullptr;
    for (const OtherGame& other : search.Others)
    {
        if (other.State == OtherGame::Status::Moved)
            continue;
        const bool isThere = other.State == OtherGame::Status::There;
        if (other.Record && other.Record->Used.Is(save.Id) && isThere)
        {
            *who = &other;
            return isOurs ? Ownership::Shared : Ownership::Other;
        }
        // one with a save elsewhere hasn't this one
        if ((!other.Record || other.Record->Used.Is(save.Id)) && (!maybe || (isThere && maybe->State != OtherGame::Status::There)))
            maybe = &other;
    }
    if (isOurs || !maybe)
        return Ownership::Ours;
    *who = maybe;
    return maybe->State == OtherGame::Status::There ? Ownership::MaybeOther : Ownership::MaybeGone;
}

struct Choice
{
    size_t Save;
    // the saves with the same content, this one too
    std::vector<size_t> Copies;
};

// the saves that differ, each by the copy to use: the settings' place, else the one used last, else the first
std::vector<Choice> DifferentSaves(const std::vector<FoundSave>& saves, const std::vector<size_t>& usable, int last)
{
    std::vector<Choice> choices;
    for (size_t i : usable)
    {
        auto same = std::find_if(choices.begin(), choices.end(), [&](const Choice& choice)
        {
            return saves[choice.Save].Hash == saves[i].Hash && saves[choice.Save].Size == saves[i].Size;
        });
        if (same == choices.end())
            choices.push_back({i, {i}});
        else
        {
            same->Copies.push_back(i);
            if ((int)i == last && same->Save != 0)
                same->Save = i;
        }
    }
    return choices;
}

std::string SeenText(const SaveSearch& search)
{
    std::string text;
    for (const FoundSave& save : search.Saves)
        text += save.Id.File + "|" + save.Id.Place + "|" + std::to_string((int)save.State) + "|" + std::to_string(save.Size) + "|"
            + std::to_string(save.Hash) + "\n";
    return text;
}

std::string FolderOf(const FoundSave& save)
{
    return PathToUtf8(PathFromUtf8(save.Id.File).parent_path());
}

std::string ProblemText(const FoundSave& save)
{
    return save.Problem + "\n\n" + (save.Problem.find("save folder") != std::string::npos ? FolderOf(save) : save.Id.File);
}

std::string SharedError(const FoundSave& save, const OtherGame& other, bool isNew)
{
    if (isNew)
        return "Another game has the same file name, so both would use one save in the save folder:\n\n" + other.Rom
            + "\n\nRename one of the two ROM files, together with the save it has.";
    if (other.Record && other.Record->Used.Is(save.Id))
        return "The save with this game's name belongs to another game:\n\n" + save.Id.File + "\n\nused by " + other.Rom
            + "\n\nRename this game's ROM file, so it gets a save of its own.";
    return "Another game has the same file name, and the save can be either's:\n\n" + save.Id.File + "\n\nThe other game is " + other.Rom
        + "\n\nRename the ROM file of the one it doesn't belong to.";
}

const char* ReasonText(AskReason reason)
{
    switch (reason)
    {
    case AskReason::Several: return "This game has more than one save. Which one should it use?";
    case AskReason::LastAway: return "The save this game used last can't be reached now:";
    case AskReason::LastGone: return "The save this game used last isn't there anymore:";
    case AskReason::LastEmpty: return "The save this game used last is empty now:";
    case AskReason::HasBackups: return "This game's save is empty or gone, but there are backups of it.";
    case AskReason::FolderAway: return "No save was found for this game, but it may have one in a folder that can't be reached now:";
    case AskReason::MaybeAnothers: return "This save has the game's name, but it may be another game's:";
    case AskReason::None: break;
    }
    return "";
}

// what the rules look at: the usable saves by content, and what became of the one used last
struct Facts
{
    std::vector<size_t> Usable;
    std::vector<Choice> Choices;
    // the index of the save used last, -1 without one
    int Last = -1;
    bool IsLastFine = false, IsLastBegun = false;
};

Facts FactsOf(const SaveSearch& search, const std::optional<SaveRecord>& own)
{
    const std::vector<FoundSave>& saves = search.Saves;
    Facts facts;
    for (size_t i = 0; own && i < saves.size(); i++)
    {
        if (facts.Last < 0 && own->Used.Is(saves[i].Id))
            facts.Last = (int)i;
    }
    // a new save the game never wrote to, and whose file is gone, says nothing
    if (facts.Last >= 0 && saves[facts.Last].State == SaveState::Nothing && !own->HadData)
        facts.Last = -1;
    for (size_t i = 0; i < saves.size(); i++)
    {
        const OtherGame* who;
        if (saves[i].State == SaveState::Data && OwnerOf(search, own, saves[i], &who) != Ownership::Other)
            facts.Usable.push_back(i);
    }
    facts.Choices = DifferentSaves(saves, facts.Usable, facts.Last);
    facts.IsLastFine = facts.Last >= 0 && saves[facts.Last].State == SaveState::Data;
    facts.IsLastBegun = facts.Last >= 0 && saves[facts.Last].State == SaveState::Empty && !own->HadData;
    return facts;
}

AskReason ReasonToAsk(const SaveSearch& search, const std::optional<SaveRecord>& own, const Facts& facts)
{
    const std::vector<FoundSave>& saves = search.Saves;
    if (facts.Last >= 0)
    {
        const FoundSave& last = saves[facts.Last];
        const OtherGame* who;
        if (last.State == SaveState::Unreachable)
            return AskReason::LastAway;
        if (last.State == SaveState::Nothing)
            return AskReason::LastGone;
        if (last.State == SaveState::Empty && !facts.IsLastBegun)
            return AskReason::LastEmpty;
        if (last.State == SaveState::Data && OwnerOf(search, own, last, &who) == Ownership::Shared)
            return AskReason::MaybeAnothers;
        for (const Choice& choice : facts.Choices)
        {
            bool isKnown = std::any_of(choice.Copies.begin(), choice.Copies.end(), [&](size_t copy)
            {
                return (int)copy == facts.Last
                    || std::any_of(own->Known.begin(), own->Known.end(), [&](const SaveId& known) { return known.Is(saves[copy].Id); });
            });
            if (!isKnown)
                return AskReason::Several;
        }
        return AskReason::None;
    }
    if (facts.Choices.size() > 1)
        return AskReason::Several;
    if (std::any_of(saves.begin(), saves.end(), [](const FoundSave& save) { return save.State == SaveState::Empty && save.HasBackups; }))
        return AskReason::HasBackups;
    if (facts.Choices.empty())
    {
        if (std::any_of(saves.begin(), saves.end(), [](const FoundSave& save) { return save.State == SaveState::Nothing && save.HasBackups; }))
            return AskReason::HasBackups;
        bool isAway = std::any_of(saves.begin() + 1, saves.end(), [](const FoundSave& save) { return save.State == SaveState::Unreachable; });
        return isAway ? AskReason::FolderAway : AskReason::None;
    }
    const OtherGame* who;
    return OwnerOf(search, own, saves[facts.Choices[0].Save], &who) == Ownership::MaybeGone ? AskReason::MaybeAnothers : AskReason::None;
}

void AddNotices(SaveDecision& decision, const SaveSearch& search, const Facts& facts)
{
    const FoundSave& used = search.Saves[decision.Save];
    const std::string place = PlaceText(used.Where);
    if (decision.IsNew)
        decision.Notices.push_back("No save found: a new one " + place);
    else if (facts.Choices.size() > 1)
        decision.Notices.push_back("Several saves found: using the one " + place);
    else if (decision.Save != 0)
        decision.Notices.push_back("Using the save " + place);
    bool isSaveFolderAway = false, isEarlierAway = false;
    for (const FoundSave& save : search.Saves)
    {
        bool isAway = save.State == SaveState::Unreachable;
        isSaveFolderAway = isSaveFolderAway || (isAway && save.Where == SavePlace::SaveFolder);
        isEarlierAway = isEarlierAway || (isAway && save.Where == SavePlace::Earlier);
    }
    if (isSaveFolderAway)
        decision.Notices.push_back("The save folder can't be reached");
    if (isEarlierAway)
        decision.Notices.push_back("An earlier save folder can't be reached");

    std::string log = decision.IsNew ? "a new one in " : "using ";
    log += "\"" + used.Id.File + "\"";
    for (size_t i = 0; i < search.Saves.size(); i++)
    {
        const FoundSave& save = search.Saves[i];
        if (i != decision.Save && save.State == SaveState::Data)
            log += "; left as it is: \"" + save.Id.File + "\"";
        else if (save.State == SaveState::Unreachable)
            log += "; can't be reached: \"" + save.Id.File + "\"";
    }
    if (!decision.Notices.empty())
        decision.Log = log;
}

// The record of a start with [used]: a missing folder's saves stay known, unless the player was asked, so they're asked about when it's back.
SaveRecord RecordOf(const SaveSearch& search, const std::optional<SaveRecord>& own, size_t used, bool wasAsked)
{
    SaveRecord record;
    record.Used = search.Saves[used].Id;
    record.HadData = search.Saves[used].State == SaveState::Data;
    record.RomSize = search.RomSize;
    record.RomTime = search.RomTime;
    for (const FoundSave& save : search.Saves)
    {
        if (save.State == SaveState::Data)
            record.Known.push_back(save.Id);
    }
    if (!own || wasAsked)
        return record;
    for (const SaveId& known : own->Known)
    {
        auto now = std::find_if(search.Saves.begin(), search.Saves.end(), [&](const FoundSave& save) { return save.Id.Is(known); });
        if (now == search.Saves.end() || now->State == SaveState::Unreachable)
            record.Known.push_back(known);
    }
    return record;
}

// the record of this ROM from before it was moved, when it's of a save that was found
std::optional<SaveRecord> MovedRecord(const SaveSearch& search)
{
    for (const OtherGame& other : search.Others)
    {
        if (other.State != OtherGame::Status::Moved || !other.Record)
            continue;
        if (std::any_of(search.Saves.begin(), search.Saves.end(), [&](const FoundSave& save) { return other.Record->Used.Is(save.Id); }))
            return other.Record;
    }
    return std::nullopt;
}

SaveDecision Use(const SaveSearch& search, const std::optional<SaveRecord>& own, const Facts& facts, size_t save, bool wasAsked)
{
    SaveDecision decision;
    decision.Save = save;
    decision.IsNew = search.Saves[save].State != SaveState::Data;
    AddNotices(decision, search, facts);
    decision.Remember = RecordOf(search, own, save, wasAsked);
    for (const OtherGame& other : search.Others)
    {
        if (other.Record && other.Record->Used.Is(search.Saves[save].Id))
            decision.TakesOver.push_back(other.Rom);
    }
    return decision;
}

std::string AskText(const SaveSearch& search, const std::optional<SaveRecord>& own, const Facts& facts, const SaveDecision& decision)
{
    std::string text = ReasonText(decision.Reason);
    if (decision.Reason == AskReason::Several && facts.Last >= 0)
        text = "Another save of this game turned up. Which one should it use?";
    if (decision.Reason == AskReason::LastAway || decision.Reason == AskReason::LastGone || decision.Reason == AskReason::LastEmpty)
        text += "\n" + search.Saves[facts.Last].Id.File;
    if (decision.Reason == AskReason::MaybeAnothers)
    {
        size_t asked = facts.Last >= 0 ? (size_t)facts.Last : facts.Choices[0].Save;
        text += "\n" + PossibleOwner(search, own, search.Saves[asked]);
    }
    if (decision.Reason == AskReason::FolderAway)
    {
        for (const FoundSave& save : search.Saves)
            text += save.State == SaveState::Unreachable ? "\n" + FolderOf(save) : "";
    }
    if (decision.Reason == AskReason::FolderAway || decision.Reason == AskReason::LastAway)
        text += "\n\nConnect its drive to use that save. If you start with another one, the app asks again when the folder is back.";
    if (decision.Reason == AskReason::FolderAway)
        text += " Is the folder gone for good? Settings > Saves and rewind has Forget for it.";
    return text;
}

// [decision] with its Reason, as the question to the player
SaveDecision Ask(const SaveSearch& search, const std::optional<SaveRecord>& own, const Facts& facts, SaveDecision decision, bool mayBeNew)
{
    decision.What = SaveDecision::Kind::Ask;
    for (const Choice& choice : facts.Choices)
    {
        const FoundSave& save = search.Saves[choice.Save];
        const bool isLast = facts.IsLastFine && std::count(choice.Copies.begin(), choice.Copies.end(), (size_t)facts.Last);
        // what the app kept is newer than the save it couldn't write
        const bool isKeptNow = save.Where == SavePlace::Kept && own
            && std::none_of(own->Known.begin(), own->Known.end(), [&](const SaveId& known) { return known.Is(save.Id); });
        if (isKeptNow || (isLast && decision.Preselected < 0))
            decision.Preselected = (int)decision.Choices.size();
        decision.Choices.push_back(choice.Save);
    }
    if (decision.Reason == AskReason::MaybeAnothers)
        decision.Preselected = -1;
    decision.OffersNew = mayBeNew;
    decision.OffersBackups = std::any_of(search.Saves.begin(), search.Saves.end(), [](const FoundSave& save) { return save.HasBackups; });
    decision.Error = AskText(search, own, facts, decision);
    decision.Log = "the player has to pick a save";
    for (size_t choice : decision.Choices)
        decision.Log += "; found \"" + search.Saves[choice].Id.File + "\"";
    if (facts.Last >= 0)
        decision.Log += "; last used \"" + search.Saves[facts.Last].Id.File + "\"";
    return decision;
}

}

const char* PlaceText(SavePlace place)
{
    switch (place)
    {
    case SavePlace::Beside: return "beside the ROM";
    case SavePlace::SaveFolder: return "in the save folder";
    case SavePlace::Earlier: return "in an earlier save folder";
    case SavePlace::Kept: return "kept by the app";
    }
    return "";
}

std::string PossibleOwner(const SaveSearch& search, const std::optional<SaveRecord>& own, const FoundSave& save)
{
    const OtherGame* who;
    return OwnerOf(search, own, save, &who) != Ownership::Ours && who ? who->Rom : "";
}

SaveDecision DecideSave(const SaveSearch& search, const std::optional<SaveRecord>& stored, const std::optional<SaveAnswer>& answer)
{
    if (!search.IsTouched)
        return {};
    const std::optional<SaveRecord> own = stored ? stored : MovedRecord(search);
    const FoundSave& settings = search.Saves[0];
    const Facts facts = FactsOf(search, own);

    // a new save needs the settings' place, and in a folder a name no other game has there
    const OtherGame* namesake = nullptr;
    if (settings.Where != SavePlace::Beside && !(own && own->Used.Is(settings.Id)))
    {
        for (const OtherGame& other : search.Others)
        {
            if (other.State == OtherGame::Status::There && (!other.Record || other.Record->Used.Is(settings.Id)))
                namesake = &other;
        }
    }
    const bool mayBeNew = (settings.State == SaveState::Nothing || settings.State == SaveState::Empty) && !namesake;
    SaveDecision decision;
    decision.Seen = SeenText(search);
    if (answer && answer->Seen == decision.Seen)
    {
        if (answer->Picked.File.empty() && mayBeNew)
            return Use(search, own, facts, 0, true);
        for (size_t i : facts.Usable)
        {
            if (answer->Picked.File == search.Saves[i].Id.File && answer->Picked.Is(search.Saves[i].Id))
                return Use(search, own, facts, i, true);
        }
    }

    auto refuse = [&](const std::string& why, const std::string& log)
    {
        decision.What = SaveDecision::Kind::Refuse;
        decision.Error = why;
        decision.Log = log;
        return decision;
    };
    decision.Reason = ReasonToAsk(search, own, facts);
    const bool isLastUsable = facts.IsLastFine || facts.IsLastBegun;
    const bool isAskedAboutLast = facts.Last >= 0 && decision.Reason != AskReason::None && !facts.Choices.empty();
    if (settings.State == SaveState::Unreachable && !isLastUsable && !isAskedAboutLast)
        return refuse(ProblemText(settings), "\"" + settings.Id.File + "\" can't be reached");
    if (decision.Reason != AskReason::None)
        return Ask(search, own, facts, decision, mayBeNew);

    if (facts.IsLastFine)
    {
        for (const Choice& choice : facts.Choices)
        {
            if (std::count(choice.Copies.begin(), choice.Copies.end(), (size_t)facts.Last))
                return Use(search, own, facts, choice.Save, false);
        }
    }
    if (facts.IsLastBegun)
        return Use(search, own, facts, (size_t)facts.Last, false);
    if (!facts.Choices.empty())
    {
        const OtherGame* who;
        const FoundSave& only = search.Saves[facts.Choices[0].Save];
        if (OwnerOf(search, own, only, &who) == Ownership::MaybeOther)
            return refuse(SharedError(only, *who, false), "\"" + only.Id.File + "\" may be the save of \"" + who->Rom + "\"");
        return Use(search, own, facts, facts.Choices[0].Save, false);
    }
    if (namesake)
        return refuse(SharedError(settings, *namesake, settings.State != SaveState::Data),
            "\"" + settings.Id.File + "\" would be shared with \"" + namesake->Rom + "\"");
    return Use(search, own, facts, 0, false);
}

const FoundSave& SaveWithBackups(const SaveSearch& search, const std::optional<SaveRecord>& stored)
{
    const std::optional<SaveRecord> own = stored ? stored : MovedRecord(search);
    const Facts facts = FactsOf(search, own);
    const std::vector<FoundSave>& saves = search.Saves;
    if (facts.Last >= 0 && (facts.IsLastFine || saves[facts.Last].HasBackups))
        return saves[facts.Last];
    auto first = [&](auto&& isIt) { return std::find_if(saves.begin(), saves.end(), isIt); };
    auto empty = first([](const FoundSave& save) { return save.State == SaveState::Empty && save.HasBackups; });
    if (empty != saves.end())
        return *empty;
    if (!facts.Usable.empty())
        return saves[facts.Usable[0]];
    auto gone = first([](const FoundSave& save) { return save.HasBackups; });
    return gone != saves.end() ? *gone : saves[0];
}

StateFolders DecideStates(const SaveSearch& search)
{
    StateFolders states;
    const bool hasNamesake = std::any_of(search.Others.begin(), search.Others.end(),
        [](const OtherGame& other) { return other.State == OtherGame::Status::There; });
    for (const FoundStates& found : search.States)
    {
        const bool isFirst = &found == &search.States[0];
        const std::string name = "\"" + PathToUtf8(found.Folder) + "\"";
        if (!found.IsBeside && hasNamesake)
        {
            if (isFirst)
                states.Notice = "Save states go beside the ROM: another game has its name";
            if (isFirst || found.HasStates)
                states.Log += name + " isn't used, as another game has this name; ";
        }
        else if (isFirst || found.IsBeside)
        {
            // beside the ROM also when the settings' place can't be used
            if (states.Folders.empty() || found.HasStates)
                states.Folders.push_back(found.Folder);
            if (states.Folders.size() == 1 && isFirst)
            {
                states.Place = found.Place;
                states.IsSaveFolder = found.IsSaveFolder;
            }
            if (!isFirst && states.Folders.size() > 1)
                states.Log += "also listing the ones in " + name + "; ";
        }
        else if (!found.IsReachable)
            states.Log += "states in " + name + " can't be listed, as it can't be reached; ";
        else if (found.HasStates)
        {
            states.Folders.push_back(found.Folder);
            states.Log += "also listing the ones in " + name + "; ";
        }
    }
    if (!states.Log.empty())
        states.Log += "new ones go to \"" + PathToUtf8(states.Folders[0]) + "\"";
    return states;
}

StartPlan PlanStart(const SaveSearch& search, const std::optional<SaveRecord>& own, const std::optional<SaveAnswer>& answer,
    const StartRequest& request)
{
    StartPlan plan;
    if (!request.SavArg.empty())
    {
        plan.File = request.SavArg;
        plan.MayMake = true;
    }
    else
    {
        plan.Save = DecideSave(search, own, answer);
        plan.File = PathFromUtf8(search.Saves[plan.Save.Save].Id.File);
        plan.MayMake = !search.IsTouched;
        if (!request.TestSave.empty())
        {
            plan.CopyFrom = plan.File;
            plan.File = request.TestSave;
            plan.MayMake = true;
        }
    }
    if (!request.StateDirArg.empty())
        plan.States.Folders = {request.StateDirArg};
    else if (!request.TestStates.empty())
        plan.States.Folders = {request.TestStates};
    else
        plan.States = DecideStates(search);
    return plan;
}

}
