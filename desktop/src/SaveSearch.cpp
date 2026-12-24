#include "SaveSearch.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

#include "FolderProbe.h"
#include "SaveBackups.h"
#include "SaveSlots.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// larger than any cart's save memory
constexpr uintmax_t MAX_SAVE_BYTES = 64 * 1024 * 1024;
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
    uint64_t RomSize = 0;
    int64_t RomTime = 0;
};

struct Spot
{
    SaveFolder Folder;
    SavePlace Where;
};

uint64_t HashOf(const std::string& data)
{
    // FNV-1a, to tell equal saves from different ones
    uint64_t hash = 14695981039346656037ull;
    for (unsigned char c : data)
        hash = (hash ^ c) * 1099511628211ull;
    return hash;
}

// What's at [file]; a link to nothing, a folder and a file that can't be read whole are Unreachable, as a save may be behind them.
FoundSave LookAt(const fs::path& file)
{
    FoundSave save;
    save.Id.File = PathToUtf8(file);
    if (SaveFiles::IsNothing(file))
        return save;
    save.State = SaveState::Unreachable;
    save.Problem = "The game's save is there but can't be read, so the game isn't started without it.";
    std::optional<uint64_t> size = SaveFiles::IsFile(file) ? SaveFiles::SizeOf(file) : std::nullopt;
    if (!size || *size > MAX_SAVE_BYTES)
        return save;
    if (*size > 0)
    {
        std::ifstream in(file, std::ios::binary);
        std::string data((std::istreambuf_iterator<char>(in)), {});
        if (data.size() != *size)
            return save;
        save.Hash = HashOf(data);
    }
    save.Problem.clear();
    save.State = *size > 0 ? SaveState::Data : SaveState::Empty;
    save.Size = *size;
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
    if (fs::status(folder.Path, error).type() == fs::file_type::not_found)
        return "The save folder isn't there. Connect its drive, or pick the folder again in Settings > Saves and rewind.";
    if (!error && !SaveFiles::IsFolder(folder.Path))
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
    found.Real = SaveFiles::RealPath(spot.Folder.Path);
    const std::string name = PathToUtf8(rom.stem()) + ".sav";
    std::vector<fs::path> files = {spot.Folder.Path / PathFromUtf8(name)};
    std::vector<std::string> otherRoms;
    for (fs::directory_iterator it(spot.Folder.Path, error), end; !error && it != end; it.increment(error))
    {
        std::string other = PathToUtf8(it->path().filename());
        if (other != name && EqualsIgnoringCase(other, name))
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
        // beside its ROMs, a save with the capitals of another one is that one's
        bool isAnothers = save.IsOtherSpelling && std::count(otherRoms.begin(), otherRoms.end(), PathToUtf8(file.stem()));
        std::string realText = SaveFiles::RealPath(file);
        if (realText.empty())
            realText = found.Real + "/" + PathToUtf8(file.filename());
        // a drive that ignores case lists the one file under its own name
        bool isListed = std::count(found.RealFiles.begin(), found.RealFiles.end(), realText)
            || (save.IsOtherSpelling && SaveFiles::IsSameFile(file, files[0]));
        if (save.IsOtherSpelling && (save.State != SaveState::Data || isAnothers || isListed))
            continue;
        if (save.State != SaveState::Data)
        {
            std::optional<std::vector<SaveBackup>> backups = SaveBackups().List(file);
            save.HasBackups = backups && std::any_of(backups->begin(), backups->end(), [](const SaveBackup& backup) { return backup.Size > 0; });
        }
        found.Saves.push_back(std::move(save));
        found.RealFiles.push_back(realText);
    }
    found.HasStates = HasStatesIn(spot.Folder.Path, rom);
    if (isBeside)
    {
        found.RomSize = SaveFiles::SizeOf(rom).value_or(0);
        found.RomTime = SaveFiles::TimeOf(rom);
    }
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
    std::vector<Spot> spots = {{{RomFolderOf(query.Rom), ""}, SavePlace::Beside}};
    if (!settings.Folder.Path.empty())
        spots.insert(settings.IsBesideRom ? spots.end() : spots.begin(), {settings.Folder, SavePlace::SaveFolder});
    auto add = [&](const SaveFolder& folder, SavePlace where)
    {
        if (std::none_of(spots.begin(), spots.end(), [&](const Spot& spot) { return IsSameFolder(spot.Folder, folder); }))
            spots.push_back({folder, where});
    };
    for (const SaveFolder& earlier : settings.Earlier)
        add(earlier, SavePlace::Earlier);
    std::error_code error;
    for (fs::directory_iterator it(KeptSavesFolder(query.ProfileDir), error), end; !error && it != end; it.increment(error))
        add({it->path(), ""}, SavePlace::Kept);
    // the save used last, should its folder have left the settings
    if (query.Own && !query.Own->Used.File.empty())
        add({PathFromUtf8(query.Own->Used.File).parent_path(), query.Own->Used.Place}, SavePlace::Earlier);
    return spots;
}

FolderProbe::Job LookForNamesake(const SaveQuery::Namesake& other, const fs::path& rom)
{
    fs::path file = PathFromUtf8(other.Rom);
    return {PathToUtf8(file.parent_path()), [file, rom, other]() -> std::any
    {
        if (!SaveFiles::IsNothing(file))
            return std::optional(SaveFiles::IsSameFile(file, rom) ? OtherGame::Status::Moved : OtherGame::Status::There);
        if (IsOnMissingDrive(file))
            return std::optional(OtherGame::Status::There);
        // the ROM's own file from before it was moved or renamed
        bool isThisOne = other.RomSize > 0 && SaveFiles::SizeOf(rom) == other.RomSize && SaveFiles::TimeOf(rom) == other.RomTime;
        return std::optional(isThisOne ? OtherGame::Status::Moved : OtherGame::Status::Gone);
    }};
}

// Adds what [found] has in [spot]; [seen] are the files without links that are there already.
void AddFindings(SaveSearch& search, const Spot& spot, const FolderFindings& found, const fs::path& rom, std::vector<std::string>& seen)
{
    if (!found.Problem.empty())
    {
        FoundSave save;
        fs::path name = rom.stem();
        name += ".sav";
        save.Id = {PathToUtf8(spot.Folder.Path / name), spot.Folder.Place};
        save.Where = spot.Where;
        save.State = SaveState::Unreachable;
        save.Problem = found.Problem;
        search.Saves.push_back(std::move(save));
        return;
    }
    for (size_t i = 0; i < found.Saves.size(); i++)
    {
        if (std::count(seen.begin(), seen.end(), found.RealFiles[i]))
            continue;
        seen.push_back(found.RealFiles[i]);
        FoundSave save = found.Saves[i];
        // the ROM's own folder and the app's need no check of their drive
        if (spot.Where == SavePlace::SaveFolder || spot.Where == SavePlace::Earlier)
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
        if (spots[i].Where == SavePlace::Kept)
            continue;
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

bool HasSaveFolders(const SaveSettings& settings, const fs::path& profileDir)
{
    return !settings.Folder.Path.empty() || !settings.Earlier.empty() || SaveFiles::IsFolder(KeptSavesFolder(profileDir));
}

fs::path KeptSavesFolder(const fs::path& profileDir)
{
    return profileDir / "kept-saves";
}

fs::path KeptSaveFile(const fs::path& profileDir, const fs::path& save, const BackupTime& now)
{
    // "Game.20261224-150405"
    std::string name = BackupName(PathToUtf8(save.stem()), now);
    name.resize(name.size() - std::string_view(".bak").size());
    fs::path folder = KeptSavesFolder(profileDir) / PathFromUtf8(name);
    for (int i = 2; !SaveFiles::IsNothing(folder); i++)
        folder = KeptSavesFolder(profileDir) / PathFromUtf8(name + "-" + std::to_string(i));
    return folder / save.filename();
}

SaveSearch SearchSaves(const SaveQuery& query, FolderProbe& probe, std::chrono::milliseconds limit)
{
    SaveSearch search;
    search.Rom = PathToUtf8(query.Rom);
    search.IsTouched = HasSaveFolders(query.Settings, query.ProfileDir);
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
    std::vector<std::any> answers = jobs.empty() ? std::vector<std::any>() : probe.Run(jobs, limit);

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
        spots.erase(spots.begin());
        found.erase(found.begin());
    }
    std::vector<std::string> seen;
    for (size_t i = 0; search.IsTouched && i < spots.size(); i++)
    {
        AddFindings(search, spots[i], found[i], query.Rom, seen);
        if (spots[i].Where == SavePlace::Beside)
        {
            search.RomSize = found[i].RomSize;
            search.RomTime = found[i].RomTime;
        }
    }
    // a game that doesn't answer may well be there
    for (size_t i = folders; i < answers.size(); i++)
    {
        const SaveQuery::Namesake& other = query.Namesakes[i - folders];
        const auto* state = std::any_cast<std::optional<OtherGame::Status>>(&answers[i]);
        search.Others.push_back({other.Rom, state ? state->value_or(OtherGame::Status::There) : OtherGame::Status::There, other.Record});
    }
    AddStates(search, query, spots, found);
    return search;
}

}
