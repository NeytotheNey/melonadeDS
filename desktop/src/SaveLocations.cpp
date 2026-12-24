#include "SaveLocations.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <utility>

#include "SaveSlots.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

enum class Found { Nothing, Empty, Data, Unreadable };

// What's at [file]; a link to nothing, a folder and a file that doesn't open are Unreadable, as a save may be behind them.
Found Look(const fs::path& file)
{
    std::error_code error;
    if (fs::symlink_status(file, error).type() == fs::file_type::not_found)
        return Found::Nothing;
    if (!fs::is_regular_file(file, error) || error)
        return Found::Unreadable;
    uintmax_t size = fs::file_size(file, error);
    if (error)
        return Found::Unreadable;
    if (size == 0)
        return Found::Empty;
    return std::ifstream(file, std::ios::binary).get() != std::ifstream::traits_type::eof() ? Found::Data : Found::Unreadable;
}

// why [folder] can't be used now, for the player; empty when it can
std::string FolderProblem(const SaveFolder& folder)
{
    std::error_code error;
    fs::file_type type = fs::status(folder.Path, error).type();
    if (type == fs::file_type::not_found)
        return "isn't there. Connect its drive";
    if (!error && type != fs::file_type::directory)
        return "isn't a folder. Put it back";
    fs::directory_iterator listing(folder.Path, error);
    if (error)
        return "can't be opened. Check its drive";
    if (!folder.Place.empty() && PlaceInFileSystem(folder.Path) != folder.Place)
        return "is on a drive that isn't connected. Connect it";
    return "";
}

std::string FolderError(const fs::path& folder, const std::string& problem)
{
    return "The save folder " + problem + ", or pick the folder again in Settings > Saves and rewind.\n\n" + PathToUtf8(folder);
}

std::string SharedError(const char* what, const SaveQuery& query, const fs::path& other, const fs::path& shared)
{
    return "Another game has the same file name, so both would use one " + std::string(what) + ". Rename one of the games together with its save.\n\n"
         + PathToUtf8(query.Rom) + "\n" + PathToUtf8(other) + "\n\nBoth would use " + PathToUtf8(shared);
}

bool IsSameFolder(const fs::path& a, const fs::path& b)
{
    std::error_code error;
    // a slash at the end makes no other folder
    return (a / "").lexically_normal() == (b / "").lexically_normal() || fs::equivalent(a, b, error);
}

// the file name without its extension, as fs::path::stem() has it
std::string_view StemOf(std::string_view path)
{
#ifdef _WIN32
    size_t slash = path.find_last_of("/\\");
#else
    size_t slash = path.rfind('/');
#endif
    std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
    size_t dot = name.rfind('.');
    return dot == std::string_view::npos || dot == 0 ? name : name.substr(0, dot);
}

bool EqualsIgnoringCase(std::string_view a, std::string_view b)
{
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return lower(x) == lower(y); });
}

// A game besides the query's that has its save name, or an empty path; one the library still lists but that was moved or deleted isn't one.
fs::path FindNamesake(const SaveQuery& query)
{
    std::error_code error;
    for (const fs::path& game : query.LibraryGames)
    {
        // on a drive that isn't connected it still counts
        bool isGone = fs::status(game, error).type() == fs::file_type::not_found && fs::is_directory(game.parent_path(), error);
        if (!isGone && !fs::equivalent(game, query.Rom, error))
            return game;
    }
    for (const fs::path& game : query.RecentGames)
    {
        if (fs::exists(game, error) && !fs::equivalent(game, query.Rom, error))
            return game;
    }
    return {};
}

// a save in [folder] whose name differs from [name] only in case, which this file system tells apart
std::string FindOtherSpelling(const fs::path& folder, const std::string& name)
{
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        std::string other = PathToUtf8(it->path().filename());
        if (other != name && EqualsIgnoringCase(other, name) && Look(it->path()) != Found::Empty)
            return other;
    }
    return "";
}

fs::path RomFolderOf(const SaveQuery& query)
{
    fs::path folder = query.Rom.parent_path();
    return folder.empty() ? fs::path(".") : folder;
}

bool HasStates(const fs::path& folder, const fs::path& rom)
{
    for (int slot = 0; slot < SaveSlots::kCount; slot++)
    {
        if (Look(folder / SaveSlots::FileName(rom, slot)) == Found::Data)
            return true;
    }
    return false;
}

fs::path AbsoluteFolder(const std::string& folder)
{
    std::error_code error;
    fs::path whole = fs::absolute(PathFromUtf8(folder), error);
    return error ? PathFromUtf8(folder) : whole;
}

// The settings with each folder once, in the search's order; the ROM's own as the save folder is the same as none.
SaveSettings WithoutRepeats(const SaveQuery& query)
{
    SaveSettings settings = query.Settings;
    std::vector<fs::path> known = {RomFolderOf(query)};
    if (!settings.Folder.Path.empty() && IsSameFolder(settings.Folder.Path, known[0]))
    {
        settings.Folder = {};
        settings.IsBesideRom = true;
    }
    if (!settings.Folder.Path.empty())
        known.push_back(settings.Folder.Path);
    std::erase_if(settings.Earlier, [&](const SaveFolder& folder)
    {
        if (std::any_of(known.begin(), known.end(), [&](const fs::path& other) { return IsSameFolder(other, folder.Path); }))
            return true;
        known.push_back(folder.Path);
        return false;
    });
    return settings;
}

std::string Quoted(const fs::path& path)
{
    return "\"" + PathToUtf8(path) + "\"";
}

}

SaveSettings SaveSettings::Read(const Settings& settings)
{
    SaveSettings read;
    read.IsBesideRom = settings.GetBool("use_rom_dir", true);
    // the app stores a set with one folder in it
    std::vector<std::string> folders = settings.GetStringList("sram_dir");
    std::string folder = folders.empty() ? settings.GetString("sram_dir", "") : folders[0];
    if (!folder.empty())
    {
        read.Folder.Path = AbsoluteFolder(folder);
        std::vector<std::string> place = settings.GetStringList(SAVE_FOLDER_PLACE_KEY);
        if (place.size() == 2 && place[0] == folder)
            read.Folder.Place = place[1];
    }
    const picojson::value* earlier = settings.Find(EARLIER_SAVE_FOLDERS_KEY);
    if (earlier && earlier->is<picojson::array>())
    {
        for (const picojson::value& item : earlier->get<picojson::array>())
        {
            const picojson::array pair = item.is<picojson::array>() ? item.get<picojson::array>() : picojson::array();
            if (pair.size() != 2 || !pair[0].is<std::string>() || !pair[1].is<std::string>() || pair[0].get<std::string>().empty())
                continue;
            if (read.Earlier.size() < MAX_EARLIER_SAVE_FOLDERS)
                read.Earlier.push_back({AbsoluteFolder(pair[0].get<std::string>()), pair[1].get<std::string>()});
        }
    }
    std::string states = settings.GetString("save_state_location", "save_dir");
    read.States = states == "rom_dir" ? StateLocation::RomFolder : states == "internal_dir" ? StateLocation::Internal : StateLocation::SaveFolder;
    return read;
}

#ifdef _WIN32
// a drive that isn't connected has no folder there
std::string PlaceInFileSystem(const fs::path&)
{
    return "";
}
#else
std::string PlaceInFileSystem(const fs::path& folder)
{
    std::error_code error;
    fs::path whole = fs::canonical(folder, error), top = whole;
    struct stat own {}, above {};
    if (error || stat(whole.c_str(), &own) != 0)
        return "";
    while (top.has_relative_path() && stat(top.parent_path().c_str(), &above) == 0 && above.st_dev == own.st_dev)
        top = top.parent_path();
    return PathToUtf8(whole.lexically_relative(top));
}
#endif

void RememberSaveFolder(Settings& settings, const std::string& folder)
{
    const SaveSettings before = SaveSettings::Read(settings);
    auto toList = [](const std::string& folder, const std::string& place)
    {
        return picojson::value(picojson::array {picojson::value(folder), picojson::value(place)});
    };
    // a run's own folder (--setting) is forgotten with it
    auto store = [&](const char* key, const picojson::value& value)
    {
        if (settings.IsOverridden("sram_dir"))
            settings.Override(key, value);
        else
            settings.Set(key, value);
    };
    std::string place = folder.empty() ? "" : PlaceInFileSystem(PathFromUtf8(folder));
    if (!place.empty() || settings.Find(SAVE_FOLDER_PLACE_KEY))
        store(SAVE_FOLDER_PLACE_KEY, place.empty() ? picojson::value(picojson::array()) : toList(folder, place));

    std::vector<SaveFolder> folders = before.Earlier;
    if (!before.Folder.Path.empty())
        folders.insert(folders.begin(), before.Folder);
    std::vector<fs::path> known;
    if (!folder.empty())
        known.push_back(AbsoluteFolder(folder));
    picojson::array list;
    for (const SaveFolder& earlier : folders)
    {
        if (std::any_of(known.begin(), known.end(), [&](const fs::path& other) { return IsSameFolder(other, earlier.Path); }))
            continue;
        known.push_back(earlier.Path);
        if (list.size() < MAX_EARLIER_SAVE_FOLDERS)
            list.push_back(toList(PathToUtf8(earlier.Path), earlier.Place));
        else
            printf("saves: %s is no longer among the earlier save folders\n", Quoted(earlier.Path).c_str());
    }
    if (!list.empty() || settings.Find(EARLIER_SAVE_FOLDERS_KEY))
        store(EARLIER_SAVE_FOLDERS_KEY, picojson::value(list));
}

bool SharesSaveName(std::string_view romA, std::string_view romB)
{
    return EqualsIgnoringCase(StemOf(romA), StemOf(romB));
}

std::vector<fs::path> SavePlaces(const SaveQuery& query)
{
    fs::path beside = query.Rom;
    beside.replace_extension(".sav");
    std::vector<fs::path> places = {beside};
    const SaveSettings& settings = query.Settings;
    if (!settings.Folder.Path.empty())
        places.insert(settings.IsBesideRom ? places.end() : places.begin(), settings.Folder.Path / beside.filename());
    for (const SaveFolder& earlier : settings.Earlier)
        places.push_back(earlier.Path / beside.filename());
    return places;
}

SaveLocation FindSave(const SaveQuery& asked)
{
    SaveQuery query = asked;
    if (!query.Settings.Folder.Path.empty() || !query.Settings.Earlier.empty())
        query.Settings = WithoutRepeats(asked);
    const SaveSettings& settings = query.Settings;
    SaveLocation save;
    save.Places = SavePlaces(query);
    if (save.Places.size() == 1)
    {
        save.File = save.Places[0];
        return save;
    }
    auto refuse = [&](const std::string& why, const std::string& log)
    {
        save.File.clear();
        save.Unreachable.clear();
        save.Error = why;
        save.Log = log;
        return save;
    };
    // which of the places is the ROM's, which the save folder's; the earlier folders' come after both
    const bool hasFolder = !settings.Folder.Path.empty(), isInFolder = hasFolder && !settings.IsBesideRom;
    const size_t besideAt = isInFolder ? 1 : 0, folderAt = isInFolder ? 0 : 1, earlierAt = hasFolder ? 2 : 1;

    std::vector<fs::path> found, unreachable, opened;
    for (size_t i = 0; i < save.Places.size(); i++)
    {
        const fs::path& file = save.Places[i];
        if (i != besideAt)
        {
            const SaveFolder& folder = i >= earlierAt ? settings.Earlier[i - earlierAt] : settings.Folder;
            std::string problem = FolderProblem(folder);
            // the folder in use must be there; without another one the rest is still searched
            if (!problem.empty() && i == 0)
                return refuse(FolderError(folder.Path, problem), "the save folder " + Quoted(folder.Path) + " can't be used");
            if (!problem.empty())
            {
                unreachable.push_back(folder.Path);
                continue;
            }
            opened.push_back(folder.Path);
        }
        Found look = Look(file);
        std::error_code error;
        if (look == Found::Data && (found.empty() || !fs::equivalent(found[0], file, error)))
            found.push_back(file);
        else if (look == Found::Unreadable && found.empty() && (i == 0 || i == besideAt))
            return refuse("The game's save can't be read, so the game isn't started without it.\n\n" + PathToUtf8(file), Quoted(file) + " can't be read");
        else if (look == Found::Unreadable)
            unreachable.push_back(file);
    }
    save.IsNew = found.empty();
    save.File = save.IsNew ? save.Places[0] : found[0];
    const size_t usedAt = std::find(save.Places.begin(), save.Places.end(), save.File) - save.Places.begin();

    // a save in a folder could be another game's
    fs::path namesake = usedAt != besideAt || save.IsNew ? FindNamesake(query) : fs::path();
    if (!namesake.empty() && usedAt != besideAt)
        return refuse(SharedError("save", query, namesake, save.File), Quoted(query.Rom) + " and " + Quoted(namesake) + " would share " + Quoted(save.File));
    for (const fs::path& folder : save.IsNew && namesake.empty() ? opened : std::vector<fs::path>())
    {
        std::string name = PathToUtf8(save.File.filename()), other = FindOtherSpelling(folder, name);
        if (!other.empty())
            return refuse("A save folder has this save with other capitals in its name. Rename it to " + name + ".\n\n" + PathToUtf8(folder / PathFromUtf8(other)),
                Quoted(folder) + " has " + other + ", and the game needs " + name);
    }

    const char* place = usedAt == besideAt ? "beside the ROM" : usedAt == folderAt && hasFolder ? "in the save folder" : "in an earlier save folder";
    if (save.IsNew)
    {
        save.Unreachable = unreachable;
        save.Notice = std::string("No save found: a new one ") + place;
        save.Log = "a new one in " + Quoted(save.File);
    }
    else if (found.size() > 1 || usedAt > 0)
    {
        save.Notice = (found.size() > 1 ? "Several saves found: using the one " : "Using the save ") + std::string(place);
        save.Log = "using " + Quoted(save.File) + " where it is";
    }
    for (size_t i = 1; i < found.size(); i++)
        save.Log += "; another one, left as it is, is " + Quoted(found[i]);
    for (const fs::path& path : unreachable)
        save.Log += (save.Log.empty() ? "" : "; ") + Quoted(path) + " can't be opened, so it isn't known if it has one";
    return save;
}

bool MakeNewSave(const fs::path& file)
{
#ifdef _WIN32
    int made = _wopen(file.c_str(), _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    return made >= 0 && _close(made) == 0;
#else
    int made = open(file.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666);
    return made >= 0 && close(made) == 0;
#endif
}

StateFolders FindStates(const SaveQuery& query, const fs::path& profileDir)
{
    using Location = SaveSettings::StateLocation;
    const SaveSettings& settings = query.Settings;
    const fs::path rom = RomFolderOf(query), internal = profileDir / "savestates";
    const bool hasFolder = !settings.Folder.Path.empty();
    StateFolders states;
    states.IsSaveFolder = settings.States == Location::SaveFolder && !settings.IsBesideRom && hasFolder;
    fs::path first = settings.States == Location::Internal ? internal : states.IsSaveFolder ? settings.Folder.Path : rom;
    if (std::string problem = states.IsSaveFolder ? FolderProblem(settings.Folder) : ""; !problem.empty())
    {
        states.Error = FolderError(first, problem);
        states.Log = "the save folder " + Quoted(first) + " can't be used";
        return states;
    }
    // only the ROM's own folder can't have another game's states of this name
    if (fs::path namesake = IsSameFolder(first, rom) ? fs::path() : FindNamesake(query); !namesake.empty())
    {
        states.Error = SharedError("set of save states", query, namesake, first);
        states.Log = Quoted(query.Rom) + " and " + Quoted(namesake) + " would share the states in " + Quoted(first);
        return states;
    }

    // the save's order, and the profile before the earlier folders
    std::vector<SaveFolder> others = {{rom, ""}, {internal, ""}};
    if (hasFolder)
        others.insert(settings.IsBesideRom ? others.begin() + 1 : others.begin(), settings.Folder);
    others.insert(others.end(), settings.Earlier.begin(), settings.Earlier.end());
    states.Folders = {first};
    for (const SaveFolder& other : others)
    {
        bool isKnown = std::any_of(states.Folders.begin(), states.Folders.end(), [&](const fs::path& known) { return IsSameFolder(known, other.Path); });
        if (isKnown)
            continue;
        if (other.Path != rom && other.Path != internal && !FolderProblem(other).empty())
            states.Log += "states in " + Quoted(other.Path) + " can't be listed, as it can't be opened; ";
        else if (!HasStates(other.Path, query.Rom))
            continue;
        else if (fs::path namesake = other.Path != rom ? FindNamesake(query) : fs::path(); !namesake.empty())
            states.Log += "states in " + Quoted(other.Path) + " aren't listed, as they could be those of " + Quoted(namesake) + "; ";
        else
        {
            states.Folders.push_back(other.Path);
            states.Log += "also listing the ones in " + Quoted(other.Path) + "; ";
        }
    }
    if (!states.Log.empty())
        states.Log += "new ones go to " + Quoted(first);
    return states;
}

}
