// melon.storage blobs under <profile>/lua-data/<game key>/<script>.bin (the app's LuaScriptDataStore.kt), locked for the UI and the snapshot writer
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>

namespace Frontend
{

class LuaScriptDataStore
{
public:
    // native's limit for a saved blob
    static constexpr int MAX_DATA_SIZE = 256 * 1024;

    // [profileDir] holds the lua-data folder; [warn] gets the lines the app logs as warnings (no logging when empty)
    explicit LuaScriptDataStore(std::filesystem::path profileDir, std::function<void(const std::string&)> warn = {});

    // Its data can't be deleted while the session runs, because native would write it back
    void SetSessionGameKey(std::optional<std::string> gameKey);

    // the saved data of [scriptName], or none if there's none or it can't be read
    std::optional<std::string> Read(const std::string& gameKey, const std::string& scriptName);
    // saves [data] for [scriptName], deleting the file when it's empty
    void Write(const std::string& gameKey, const std::string& scriptName, const std::string& data);
    // how many bytes [scriptName] has saved, 0 if nothing
    int64_t GetSize(const std::string& gameKey, const std::string& scriptName);
    // deletes [scriptName]'s data unless its game is running scripts (see SetSessionGameKey)
    void Delete(const std::string& gameKey, const std::string& scriptName);

    // The game code, or for homebrew placeholder codes a hash of [romIdentity] (Library::ConfigKey); none keeps data for the session only
    static std::optional<std::string> GetGameKey(const std::optional<std::string>& gameCode, const std::string& romIdentity);
    // The script's name plus .bin, or a hash when that can't be a file name here; empty only if the hash failed
    static std::string GetFileName(const std::string& scriptName);

private:
    std::optional<std::filesystem::path> GetFile(const std::string& gameKey, const std::string& scriptName) const;
    void Warn(const std::string& message) const;

    std::filesystem::path DataDir;
    std::function<void(const std::string&)> WarnLine;
    std::mutex Lock;
    // under Lock
    std::optional<std::string> SessionGameKey;
};

}
