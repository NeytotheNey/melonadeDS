// The two cheat database files: the R4 cards' usrcheat.dat and the XML ones. Both come from the internet, so every size in them is checked.
#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "CheatModel.h"

namespace Frontend
{

struct CheatLimits
{
    size_t Games = 65536, Cheats = 2000000;
    size_t NameBytes = 512, DescriptionBytes = 8192, CodeBytes = 1024 * 1024;
};

struct CheatParseResult
{
    bool IsOk = false;
    std::string DatabaseName;
    // why not; empty when [onGame] stopped it
    std::string Error;
};

// Takes each game with its cheats and how much of the file is read, 0 to 1; false stops.
using CheatGameSink = std::function<bool(const ParsedGame& game, float progress)>;

CheatParseResult ParseUsrCheats(std::string_view file, const CheatGameSink& onGame, const CheatLimits& limits = {});
CheatParseResult ParseXmlCheats(std::string_view file, const CheatGameSink& onGame, const CheatLimits& limits = {});

// The counts over a whole file, which the parsers share.
class CheatFileCount
{
public:
    explicit CheatFileCount(const CheatLimits& limits) : Limits(limits) {}
    // each false once the file has too much in it
    bool AddGame() { return ++Games <= Limits.Games; }
    bool AddCheats(size_t count) { return (Cheats += count) <= Limits.Cheats; }

private:
    const CheatLimits& Limits;
    size_t Games = 0, Cheats = 0;
};

constexpr const char* CHEAT_FILE_DAMAGED = "the file is damaged or cut off";
constexpr const char* CHEAT_FILE_TOO_LARGE = "the file has too many cheats";

}
