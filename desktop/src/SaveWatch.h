// Watches the folder of the running game's save about once a second, off the UI thread, for a drive that goes and comes back; UI thread.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>

#include "FolderProbe.h"
#include "SaveLocations.h"

namespace Frontend
{

class SaveWatch
{
public:
    enum class Event { None, Lost, Back, FirstData };

    // [file] is empty for a game whose save isn't watched; its folder is on its drive now
    void Begin(const std::filesystem::path& file, const std::string& place, bool hasData);
    void End() { File.clear(); }
    // each pass of the main loop
    Event Update(FolderProbe& probe, int64_t nowMs);
    bool IsLost() const { return !File.empty() && Lost; }

    static constexpr int64_t INTERVAL_MS = 1000, LIMIT_MS = 2000;

private:
    std::filesystem::path File;
    std::string Place;
    bool Lost = false, HasData = false;
    int64_t AskedAt = 0;
    std::optional<FolderProbe::Ticket> Asked;
};

}
