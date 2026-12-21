// The app's LuaScriptStorage.kt over std::filesystem; nothing here logs, so the results carry what the caller should log
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lua/LuaScriptFolderContent.h"
#include "lua/LuaScriptOption.h"

namespace Frontend::LuaScriptStorage
{

constexpr int MAX_SCRIPT_SIZE = 1024 * 1024;

// a script in a linked folder, [Name] being its path in it (aim.lua, my-mod/main.lua)
struct ScriptFile
{
    std::string Name;
    std::filesystem::path Path;
};

// the scripts in a linked folder, in path order, with [IsComplete] false when some could be missing (see LuaScriptFolderSync::Sync)
struct ScriptListing
{
    std::vector<ScriptFile> Scripts;
    bool IsComplete = true;
};

struct ReadResult
{
    enum class Kind
    {
        Success,
        FolderNotFound,
        FileNotFound,
        TooLarge,
        Failed,
    };
    Kind ResultKind = Kind::Failed;
    // the script, for Success
    std::string Source;
};

// the result's name, as the app logs it ("Skipping Lua script x.lua: FileNotFound")
const char* ResultName(ReadResult::Kind kind);

// It walks the subfolders and reads file starts, so not on the emulator thread's frame loop
std::optional<ScriptListing> ListScripts(const std::filesystem::path& folder);

// An empty listing gives FolderNotFound for every script, as for a hidden folder (see LuaScriptFolderSync::Sync)
std::vector<std::pair<std::string, ReadResult>> ReadScripts(const std::optional<std::filesystem::path>& folder,
    const std::vector<std::string>& fileNames);

// one script file by its path, outside any linked folder (the command line's --lua-script): FileNotFound when it isn't a file
ReadResult ReadScriptFile(const std::filesystem::path& file);

// the script's header from the start of the file, or none if it can't be read
std::optional<LuaScriptHeader> ReadHeader(const std::filesystem::path& scriptFile);

// up to [limit] bytes from the start of [file], or none if it can't be opened or read
std::optional<std::string> ReadAtMost(const std::filesystem::path& file, size_t limit);

// one folder's entries for LuaScriptFolderContent::Walk, by path; none when it can't be listed
std::optional<std::vector<LuaScriptFolderContent::Child<std::filesystem::path>>> ListChildren(const std::filesystem::path& folder);

// A module scripts can require by [Name], with its [Source] or none and the reason it was left out (empty when it wasn't)
struct FolderModule
{
    std::string Name;
    std::string Path;
    std::optional<std::string> Source;
    std::string LeftOutReason;
};

// [Pixels] are unpremultiplied, while MelonDSAndroid::LuaFolderContent wants them premultiplied
struct FolderImage
{
    std::string Path;
    int Width = 0;
    int Height = 0;
    std::vector<uint32_t> Pixels;
    std::string LeftOutReason;
};

struct FolderContent
{
    std::vector<FolderModule> Modules;
    std::vector<FolderImage> Images;
    // a cap on folders or files stopped the walk, so some were left out (the app logs a warning)
    bool GaveUp = false;
};

// [ReadSize] reads only the header, so an image over the caps is never decoded
struct ImageDecoder
{
    std::function<bool(const std::filesystem::path& file, int& width, int& height)> ReadSize;
    std::function<bool(const std::filesystem::path& file, int& width, int& height, std::vector<uint32_t>& pixels)> Decode;
};

// It lists up to 65 folders and reads a few MB, so not on the UI or emulator thread's frame loop
std::optional<FolderContent> ReadFolderContent(const std::filesystem::path& folder, const std::set<std::string>& scriptPaths,
    const ImageDecoder& decoder);

}
