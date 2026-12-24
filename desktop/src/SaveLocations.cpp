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
#include <fstream>

#include "SaveSlots.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

constexpr const char* SHARED_NAME_ERROR = "Another game has the same file name and would share this save. Rename one, with its save";
constexpr const char* SHARED_STATES_ERROR = "Another game has the same file name and would share these save states. Rename one, with its files";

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

// why the save folder can't be used now, for the player; empty when it can
std::string FolderProblem(const SaveSettings& settings)
{
    std::error_code error;
    fs::file_type type = fs::status(settings.Folder, error).type();
    if (type == fs::file_type::not_found)
        return "The save folder isn't there. Connect its drive, or change it in Settings > Saves and rewind";
    if (!error && type != fs::file_type::directory)
        return "The save folder isn't a folder. Change it in Settings > Saves and rewind";
    fs::directory_iterator listing(settings.Folder, error);
    if (error)
        return "The save folder can't be opened. Check its drive, or change it in Settings > Saves and rewind";
    if (!settings.FolderPlace.empty() && PlaceInFileSystem(settings.Folder) != settings.FolderPlace)
        return "The save folder's drive isn't connected. Connect it, or pick the folder again in Settings";
    return "";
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
        std::error_code error;
        fs::path whole = fs::absolute(PathFromUtf8(folder), error);
        read.Folder = error ? PathFromUtf8(folder) : whole;
        std::vector<std::string> place = settings.GetStringList(SAVE_FOLDER_PLACE_KEY);
        if (place.size() == 2 && place[0] == folder)
            read.FolderPlace = place[1];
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

bool SharesSaveName(std::string_view romA, std::string_view romB)
{
    return EqualsIgnoringCase(StemOf(romA), StemOf(romB));
}

std::vector<fs::path> SavePlaces(const SaveQuery& query)
{
    fs::path beside = query.Rom;
    beside.replace_extension(".sav");
    if (query.Settings.Folder.empty())
        return {beside};
    fs::path inFolder = query.Settings.Folder / beside.filename();
    return query.Settings.IsBesideRom ? std::vector {beside, inFolder} : std::vector {inFolder, beside};
}

SaveLocation FindSave(const SaveQuery& query)
{
    SaveLocation save;
    save.Places = SavePlaces(query);
    save.File = save.Places[0];
    if (save.Places.size() == 1)
        return save;

    auto refuse = [&](const std::string& why, const std::string& log)
    {
        save.File.clear();
        save.Error = why;
        save.Log = log;
        return save;
    };
    const bool isBeside = query.Settings.IsBesideRom;
    const fs::path& folder = query.Settings.Folder;
    std::string problem = FolderProblem(query.Settings);
    if (!problem.empty() && !isBeside)
        return refuse(problem, "the save folder " + Quoted(folder) + " can't be used");
    std::error_code error;
    if (problem.empty() && fs::equivalent(folder, RomFolderOf(query), error))
    {
        save.File = save.Places[isBeside ? 0 : 1];
        save.Places = {save.File};
        return save;
    }

    Found first = Look(save.Places[0]), second = problem.empty() || !isBeside ? Look(save.Places[1]) : Found::Unreadable;
    if (first == Found::Unreadable)
        return refuse("The game's save can't be read, so it isn't started without it", Quoted(save.Places[0]) + " can't be read");
    if (first != Found::Data && second == Found::Unreadable)
        return refuse(!problem.empty() ? problem : "The game's save can't be read, so it isn't started without it",
            Quoted(save.Places[1]) + " can't be read, and " + Quoted(save.Places[0]) + " has no save");
    if (first != Found::Data && second == Found::Data)
        save.File = save.Places[1];
    save.IsNew = first != Found::Data && second != Found::Data;

    // a save in the folder could be another game's
    bool isInFolder = (save.File == save.Places[0]) != isBeside;
    std::string name = PathToUtf8(save.File.filename());
    if (fs::path other = isInFolder ? FindNamesake(query) : fs::path(); !other.empty())
        return refuse(SHARED_NAME_ERROR, Quoted(query.Rom) + " and " + Quoted(other) + " would share " + Quoted(save.File));
    if (std::string other = isInFolder && save.IsNew ? FindOtherSpelling(folder, name) : ""; !other.empty())
        return refuse("The save folder has this save with other capitals in its name. Rename it like the game",
            Quoted(folder) + " has " + other + ", and the game needs " + name);

    if (save.IsNew)
    {
        save.Notice = isBeside ? "No save found: a new one beside the ROM" : "No save found: a new one in the save folder";
        save.Log = "a new one in " + Quoted(save.File) + "; there's none in " + Quoted(save.Places[1]);
    }
    else if (save.File == save.Places[1])
    {
        save.Notice = isBeside ? "Using the save in the save folder, not beside the ROM"
                               : "Using the save beside the ROM, not in the save folder";
        save.Log = "using " + Quoted(save.File) + " where it is; there's none in " + Quoted(save.Places[0]);
    }
    else if (second == Found::Data && !fs::equivalent(save.Places[0], save.Places[1], error))
    {
        save.Notice = isBeside ? "Two saves found: using the one beside the ROM"
                               : "Two saves found: using the save folder's";
        save.Log = "using " + Quoted(save.File) + "; another one, left as it is, is " + Quoted(save.Places[1]);
    }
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
    StateFolders states;
    states.IsSaveFolder = settings.States == Location::SaveFolder && !settings.IsBesideRom && !settings.Folder.empty();
    fs::path first = settings.States == Location::Internal ? internal : states.IsSaveFolder ? settings.Folder : rom;
    std::string problem = settings.Folder.empty() ? "" : FolderProblem(settings);
    if (states.IsSaveFolder && !problem.empty())
    {
        states.Error = problem;
        states.Log = "the save folder " + Quoted(settings.Folder) + " can't be used";
        return states;
    }
    std::error_code error;
    auto isSame = [&](const fs::path& a, const fs::path& b) { return a == b || fs::equivalent(a, b, error); };
    // only the ROM's own folder can't have another game's states of this name
    const bool isShared = !isSame(first, rom);
    fs::path namesake = isShared ? FindNamesake(query) : fs::path();
    if (!namesake.empty())
    {
        states.Error = SHARED_STATES_ERROR;
        states.Log = Quoted(query.Rom) + " and " + Quoted(namesake) + " would share the states in " + Quoted(first);
        return states;
    }
    states.Folders = {first};
    for (const fs::path& other : {settings.Folder, rom, internal})
    {
        bool isKnown = std::any_of(states.Folders.begin(), states.Folders.end(), [&](const fs::path& known) { return isSame(known, other); });
        if (other.empty() || isKnown)
            continue;
        if (other == settings.Folder && !problem.empty())
            states.Log += "states in " + Quoted(other) + " can't be listed, as it can't be opened; ";
        else if (!HasStates(other, query.Rom))
            continue;
        else if (other != rom && !(namesake = FindNamesake(query)).empty())
            states.Log += "states in " + Quoted(other) + " aren't listed, as they could be those of " + Quoted(namesake) + "; ";
        else
        {
            states.Folders.push_back(other);
            states.Log += "also listing the ones in " + Quoted(other) + "; ";
        }
    }
    if (!states.Log.empty())
        states.Log += "new ones go to " + Quoted(first);
    return states;
}

}
