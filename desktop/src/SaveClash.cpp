#include "SaveClash.h"

#include <cstdio>

#include "FileUtil.h"
#include "Settings.h"
#include "lua/LuaText.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// The system of the ROM at [path], for an archive the one of the entry that would start; none for a file that holds no ROM.
std::optional<RomSystem> SystemOf(const fs::path& path)
{
    if (!IsArchiveName(path))
        return SystemOfRomName(PathToUtf8(path.filename()));
    ArchiveEntry entry;
    std::string error;
    bool isUnreadable = false;
    if (FindRomInArchive(path, entry, error, &isUnreadable))
        return SystemOfRomName(entry.Name);
    if (isUnreadable)
        fprintf(stderr, "save clash: %s: %s, so the system of its ROM isn't known\n", PathToUtf8(path).c_str(), error.c_str());
    return std::nullopt;
}

// as GameSession::SavePathOf replaces the ending
std::string SaveBaseName(const std::string& fileName)
{
    return PathToUtf8(PathFromUtf8(fileName).stem());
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

std::string FindSaveClashBeside(const fs::path& rom)
{
    std::string name = PathToUtf8(rom.filename());
    std::optional<RomSystem> system = SystemOf(rom);
    if (!system && IsArchiveName(rom))
        return ""; // nothing in it can start
    // a file with another ending starts as a DS ROM
    SaveFileUser game {name, system.value_or(RomSystem::Ds)};

    std::vector<SaveFileUser> others;
    std::error_code error;
    fs::path folder = rom.has_parent_path() ? rom.parent_path() : fs::path(".");
    fs::directory_iterator it(folder, error), end;
    for (; !error && it != end; it.increment(error))
    {
        std::string otherName = PathToUtf8(it->path().filename());
        std::error_code typeError;
        // the name first, so only the archives of that name are opened
        if (otherName == name || !HasSameSaveName(name, otherName) || !it->is_regular_file(typeError))
            continue;
        if (std::optional<RomSystem> otherSystem = SystemOf(it->path()))
            others.push_back({otherName, *otherSystem});
    }
    if (error)
        fprintf(stderr, "save clash: can't list %s (%s)\n", PathToUtf8(folder).c_str(), error.message().c_str());
    const SaveFileUser* clash = FindSaveClash(game, others);
    return clash ? clash->FileName : "";
}

std::string SaveClashText(const std::string& clash)
{
    return clash + ", a game for the other system, has the same name and would use the same save file. Rename one of the two files, then try again.";
}

}
