#include "SaveDecision.h"

#include <algorithm>

#ifdef _WIN32
#include "SaveLocations.h"
#endif
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

#ifdef _WIN32
bool SaveId::Is(const SaveId& other) const
{
    return IsSamePath(File, other.File) && (Place == other.Place || Place.empty() || other.Place.empty());
}
#endif

void AddContent(std::vector<SaveContent>& contents, const SaveContent& content)
{
    // more than a game saves while its folder is away
    constexpr size_t MAX_CONTENTS = 64;
    std::erase(contents, content);
    if (contents.size() >= MAX_CONTENTS)
        contents.erase(contents.begin());
    contents.push_back(content);
}

bool NoteContent(SaveRecord& record, const KnownSave& save, int64_t time, const std::vector<SaveContent>& before)
{
    // (of a save the game doesn't use, the player hears that it's another one now)
    if (!record.Used.Is(save.Id))
        return false;
    AddContent(record.Earlier, record.Left);
    for (const SaveContent& content : before)
        AddContent(record.Earlier, content);
    std::erase(record.Earlier, save.Content);
    record.Left = save.Content;
    record.LeftTime = time;
    record.HadData = record.HadData || save.Content.Size > 0;
    for (KnownSave& known : record.Known)
    {
        if (known.Id.Is(save.Id))
            known.Content = save.Content;
    }
    return true;
}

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
    const bool isOurs = own && save.Is(own->Used);
    const OtherGame* maybe = nullptr;
    bool isMaybeThere = false;
    for (const OtherGame& other : search.Others)
    {
        if (other.State == OtherGame::Status::Moved)
            continue;
        const bool isUser = other.Record && !other.Record->IsTaken && save.Is(other.Record->Used);
        if (isUser && other.State != OtherGame::Status::Gone)
        {
            *who = &other;
            return isOurs ? Ownership::Shared : Ownership::Other;
        }
        // one that's there and has no record could use it at any time; the others only make it uncertain
        const bool isThere = other.State == OtherGame::Status::There && !other.Record;
        if (!maybe || (isThere && !isMaybeThere))
        {
            maybe = &other;
            isMaybeThere = isThere;
        }
    }
    *who = maybe;
    if (isOurs || !maybe)
        return isOurs && own->IsTaken ? Ownership::Shared : Ownership::Ours;
    return isMaybeThere ? Ownership::MaybeOther : Ownership::MaybeGone;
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
            return saves[choice.Save].Content == saves[i].Content;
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
        text += save.Id.File + "|" + save.Id.Place + "|" + std::to_string((int)save.State) + "|" + std::to_string(save.Content.Size) + "|"
            + std::to_string(save.Content.Hash) + "\n";
    for (const WaitingSave& waiting : search.Waiting)
        text += PathToUtf8(waiting.Folder) + "|" + std::to_string((int)waiting.Reason) + "|" + std::to_string(waiting.Content.Hash) + "\n";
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
    if (other.Record && save.Is(other.Record->Used))
        return "The save with this game's name belongs to another game:\n\n" + save.Id.File + "\n\nused by " + other.Rom
            + "\n\nRename this game's ROM file, so it gets a save of its own.";
    return "Another game has the same file name, and the save can be either's:\n\n" + save.Id.File + "\n\nThe other game is " + other.Rom
        + "\n\nRename the ROM file of the one it doesn't belong to.";
}

const char* ReasonText(AskReason reason)
{
    switch (reason)
    {
    case AskReason::Waiting: return "The game saved something that isn't in its save yet:";
    case AskReason::Several: return "This game has more than one save. Which one should it use?";
    case AskReason::LastAway: return "The save this game used last can't be reached now:";
    case AskReason::LastGone: return "The save this game used last isn't there anymore:";
    case AskReason::LastEmpty: return "The save this game used last is empty now:";
    case AskReason::LastOlder: return "Something else changed the save this game used last, and what's there now is blank or looks older:";
    case AskReason::HasBackups: return "This game's save is empty or gone, but there are backups of it:";
    case AskReason::FolderAway: return "No save was found for this game, but it may have one in a folder that can't be reached now:";
    case AskReason::MaybeAnothers: return "This save may be another game's:";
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

int IndexOf(const SaveSearch& search, const SaveId& id)
{
    for (size_t i = 0; i < search.Saves.size(); i++)
    {
        if (search.Saves[i].Is(id))
            return (int)i;
    }
    return -1;
}

const FoundSave* FirstWithBackups(const SaveSearch& search)
{
    auto first = [&](SaveState state)
    {
        auto save = std::find_if(search.Saves.begin(), search.Saves.end(), [&](const FoundSave& found) { return found.State == state && found.HasBackups; });
        return save != search.Saves.end() ? &*save : nullptr;
    };
    const FoundSave* empty = first(SaveState::Empty);
    return empty ? empty : first(SaveState::Nothing);
}

Facts FactsOf(const SaveSearch& search, const std::optional<SaveRecord>& own)
{
    const std::vector<FoundSave>& saves = search.Saves;
    Facts facts;
    facts.Last = own ? IndexOf(search, own->Used) : -1;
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

// something else changed the save used last, and not by going on with it
bool IsOlder(const SaveRecord& own, const FoundSave& last)
{
    const SaveContent& now = last.Content;
    return own.Left.Size > 0 && now != own.Left && (last.Time < own.LeftTime || std::count(own.Earlier.begin(), own.Earlier.end(), now)
        || (now.IsBlank() && !own.Left.IsBlank()));
}

// the save that this ROM's file used last under another path, when that's found and isn't what [own] has
bool HasOtherPath(const SaveSearch& search, const SaveRecord& own, const FoundSave& last)
{
    return std::any_of(search.Others.begin(), search.Others.end(), [&](const OtherGame& other)
    {
        const int save = other.State == OtherGame::Status::Moved && other.Record && !own.Used.Is(other.Record->Used) ? IndexOf(search, other.Record->Used) : -1;
        return save >= 0 && search.Saves[save].State == SaveState::Data && search.Saves[save].Content != last.Content;
    });
}

AskReason ReasonToAsk(const SaveSearch& search, const std::optional<SaveRecord>& own, const Facts& facts)
{
    const std::vector<FoundSave>& saves = search.Saves;
    if (!search.Waiting.empty())
        return AskReason::Waiting;
    if (facts.Last >= 0)
    {
        const FoundSave& last = saves[facts.Last];
        const OtherGame* who;
        if (last.State == SaveState::Unreachable)
            return AskReason::LastAway;
        // moved by hand: the only save there is has what the game left
        if (last.State == SaveState::Nothing && facts.Choices.size() == 1 && saves[facts.Choices[0].Save].Content == own->Left)
            return AskReason::None;
        if (last.State == SaveState::Nothing)
            return AskReason::LastGone;
        if (last.State == SaveState::Empty && !facts.IsLastBegun)
            return AskReason::LastEmpty;
        if (last.State == SaveState::Data && OwnerOf(search, own, last, &who) == Ownership::Shared)
            return AskReason::MaybeAnothers;
        if (last.State == SaveState::Data && IsOlder(*own, last))
            return AskReason::LastOlder;
        if (last.State == SaveState::Data && HasOtherPath(search, *own, last))
            return AskReason::Several;
        for (const Choice& choice : facts.Choices)
        {
            bool isKnown = std::any_of(choice.Copies.begin(), choice.Copies.end(), [&](size_t copy)
            {
                return (int)copy == facts.Last
                    || std::any_of(own->Known.begin(), own->Known.end(), [&](const KnownSave& known)
                    {
                        // one that something else changed since is news too
                        return saves[copy].Is(known.Id) && known.Content == saves[copy].Content;
                    });
            });
            if (!isKnown)
                return AskReason::Several;
        }
        return AskReason::None;
    }
    if (facts.Choices.size() > 1)
        return AskReason::Several;
    const FoundSave* backedUp = FirstWithBackups(search);
    if (backedUp && (backedUp->State == SaveState::Empty || facts.Choices.empty()))
        return AskReason::HasBackups;
    if (facts.Choices.empty())
    {
        bool isAway = std::any_of(saves.begin() + 1, saves.end(), [](const FoundSave& save) { return save.State == SaveState::Unreachable; });
        return isAway ? AskReason::FolderAway : AskReason::None;
    }
    const OtherGame* who;
    return OwnerOf(search, own, saves[facts.Choices[0].Save], &who) == Ownership::MaybeGone ? AskReason::MaybeAnothers : AskReason::None;
}

void AddNotices(SaveDecision& decision, const SaveSearch& search, const std::optional<SaveRecord>& own, const Facts& facts)
{
    const FoundSave& used = search.Saves[decision.Save];
    if (std::any_of(search.Saves.begin(), search.Saves.end(), [](const FoundSave& save) { return save.State == SaveState::Unreachable; }))
        decision.Notices.push_back("A save folder can't be reached");
    const std::string place = PlaceText(used.Where);
    std::string text;
    if (decision.IsNew)
        text = "No save found: a new one " + place;
    else if (facts.Choices.size() > 1)
        text = "Several saves found: using the one " + place;
    else if (decision.Save != 0 || (!own && used.Where != SavePlace::Beside))
        text = "Using the save " + place;
    // once for each save and each folder in the settings
    const std::string told = text.empty() ? "" : text + "|" + used.Id.File + "|" + search.Saves[0].Id.File;
    if (decision.Waiting)
        decision.Notices.push_back("The save the app kept is " + place + " now");
    else if (!text.empty() && (!own || own->Told != told))
        decision.Notices.push_back(text);
    decision.Remember->Told = told;
    // nobody has to pick, but the last session's save may be gone from there
    const bool isChanged = facts.IsLastFine && own->Left.Size > 0 && search.Saves[facts.Last].Content != own->Left
        && used.Content == search.Saves[facts.Last].Content;
    if (isChanged && !decision.Waiting)
        decision.Notices.push_back("Something else changed this game's save since it was last played here. The game's settings have its save backups");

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
    if (!text.empty() || !decision.Notices.empty())
        decision.Log = log;
}

// The record of a start with [used]: a missing folder's saves stay known, unless the player was asked, so they're asked about when it's back.
SaveRecord RecordOf(const SaveSearch& search, const std::optional<SaveRecord>& own, size_t used, bool wasAsked)
{
    SaveRecord record;
    record.Used = search.Saves[used].Id;
    record.Left = search.Saves[used].Content;
    record.LeftTime = search.Saves[used].Time;
    record.HadData = search.Saves[used].State == SaveState::Data;
    record.RomPrint = search.RomPrint;
    if (own)
    {
        record.Earlier = own->Earlier;
        AddContent(record.Earlier, own->Left);
        std::erase(record.Earlier, record.Left);
    }
    for (const FoundSave& save : search.Saves)
    {
        if (save.State == SaveState::Data)
            record.Known.push_back({save.Id, save.Content});
    }
    if (!own || wasAsked)
        return record;
    for (const KnownSave& known : own->Known)
    {
        auto now = std::find_if(search.Saves.begin(), search.Saves.end(), [&](const FoundSave& save) { return save.Is(known.Id); });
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
        if (std::any_of(search.Saves.begin(), search.Saves.end(), [&](const FoundSave& save) { return save.Is(other.Record->Used); }))
            return other.Record;
    }
    return std::nullopt;
}

// a game that has a save of this name in the settings' place, or can make one at any time; null when it's free for this one
const OtherGame* NamesakeIn(const SaveSearch& search, const std::optional<SaveRecord>& own)
{
    const FoundSave& settings = search.Saves[0];
    const OtherGame* namesake = nullptr;
    if (settings.Where == SavePlace::Beside || (own && settings.Is(own->Used)))
        return nullptr;
    for (const OtherGame& other : search.Others)
    {
        const bool isUser = other.Record && !other.Record->IsTaken && settings.Is(other.Record->Used);
        if ((other.State == OtherGame::Status::There && !other.Record) || (isUser && (other.State == OtherGame::Status::There
                || other.State == OtherGame::Status::Unknown)))
            namesake = &other;
    }
    return namesake;
}

SaveDecision Use(const SaveSearch& search, const std::optional<SaveRecord>& own, const Facts& facts, size_t save, std::optional<size_t> waiting, bool wasAsked)
{
    SaveDecision decision;
    decision.Save = save;
    decision.Waiting = waiting;
    decision.IsNew = !waiting && search.Saves[save].State != SaveState::Data;
    decision.Remember = RecordOf(search, own, save, wasAsked);
    AddNotices(decision, search, own, facts);
    return decision;
}

// what became of a save that waits
std::string WaitingText(const WaitingSave& waiting)
{
    switch (waiting.Reason)
    {
    case WaitingSave::Why::Changed: return "That save was changed meanwhile, by something else or by restoring a backup.";
    case WaitingSave::Why::Other: return "The game went on with another save since.";
    case WaitingSave::Why::Failed: return "It can't be written there now. The app keeps it, and tries again at each start of the game.";
    case WaitingSave::Why::Away: break;
    }
    return "Its folder can't be reached now. The app keeps it, and puts it there at the first start of the game with the folder back. If something else "
        "changed the save there by then, you're asked.";
}

std::string AskText(const SaveSearch& search, const std::optional<SaveRecord>& own, const Facts& facts, const SaveDecision& decision)
{
    std::string text = ReasonText(decision.Reason);
    if (decision.Reason == AskReason::Several && facts.Last >= 0)
        text = "Another save of this game turned up, or one was changed. Which one should it use?";
    if (decision.Reason == AskReason::Waiting)
    {
        const WaitingSave& waiting = search.Waiting[0];
        const std::vector<SaveDecision::Choice>& choices = decision.Choices;
        const bool isPut = waiting.IsStuck() && std::any_of(choices.begin(), choices.end(), [](const SaveDecision::Choice& choice) { return choice.Waiting.has_value(); });
        text += "\n" + waiting.Target.File + "\n\n" + WaitingText(waiting);
        if (isPut)
            text += "\n\nIs that place gone for good? Then put the kept save " + std::string(PlaceText(search.Saves[0].Where)) + ".";
        else if (waiting.IsStuck())
            text += "\n\nBring the folder back, or set another save folder in Settings > Saves and rewind, and the kept save can go there.";
        if (choices.size() > (isPut ? 1 : 0))
            text += "\n\n" + std::string(waiting.IsStuck() ? "If you pick another save, the kept one" : "The one you don't pick") + " becomes one of the newest "
                + std::to_string(search.Keep) + " save backups of the one you pick.";
    }
    if (decision.Reason == AskReason::LastAway || decision.Reason == AskReason::LastGone || decision.Reason == AskReason::LastEmpty
        || decision.Reason == AskReason::LastOlder)
        text += "\n" + search.Saves[facts.Last].Id.File;
    if (decision.Reason == AskReason::LastOlder)
        text += "\n\nThe save backups may have the one you want.";
    if (decision.Reason == AskReason::HasBackups)
        text += "\n" + FirstWithBackups(search)->Id.File;
    if (decision.Reason == AskReason::MaybeAnothers)
    {
        const FoundSave& asked = search.Saves[facts.Last >= 0 ? (size_t)facts.Last : facts.Choices[0].Save];
        const std::string owner = PossibleOwner(search, own, asked);
        text += "\n" + asked.Id.File + (owner.empty() ? "" : "\n\nThe other game is " + owner);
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
    // the newer one of the kept save and the one it would replace, or that the game went on with
    const WaitingSave* kept = search.Waiting.empty() || search.Waiting[0].IsStuck() ? nullptr : &search.Waiting[0];
    const int against = kept ? kept->Reason == WaitingSave::Why::Other ? facts.Last : IndexOf(search, kept->Target) : -1;
    const bool isKeptNewer = kept && (against < 0 || search.Saves[against].Time <= kept->Time);
    // away from a place that's no good, if the settings name another one
    const bool isPutPossible = search.Saves[0].State != SaveState::Unreachable && PlanPut(search, own).Problem.empty();
    for (size_t i = 0; i < search.Waiting.size(); i++)
    {
        const WaitingSave& waiting = search.Waiting[i];
        const int place = !waiting.IsStuck() ? IndexOf(search, waiting.Target) : isPutPossible && !search.Saves[0].Is(waiting.Target) ? 0 : -1;
        if (place < 0)
            continue;
        if (&waiting == kept && isKeptNewer)
            decision.Preselected = (int)decision.Choices.size();
        decision.Choices.push_back({(size_t)place, i});
    }
    const int focused = kept ? (isKeptNewer ? -1 : against) : search.Waiting.empty() && facts.IsLastFine ? facts.Last : -1;
    for (const Choice& choice : facts.Choices)
    {
        if (std::count(choice.Copies.begin(), choice.Copies.end(), (size_t)focused))
            decision.Preselected = (int)decision.Choices.size();
        decision.Choices.push_back({choice.Save, std::nullopt});
    }
    if (decision.Reason == AskReason::MaybeAnothers || decision.Reason == AskReason::LastOlder)
        decision.Preselected = -1;
    decision.OffersNew = mayBeNew && decision.Reason != AskReason::Waiting;
    decision.OffersBackups = std::any_of(search.Saves.begin(), search.Saves.end(), [&](const FoundSave& save)
    {
        return save.HasBackups && (save.State != SaveState::Data || (decision.Reason == AskReason::LastOlder && &save == &search.Saves[facts.Last]));
    });
    decision.Error = AskText(search, own, facts, decision);
    decision.Log = "the player has to pick a save";
    for (const SaveDecision::Choice& choice : decision.Choices)
        decision.Log += "; found \"" + (choice.Waiting ? PathToUtf8(search.Waiting[*choice.Waiting].Folder) : search.Saves[choice.Save].Id.File) + "\"";
    if (facts.Last >= 0)
        decision.Log += "; last used \"" + search.Saves[facts.Last].Id.File + "\"";
    if (decision.Reason != AskReason::Waiting || !decision.Choices.empty())
        return decision;
    decision.What = SaveDecision::Kind::Refuse;
    decision.Log = "a kept save waits for \"" + search.Waiting[0].Target.File + "\"";
    return decision;
}

// the start the player picked from [asked], or none when that can't be one
std::optional<SaveDecision> Picked(const SaveSearch& search, const std::optional<SaveRecord>& own, const Facts& facts, const SaveDecision& asked,
    const SaveAnswer& answer)
{
    // the kept saves that aren't picked end in the backups of the save that is, and what each one's own place has then is no news
    auto use = [&](size_t save, std::optional<size_t> kept)
    {
        SaveDecision decision = Use(search, own, facts, save, kept, true);
        for (size_t i = 0; i < search.Waiting.size(); i++)
        {
            if (i != kept)
                decision.Outdone.push_back(i);
            if (!search.Saves[save].Is(search.Waiting[i].Target))
                decision.Remember->Known.push_back({search.Waiting[i].Target, search.Waiting[i].Base});
        }
        return decision;
    };
    for (const SaveDecision::Choice& choice : asked.Choices)
    {
        if (choice.Waiting && search.Waiting[*choice.Waiting].Folder == answer.Waiting)
            return use(choice.Save, choice.Waiting);
    }
    if (!answer.Waiting.empty())
        return std::nullopt;
    if (answer.Picked.File.empty())
        return asked.OffersNew ? std::optional(use(0, std::nullopt)) : std::nullopt;
    for (size_t i : facts.Usable)
    {
        if (answer.Picked.File == search.Saves[i].Id.File && search.Saves[i].Is(answer.Picked))
            return use(i, std::nullopt);
    }
    return std::nullopt;
}

}

PutPlan PlanPut(const SaveSearch& search, const std::optional<SaveRecord>& stored)
{
    const std::optional<SaveRecord> own = stored ? stored : MovedRecord(search);
    const FoundSave& settings = search.Saves[0];
    PutPlan plan;
    plan.Target = settings.Id;
    plan.Where = settings.Where;
    plan.There = settings.Content;
    plan.Time = settings.Time;
    const OtherGame* who;
    if (settings.State == SaveState::Unreachable)
        plan.Problem = ProblemText(settings);
    else if (const OtherGame* namesake = NamesakeIn(search, own))
        plan.Problem = SharedError(settings, *namesake, settings.State != SaveState::Data);
    else if (settings.State == SaveState::Data && OwnerOf(search, own, settings, &who) == Ownership::Other)
        plan.Problem = SharedError(settings, *who, false);
    return plan;
}

const char* PlaceText(SavePlace place)
{
    switch (place)
    {
    case SavePlace::Beside: return "beside the ROM";
    case SavePlace::SaveFolder: return "in the save folder";
    case SavePlace::Earlier: return "in an earlier save folder";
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
    Facts facts = FactsOf(search, own);

    // a new save needs the settings' place, and in a folder a name no other game has there
    const OtherGame* namesake = NamesakeIn(search, own);
    const bool mayBeNew = (settings.State == SaveState::Nothing || settings.State == SaveState::Empty) && !namesake;
    SaveDecision decision;
    decision.Seen = SeenText(search);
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
    if (search.Waiting.empty() && settings.State == SaveState::Unreachable && !isLastUsable && !isAskedAboutLast)
        return refuse(ProblemText(settings), "\"" + settings.Id.File + "\" can't be reached");
    if (decision.Reason != AskReason::None)
    {
        const SaveDecision asked = Ask(search, own, facts, decision, mayBeNew);
        const bool isAnswered = answer && answer->Seen == decision.Seen;
        return (isAnswered ? Picked(search, own, facts, asked, *answer) : std::nullopt).value_or(asked);
    }
    auto use = [&](size_t save) { return Use(search, own, facts, save, std::nullopt, false); };
    if (facts.IsLastFine)
    {
        for (const Choice& choice : facts.Choices)
        {
            if (std::count(choice.Copies.begin(), choice.Copies.end(), (size_t)facts.Last))
                return use(choice.Save);
        }
    }
    if (facts.IsLastBegun)
        return use((size_t)facts.Last);
    if (!facts.Choices.empty())
    {
        const OtherGame* who;
        const FoundSave& only = search.Saves[facts.Choices[0].Save];
        const bool isWhatWasLeft = own && own->HadData && only.Content == own->Left;
        if (!isWhatWasLeft && OwnerOf(search, own, only, &who) == Ownership::MaybeOther)
            return refuse(SharedError(only, *who, false), "\"" + only.Id.File + "\" may be the save of \"" + who->Rom + "\"");
        return use(facts.Choices[0].Save);
    }
    if (namesake)
        return refuse(SharedError(settings, *namesake, settings.State != SaveState::Data),
            "\"" + settings.Id.File + "\" would be shared with \"" + namesake->Rom + "\"");
    return use(0);
}

const FoundSave& SaveWithBackups(const SaveSearch& search, const std::optional<SaveRecord>& stored)
{
    const std::optional<SaveRecord> own = stored ? stored : MovedRecord(search);
    const Facts facts = FactsOf(search, own);
    const std::vector<FoundSave>& saves = search.Saves;
    if (facts.Last >= 0 && (facts.IsLastFine || saves[facts.Last].HasBackups))
        return saves[facts.Last];
    const FoundSave* backedUp = FirstWithBackups(search);
    if (backedUp && backedUp->State == SaveState::Empty)
        return *backedUp;
    if (!facts.Usable.empty())
        return saves[facts.Usable[0]];
    return backedUp ? *backedUp : saves[0];
}

StateFolders DecideStates(const SaveSearch& search)
{
    StateFolders states;
    const bool hasNamesake = std::any_of(search.Others.begin(), search.Others.end(),
        [](const OtherGame& other) { return other.State == OtherGame::Status::There; });
    const FoundStates* first = &search.States[0];
    auto beside = std::find_if(search.States.begin(), search.States.end(), [](const FoundStates& found) { return found.IsBeside; });
    if (!first->IsBeside && beside != search.States.end() && (hasNamesake || !first->IsReachable))
    {
        states.Notice = first->IsReachable ? "Save states go beside the ROM: another game has its name" : "Save states go beside the ROM meanwhile";
        first = &*beside;
    }
    states.Folders = {first->Folder};
    states.Place = first->Place;
    states.IsSaveFolder = first->IsSaveFolder;
    for (const FoundStates& found : search.States)
    {
        if (&found == first || (found.IsReachable && !found.HasStates))
            continue;
        const std::string name = "\"" + PathToUtf8(found.Folder) + "\"";
        states.Log += (found.IsReachable ? "also listing the ones in " : "can't be reached: ") + name + "; ";
        if (found.IsReachable)
            states.Folders.push_back(found.Folder);
    }
    if (!states.Log.empty() || !states.Notice.empty())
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
