#include "SaveClash.h"

#include <cstdio>
#include <map>
#include <utility>

#include "FileUtil.h"
#include "Library.h"
#include "Settings.h"
#include "lua/LuaText.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// The system of the ROM at [path], for an archive its ROM's; none for a file that holds no ROM, or with [problem] an archive that can't tell.
std::optional<RomSystem> SystemOf(const fs::path& path, std::string& problem)
{
    if (!IsArchiveName(path))
    {
        // a DS ROM that only the command line starts
        if (LuaText::CompareIgnoringCase(LuaText::ToUtf16(PathToUtf8(path.extension())), u".srl") == 0)
            return RomSystem::Ds;
        return SystemOfRomName(PathToUtf8(path.filename()));
    }
    ArchiveEntry entry;
    std::string error;
    ArchiveProblem found;
    if (FindRomInArchive(path, entry, error, &found))
        return SystemOfRomName(entry.Name);
    if (found != ArchiveProblem::NoRom)
        problem = error;
    return std::nullopt;
}

// as GameSession::SavePathOf replaces the ending
std::string SaveBaseName(const std::string& fileName)
{
    return PathToUtf8(PathFromUtf8(fileName).stem());
}

std::string ClashText(const std::string& clash, const std::string& save)
{
    return clash + ", a game for the other system, has the same name and would use the same save file. Rename one of the two games. If " + save
        + " is that game's, rename it, the game's savestates and its files in save-backups too.";
}

std::string UnknownText(const std::string& unread, const std::string& reason, const std::string& save, const std::string& fix)
{
    return unread + " can't be read (" + reason + "), so it isn't known whose save " + save + " is. " + fix;
}

}

bool HasSameSaveName(const std::string& fileName, const std::string& otherFileName)
{
    return LuaText::CompareIgnoringCase(LuaText::ToUtf16(SaveBaseName(fileName)), LuaText::ToUtf16(SaveBaseName(otherFileName))) == 0;
}

const SaveFileUser* FindSaveClash(const SaveFileUser& game, const std::vector<SaveFileUser>& others)
{
    for (const SaveFileUser& other : others)
    {
        if (other.System != game.System && HasSameSaveName(game.FileName, other.FileName))
            return &other;
    }
    return nullptr;
}

void MarkSaveClashes(std::vector<LibraryEntry>& games)
{
    // a save's folder and its name, compared as HasSameSaveName does
    using Save = std::pair<std::u16string, std::u16string>;
    auto saveOf = [](const LibraryEntry& e)
    {
        return Save(LuaText::ToUtf16(e.Path.substr(0, e.Path.size() - e.FileName.size())), LuaText::ToUtf16(SaveBaseName(e.FileName)));
    };
    auto isBefore = [](const Save& a, const Save& b)
    {
#ifdef _WIN32
        // a row keeps the folder as it was written when the file was read
        int folders = LuaText::CompareIgnoringCase(a.first, b.first);
#else
        int folders = a.first.compare(b.first);
#endif
        return folders != 0 ? folders < 0 : LuaText::CompareIgnoringCase(a.second, b.second) < 0;
    };
    // (an archive's system is known once it was read, a plain file's by its ending)
    auto isKnown = [](const LibraryEntry& e) { return e.State == LibraryEntry::kRead || !e.IsArchive(); };
    std::map<Save, std::vector<LibraryEntry*>, decltype(isBefore)> gbaGames(isBefore);
    for (LibraryEntry& e : games)
    {
        if (isKnown(e) && e.System == RomSystem::Gba)
            gbaGames[saveOf(e)].push_back(&e);
    }
    if (gbaGames.empty())
        return;
    for (LibraryEntry& e : games)
    {
        if (!isKnown(e) || e.System != RomSystem::Ds)
            continue;
        auto found = gbaGames.find(saveOf(e));
        if (found == gbaGames.end())
            continue;
        e.SaveClash = found->second[0]->FileName;
        for (LibraryEntry* gba : found->second)
            gba->SaveClash = e.FileName;
    }
}

std::string FindSaveClashBeside(const fs::path& rom, bool isSlotRom)
{
    std::string name = PathToUtf8(rom.filename()), save = SaveBaseName(name) + ".sav", problem;
    std::optional<RomSystem> system = isSlotRom ? RomSystem::Gba : SystemOf(rom, problem);
    if (!system && IsArchiveName(rom))
        return ""; // nothing in it can start
    // a file with another ending starts as a DS ROM
    SaveFileUser game {name, system.value_or(RomSystem::Ds)};

    std::vector<SaveFileUser> others;
    std::string unknown;
    std::error_code error;
    fs::path folder = rom.has_parent_path() ? rom.parent_path() : fs::path(".");
    fs::directory_iterator it(folder, error), end;
    for (; !error && it != end; it.increment(error))
    {
        std::string otherName = PathToUtf8(it->path().filename());
        std::error_code typeError;
        // the name first, so only the archives of that name are opened; a link to a drive that is away counts too
        if (otherName == name || !HasSameSaveName(name, otherName) || it->is_directory(typeError))
            continue;
        problem.clear();
        if (std::optional<RomSystem> otherSystem = SystemOf(it->path(), problem))
            others.push_back({otherName, *otherSystem});
        else if (!problem.empty())
            unknown = UnknownText(otherName, problem, save, "Repair " + otherName + ", or rename " + name + ", and " + save + " too if it's this game's.");
    }
    if (error)
        unknown = UnknownText("The game's folder", error.message(), save, "Make the folder readable, then try again.");
    if (const SaveFileUser* clash = FindSaveClash(game, others))
        return ClashText(clash->FileName, save);
    // a DS game and its slot start as they always did
    if (game.System == RomSystem::Gba && !isSlotRom)
        return unknown;
    if (!unknown.empty())
        fprintf(stderr, "save clash: %s: %s\n", PathToUtf8(rom).c_str(), unknown.c_str());
    return "";
}

}
