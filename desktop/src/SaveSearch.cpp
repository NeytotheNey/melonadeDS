#include "SaveSearch.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

#include "FileUtil.h"
#include "FolderProbe.h"
#include "SaveBackups.h"
#include "SaveSlots.h"
#include "Settings.h"
#include "WorkingSave.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

constexpr const char* ROM_EXTENSIONS[] = {".nds", ".dsi", ".ids", ".zip", ".7z"};

constexpr const char* BESIDE_PROBLEM = "The ROM's folder can't be listed, so the game's save can't be looked for there.";

// what one folder has
struct FolderFindings
{
    std::string Problem;
    // the folder without links, and its place on its drive
    std::string Real, Place;
    // the save of the exact name first, whatever it is, then the ones with other capitals
    std::vector<FoundSave> Saves;
    std::vector<std::string> RealFiles;
    bool HasStates = false;
    uint64_t RomPrint = 0;
};

struct Spot
{
    SaveFolder Folder;
    SavePlace Where;
    // file names in it that are looked at whatever is there: the save used last, and one that waits to get there
    std::vector<std::string> Names;
    // only there for this game, if that turns out to be the ROM from before it was moved
    std::string Rom;
    // the start waits for it, as the game's own save is or was going there
    bool IsNeeded = false;
};

// What's at [file]; a link to nothing, a folder and a file that can't be read whole are Unreachable, as a save may be behind them.
FoundSave LookAt(const fs::path& file)
{
    FoundSave save;
    save.Id.File = PathToUtf8(file);
    if (IsMissing(file))
        return save;
    save.State = SaveState::Unreachable;
    save.Problem = "The game's save is there but can't be read, so the game isn't started without it.";
    std::optional<std::string> data = SaveFiles::Read(file);
    if (!data)
        return save;
    save.Problem.clear();
    save.State = data->empty() ? SaveState::Empty : SaveState::Data;
    save.Content = ContentOf(*data);
    save.Time = SaveFiles::TimeOf(file);
    return save;
}

bool HasStatesIn(const fs::path& folder, const fs::path& rom)
{
    for (int slot = 0; slot < SaveSlots::kCount; slot++)
    {
        fs::path file = folder / SaveSlots::FileName(rom, slot);
        if (SaveFiles::IsFile(file) && SaveFiles::SizeOf(file).value_or(0) > 0)
            return true;
    }
    return false;
}

bool IsRomName(const std::string& extension)
{
    return std::any_of(std::begin(ROM_EXTENSIONS), std::end(ROM_EXTENSIONS), [&](const char* known) { return EqualsIgnoringCase(extension, known); });
}

// why the folder can't be used now, for the player; empty when it can
std::string FolderProblem(const SaveFolder& folder, const std::string& place)
{
    std::error_code error;
    // (a link to nothing too)
    if (IsMissing(folder.Path) || (IsLink(folder.Path) && !fs::exists(folder.Path, error)))
        return "The save folder isn't there. Connect its drive, or pick the folder again in Settings > Saves and rewind.";
    if (SaveFiles::IsFile(folder.Path))
        return "The save folder isn't a folder. Pick another one in Settings > Saves and rewind.";
    fs::directory_iterator listing(folder.Path, error);
    if (error)
        return "The save folder can't be opened. Check its drive, or pick the folder again in Settings > Saves and rewind.";
    if (!folder.Place.empty() && place != folder.Place)
        return "The drive of the save folder isn't connected. Connect it, or pick the folder again in Settings > Saves and rewind.";
    return "";
}

FolderFindings LookInFolder(const Spot& spot, const fs::path& rom)
{
    FolderFindings found;
    std::error_code error;
    const bool isBeside = spot.Where == SavePlace::Beside;
    found.Place = PlaceInFileSystem(spot.Folder.Path);
    found.Problem = FolderProblem(spot.Folder, found.Place);
    if (!found.Problem.empty() && isBeside)
        found.Problem = BESIDE_PROBLEM;
    if (!found.Problem.empty())
        return found;
    found.Real = PathToUtf8(ResolvedPath(spot.Folder.Path, error));
    const std::string name = PathToUtf8(rom.stem()) + ".sav";
    std::vector<fs::path> files = {spot.Folder.Path / PathFromUtf8(name)};
    for (const std::string& known : spot.Names)
    {
        if (known != name)
            files.push_back(spot.Folder.Path / PathFromUtf8(known));
    }
    std::vector<std::string> otherRoms;
    for (fs::directory_iterator it(spot.Folder.Path, error), end; !error && it != end; it.increment(error))
    {
        std::string other = PathToUtf8(it->path().filename());
        if (other != name && EqualsIgnoringCase(other, name) && !std::count(spot.Names.begin(), spot.Names.end(), other))
            files.push_back(it->path());
        if (isBeside && it->path().filename() != rom.filename() && IsRomName(PathToUtf8(it->path().extension())))
            otherRoms.push_back(PathToUtf8(it->path().stem()));
    }
    if (error)
    {
        found.Problem = isBeside ? BESIDE_PROBLEM
            : "The save folder can't be listed. Check its drive, or pick the folder again in Settings > Saves and rewind.";
        return found;
    }
    for (const fs::path& file : files)
    {
        FoundSave save = LookAt(file);
        save.Where = spot.Where;
        save.IsOtherSpelling = &file != &files[0];
        const bool isKnown = std::count(spot.Names.begin(), spot.Names.end(), PathToUtf8(file.filename())) > 0;
        // beside its ROMs, a save with the capitals of another one is that one's
        bool isAnothers = save.IsOtherSpelling && std::count(otherRoms.begin(), otherRoms.end(), PathToUtf8(file.stem()));
        // (of a file that isn't there, the folder's)
        fs::path real = ResolvedPath(file, error);
        std::string realText = PathToUtf8(error ? PathFromUtf8(found.Real) / file.filename() : real);
        error.clear();
        // a drive that ignores case lists the one file under its own name
        bool isListed = std::count(found.RealFiles.begin(), found.RealFiles.end(), realText)
            || (save.IsOtherSpelling && SaveFiles::IsSameFile(file, files[0]));
        if (save.IsOtherSpelling && !isKnown && (save.State != SaveState::Data || isAnothers || isListed))
            continue;
        const std::optional<std::vector<SaveBackup>> backups = SaveBackups().List(file);
        save.HasBackups = backups && std::any_of(backups->begin(), backups->end(), [](const SaveBackup& backup) { return backup.Size > 0; });
        found.Saves.push_back(std::move(save));
        found.RealFiles.push_back(realText);
    }
    found.HasStates = HasStatesIn(spot.Folder.Path, rom);
    found.RomPrint = isBeside ? RomPrintOf(rom) : 0;
    return found;
}

fs::path RomFolderOf(const fs::path& rom)
{
    fs::path folder = rom.parent_path();
    return folder.empty() ? fs::path(".") : folder;
}

// every folder a save can be in, the settings' one first
std::vector<Spot> SpotsOf(const SaveQuery& query)
{
    const SaveSettings& settings = query.Settings;
    std::vector<Spot> spots = {{{RomFolderOf(query.Rom), ""}, SavePlace::Beside, {}, ""}};
    if (!settings.Folder.Path.empty())
        spots.insert(settings.IsBesideRom ? spots.end() : spots.begin(), {settings.Folder, SavePlace::SaveFolder, {}, ""});
    auto add = [&](const SaveFolder& folder, const std::string& name, const std::string& rom)
    {
        // (another name than this game's is only looked for apart, as it may turn out to be no business of it)
        const bool isApart = !rom.empty() && name != PathToUtf8(query.Rom.stem()) + ".sav";
        auto known = std::find_if(spots.begin(), spots.end(), [&](const Spot& spot) { return !isApart && spot.Rom.empty() && IsSameFolder(spot.Folder, folder); });
        if (known == spots.end())
            known = spots.insert(spots.end(), {folder, SavePlace::Earlier, {}, rom});
        if (!name.empty())
            known->Names.push_back(name);
        return known;
    };
    for (const SaveFolder& earlier : settings.Earlier)
        add(earlier, "", "");
    // the save used last and the ones that wait, should their folder have left the settings
    auto addSave = [&](const SaveId& save, const std::string& rom, bool isNeeded)
    {
        fs::path file = PathFromUtf8(save.File);
        auto spot = add({file.parent_path(), save.Place}, PathToUtf8(file.filename()), rom);
        spot->IsNeeded = spot->IsNeeded || isNeeded;
    };
    if (query.Own)
        addSave(query.Own->Used, "", true);
    for (const WaitingSave& waiting : query.Waiting)
        addSave(waiting.Target, "", !query.Own || query.Own->Used.Is(waiting.Target));
    for (const SaveQuery::Namesake& other : query.Namesakes)
    {
        if (other.Record)
            addSave(other.Record->Used, other.Rom, false);
    }
    return spots;
}

FolderProbe::Job LookForNamesake(const SaveQuery::Namesake& other, const fs::path& rom)
{
    fs::path file = PathFromUtf8(other.Rom);
    return {PathToUtf8(file.parent_path()), [file, rom, other]() -> std::any
    {
        if (!IsMissing(file))
            return std::any(SaveFiles::IsSameFile(file, rom) ? OtherGame::Status::Moved : OtherGame::Status::There);
        if (IsOnMissingDrive(file))
            return std::any(OtherGame::Status::There);
        // the ROM's own file from before it was moved or renamed
        const bool isThisOne = other.Record && other.Record->RomPrint && RomPrintOf(rom) == other.Record->RomPrint;
        return std::any(isThisOne ? OtherGame::Status::Moved : OtherGame::Status::Gone);
    }};
}

// Adds what [found] has in [spot]; [seen] are the files without links that are there already.
void AddFindings(SaveSearch& search, const Spot& spot, const FolderFindings& found, const fs::path& rom, std::vector<std::string>& seen)
{
    if (!found.Problem.empty())
    {
        std::vector<std::string> names = {PathToUtf8(rom.stem()) + ".sav"};
        for (const std::string& known : spot.Names)
        {
            if (known != names[0])
                names.push_back(known);
        }
        for (const std::string& name : names)
        {
            FoundSave save;
            save.Id = {PathToUtf8(spot.Folder.Path / PathFromUtf8(name)), spot.Folder.Place};
            save.Where = spot.Where;
            save.State = SaveState::Unreachable;
            save.Problem = found.Problem;
            save.IsOtherSpelling = name != names[0];
            search.Saves.push_back(std::move(save));
            seen.push_back("");
        }
        return;
    }
    for (size_t i = 0; i < found.Saves.size(); i++)
    {
        auto known = std::find(seen.begin(), seen.end(), found.RealFiles[i]);
        if (known != seen.end())
        {
            search.Saves[(size_t)(known - seen.begin())].Aliases.push_back({found.Saves[i].Id.File, found.Place});
            continue;
        }
        seen.push_back(found.RealFiles[i]);
        FoundSave save = found.Saves[i];
        save.Id.Place = found.Place;
        search.Saves.push_back(std::move(save));
    }
}

void AddStates(SaveSearch& search, const SaveQuery& query, const std::vector<Spot>& spots, const std::vector<FolderFindings>& found)
{
    using Location = SaveSettings::StateLocation;
    const SaveSettings& settings = query.Settings;
    std::vector<FoundStates> states;
    for (size_t i = 0; i < spots.size(); i++)
    {
        states.push_back({spots[i].Folder.Path, spots[i].Where == SavePlace::Beside ? "" : found[i].Place, spots[i].Where == SavePlace::Beside,
            spots[i].Where == SavePlace::SaveFolder, found[i].Problem.empty(), found[i].HasStates});
    }
    const fs::path internal = query.ProfileDir / "savestates";
    FoundStates app {internal, "", false, false, true, HasStatesIn(internal, query.Rom)};
    auto beside = std::find_if(states.begin(), states.end(), [](const FoundStates& state) { return state.IsBeside; });
    // the profile's come before the earlier folders'
    auto place = std::find_if(states.begin(), states.end(), [&](const FoundStates& state) { return !state.IsBeside && !state.IsSaveFolder; });
    if (settings.States == Location::Internal)
        states.insert(states.begin(), app);
    else
    {
        size_t besideAt = beside - states.begin();
        states.insert(place, app);
        if (settings.States == Location::RomFolder)
            std::rotate(states.begin(), states.begin() + besideAt, states.begin() + besideAt + 1);
    }
    search.States = std::move(states);
}

}

uint64_t RomPrintOf(const fs::path& file)
{
    // (all of a large ROM takes too long on a slow drive)
    constexpr uint64_t PIECES = 64, PIECE_BYTES = 4096;
    const uint64_t size = SaveFiles::SizeOf(file).value_or(0);
    std::ifstream in(file, std::ios::binary);
    std::string data = std::to_string(size) + ":", piece(PIECE_BYTES, '\0');
    for (uint64_t i = 0; i <= PIECES && size && in.is_open(); i++)
    {
        const uint64_t at = std::min(size / PIECES * i, size - std::min(size, PIECE_BYTES));
        in.clear();
        in.seekg((std::streamoff)at);
        in.read(piece.data(), (std::streamsize)piece.size());
        if (in.bad() || in.gcount() == 0)
            return 0;
        data.append(piece, 0, (size_t)in.gcount());
    }
    return size && in.is_open() ? ContentOf(data).Hash : 0;
}

bool IsTouched(const SaveQuery& query)
{
    return !query.Settings.Folder.Path.empty() || !query.Settings.Earlier.empty() || query.Own || !query.Waiting.empty();
}

SaveSearch SearchSaves(const SaveQuery& query, FolderProbe& probe, const SearchWait& wait)
{
    SaveSearch search;
    search.Rom = PathToUtf8(query.Rom);
    search.IsTouched = IsTouched(query);
    search.Waiting = query.Waiting;
    std::vector<Spot> spots = SpotsOf(query);
    if (!search.IsTouched)
    {
        spots.resize(1);
        FoundSave beside;
        beside.Id.File = PathToUtf8(fs::path(query.Rom).replace_extension(".sav"));
        search.Saves = {beside};
    }
    std::vector<FolderProbe::Job> jobs;
    if (search.IsTouched)
    {
        for (const Spot& spot : spots)
            jobs.push_back({PathToUtf8(spot.Folder.Path), [spot, rom = query.Rom]() -> std::any { return LookInFolder(spot, rom); }});
    }
    const size_t folders = jobs.size();
    const bool hasInternal = query.Settings.States == SaveSettings::StateLocation::Internal || HasStatesIn(query.ProfileDir / "savestates", query.Rom);
    if (search.IsTouched || hasInternal)
    {
        for (const SaveQuery::Namesake& other : query.Namesakes)
            jobs.push_back(LookForNamesake(other, query.Rom));
    }
    // on for a folder that a save has to be in, and for any while no save was found
    FolderProbe::Patience patience;
    patience.OnSlow = wait.OnSlow;
    patience.IsCancelled = wait.IsCancelled;
    patience.NeedsMore = [&](const std::vector<std::any>& results)
    {
        bool hasData = false, isMissing = false, isNeeded = false;
        for (size_t i = 0; i < folders; i++)
        {
            const FolderFindings* findings = std::any_cast<FolderFindings>(&results[i]);
            hasData = hasData || (findings && std::any_of(findings->Saves.begin(), findings->Saves.end(),
                [](const FoundSave& save) { return save.State == SaveState::Data; }));
            const bool isOwn = spots[i].Rom.empty() && (i == 0 || spots[i].Where == SavePlace::Beside || spots[i].IsNeeded);
            isMissing = isMissing || !findings;
            isNeeded = isNeeded || (!findings && isOwn);
        }
        return isNeeded || (isMissing && !hasData);
    };
    std::vector<std::any> answers = jobs.empty() ? std::vector<std::any>() : probe.Run(jobs, patience);

    std::vector<FolderFindings> found(spots.size());
    if (!search.IsTouched && query.Settings.States == SaveSettings::StateLocation::Internal)
        found[0].HasStates = HasStatesIn(spots[0].Folder.Path, query.Rom);
    for (size_t i = 0; i < folders; i++)
    {
        if (const FolderFindings* findings = std::any_cast<FolderFindings>(&answers[i]))
            found[i] = *findings;
        else
            found[i].Problem = spots[i].Where == SavePlace::Beside ? BESIDE_PROBLEM
                : "The save folder doesn't answer. Check its drive, or pick another folder in Settings > Saves and rewind.";
    }
    // the ROM's own folder as the save folder is the same as none
    if (search.IsTouched && spots[0].Where == SavePlace::SaveFolder && found[0].Problem.empty() && found[0].Real == found[1].Real)
    {
        // last, so its saves only name the ones beside the ROM once more
        std::rotate(spots.begin(), spots.begin() + 1, spots.end());
        std::rotate(found.begin(), found.begin() + 1, found.end());
    }
    for (size_t i = folders; i < answers.size(); i++)
    {
        const SaveQuery::Namesake& other = query.Namesakes[i - folders];
        const auto* state = std::any_cast<OtherGame::Status>(&answers[i]);
        search.Others.push_back({other.Rom, state ? *state : OtherGame::Status::Unknown, other.Record});
    }
    for (size_t i = spots.size(); i-- > 0;)
    {
        auto isMoved = [&](const OtherGame& other) { return other.Rom == spots[i].Rom && other.State == OtherGame::Status::Moved; };
        if (spots[i].Rom.empty() || std::any_of(search.Others.begin(), search.Others.end(), isMoved))
            continue;
        spots.erase(spots.begin() + (std::ptrdiff_t)i);
        found.erase(found.begin() + (std::ptrdiff_t)i);
    }
    std::vector<std::string> seen;
    for (size_t i = 0; search.IsTouched && i < spots.size(); i++)
    {
        AddFindings(search, spots[i], found[i], query.Rom, seen);
        if (spots[i].Where == SavePlace::Beside)
            search.RomPrint = found[i].RomPrint;
    }
    AddStates(search, query, spots, found);
    return search;
}

}
