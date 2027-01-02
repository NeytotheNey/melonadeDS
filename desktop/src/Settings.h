// One JSON object in settings.json; command-line values override and are never written; UI thread only.
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "picojson/picojson.h"

namespace Frontend
{

// Finds the profile folder: --profile, a temp folder for scripted runs, portable.txt, else %APPDATA%.
std::filesystem::path ResolveProfileDir(const std::string& profileArg, bool scripted, const std::filesystem::path& exeDir, bool& temporary);

// a path from a UTF-8 string (SDL's), and back
std::filesystem::path PathFromUtf8(const std::string& text);
std::string PathToUtf8(const std::filesystem::path& path);

#ifndef _WIN32
// A data file the Linux install puts in share/melonadeDS/ as [installed] (CMakeLists.txt): there, beside the binary's bin/ folder
// (<exe dir>/../share/melonadeDS/), else [inSource] under the source tree's desktop/third_party/, compiled in, for a build that isn't installed
std::filesystem::path FindDataFile(const std::string& installed, const std::string& inSource);
// that share/melonadeDS/ beside the binary's bin/ folder, or empty for a build that isn't installed
std::filesystem::path InstalledDataDir();
// $XDG_CONFIG_HOME, ~/.config without it (or with a relative one); empty without HOME either
std::filesystem::path XdgConfigHome();
// $XDG_CACHE_HOME/melonadeDS, ~/.cache/melonadeDS without it (or with a relative one); empty without HOME either
std::filesystem::path XdgCacheDir();
// the pictures folder of user-dirs.dirs (XDG_PICTURES_DIR), else ~/Pictures, with melonadeDS/ under it; empty without HOME
std::filesystem::path XdgPicturesDir();
#endif

// picojson::parse with a nesting limit of 64 so deep input cannot overflow the stack; it reads one value, and [hasMore] is set when other text follows it.
std::string ParseJson(const std::string& text, picojson::value& out, bool* hasMore = nullptr);

class Settings
{
public:
    // reads [dir]\settings.json; a missing file is an empty one, and one that doesn't parse is kept as settings.json.bad on the first save
    bool Load(const std::filesystem::path& dir);
    // writes the stored values (never the overrides) through a temporary file, so a crash can't leave half a file
    bool Save();
    const std::filesystem::path& Dir() const { return ProfileDir; }
    std::filesystem::path File() const { return ProfileDir / "settings.json"; }

    // the run's value: the override if there is one, else the stored value; null if neither
    const picojson::value* Find(const std::string& key) const;
    std::string GetString(const std::string& key, const std::string& fallback) const;
    bool GetBool(const std::string& key, bool fallback) const;
    int GetInt(const std::string& key, int fallback) const;
    // a list of strings (rom_search_dirs); empty when the key is missing or isn't an array
    std::vector<std::string> GetStringList(const std::string& key) const;

    // Stores a runtime change unless the command line overrides the key; [save] false defers the write.
    void Set(const std::string& key, const picojson::value& value, bool save = true);
    // writes the file if a Set(..., false) left a change unwritten (the library's last focused game, at a game's start and at exit)
    bool SaveIfChanged() { return Unsaved ? Save() : true; }
    // a stored value written whatever the overrides say (the window places, which have overrides of their own)
    void SetStored(const std::string& key, const picojson::value& value);
    // Moves [from]'s value to [to] when [to] has none; [from] is no longer written.
    void RenameStored(const std::string& from, const std::string& to);
    const picojson::value* FindStored(const std::string& key) const;

    // a value for this run only (the command line)
    void Override(const std::string& key, const picojson::value& value) { Overrides[key] = value; }
    bool IsOverridden(const std::string& key) const { return Overrides.count(key) != 0; }

    // --setting KEY=VALUE's value: true/false, a number, or else a string
    static picojson::value ParseValue(const std::string& text);

private:
    std::filesystem::path ProfileDir;
    picojson::object Stored;
    std::map<std::string, picojson::value> Overrides;
    bool KeepBadFile = false;
    bool Unsaved = false;
};

}
