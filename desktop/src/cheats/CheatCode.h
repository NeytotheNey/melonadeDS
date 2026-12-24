// Action Replay codes as text, and the key that matches a ROM to its cheats.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "CheatModel.h"

namespace Frontend
{

constexpr size_t ROM_HEADER_SIZE = 0x200;

// The game code and header checksum of a ROM that starts with [header]; none when it's shorter than ROM_HEADER_SIZE.
std::optional<CheatRom> CheatRomFromHeader(std::string_view header, const std::string& name);

// [text]'s hex digits in upper case, two groups of eight to a line; the rest is dropped
std::string FormatCheatCode(std::string_view text);

// The code's words; none when they aren't pairs of eight hex digits, or when the core would read past the code's end.
std::optional<std::vector<uint32_t>> ParseCheatCode(std::string_view text);
// why ParseCheatCode refuses [text], in words for the form; null when it doesn't
const char* CheatCodeProblem(std::string_view text);

}
