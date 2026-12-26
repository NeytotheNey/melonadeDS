// The cheats' data, as the database keeps it and as the file parsers hand it over.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Frontend
{

// A game as cheats name it: the header's game code and its checksum, eight upper case hex digits. A GBA game's checksum is the whole ROM's.
struct CheatRom
{
    std::string Name, GameCode, Checksum;
    bool IsGba = false;
};

struct CheatGame
{
    int64_t Id = 0;
    std::string Name;
    bool IsGba = false;
};

struct CheatFolder
{
    int64_t Id = 0;
    std::string Name;
};

struct Cheat
{
    int64_t Id = 0;
    std::string Name, Description;
    std::string Code; // hex words with spaces between them
    bool IsEnabled = false;
    std::string FolderName; // only from CheatDb::EnabledCheats
};

struct ParsedCheat
{
    std::string Name, Description, Code;
};

struct ParsedFolder
{
    std::string Name;
    std::vector<ParsedCheat> Cheats;
};

struct ParsedGame
{
    CheatRom Rom;
    std::vector<ParsedFolder> Folders;
};

}
