// The app's LuaScriptFolderSync.kt rules that keep a game's script list in step with its linked folder
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Frontend
{

struct RomLuaScript
{
    std::string FileName;
    bool Enabled = false;
    std::map<std::string, std::string> Options;

    bool operator==(const RomLuaScript& other) const = default;
};

namespace LuaScriptFolderSync
{

// An unreadable or empty folder keeps the list, as Android can list a hidden folder as empty (code-notes.md, Desktop app)
std::vector<RomLuaScript> Sync(const std::vector<RomLuaScript>& scripts, bool hasFolder,
    const std::optional<std::vector<std::string>>& folderScriptNames, bool isListingComplete = true);

// whether a listing of [folderScriptNames] should count as unreadable because it's empty while [knownScriptCount] scripts are expected in it
bool IsSuspiciouslyEmpty(size_t knownScriptCount, const std::vector<std::string>& folderScriptNames);

}

}
