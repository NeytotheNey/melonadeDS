// A GBA game's cheats: its codes as mGBA takes them, and the .cheats and .cht files, with the rules of the app's GbaCheatCode and GbaCheatFileParser.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "CheatModel.h"

namespace Frontend
{

constexpr size_t GBA_HEADER_SIZE = 0xC0;

// The game of a GBA ROM that starts with [header] and whose whole CRC32 is [crc32]: a ROM hack often keeps its base game's header.
std::optional<CheatRom> GbaCheatRom(std::string_view header, uint32_t crc32, const std::string& name);

// The code's lines, which blanks or + part: XXXXXXXX:YY (or 4 or 8 digits), XXXXXXXX YYYYYYYY or XXXXXXXX YYYY; none when a part is something else.
std::optional<std::vector<std::string>> GbaCheatLines(std::string_view code);
// what's typed in upper case, without what no code has; a whole code gets a line for each of its lines
std::string FormatGbaCheatCode(std::string_view text);
// why GbaCheatLines refuses [text], in words for the form; null when it doesn't
const char* GbaCheatProblem(std::string_view text);

constexpr size_t GBA_CHEAT_FILE_BYTES = 1024 * 1024;

struct GbaCheatFile
{
    enum class Kind { Cheats, Empty, Unsupported, TooLarge } Result = Kind::Unsupported;
    std::vector<ParsedCheat> Cheats; // an unnamed one has a name for the list
    size_t Skipped = 0;              // the ones whose code isn't one
};
// mGBA's .cheats or libretro's .cht file
GbaCheatFile ParseGbaCheats(std::string_view file);

}
