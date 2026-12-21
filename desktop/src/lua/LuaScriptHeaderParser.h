// The app's LuaScriptHeaderParser.kt (rules in MODS.md), run without Lua; lengths count UTF-16 units as in Kotlin
#pragma once

#include <string_view>

#include "lua/LuaScriptOption.h"

namespace Frontend::LuaScriptHeaderParser
{

constexpr int READ_LIMIT = 8 * 1024;
// what StartsWithDescription needs of a file
constexpr int FIRST_LINE_READ_LIMIT = 512;
constexpr int MAX_OPTIONS = 16;
constexpr int MAX_LABEL_LENGTH = 60;
constexpr int MAX_CHOICE_VALUES = 8;
constexpr int MAX_CHOICE_VALUE_LENGTH = 24;
constexpr int MAX_NUMBER_STEPS = 1000;

// [source] is the start of the file, READ_LIMIT + 1 bytes being enough to know it goes on
LuaScriptHeader Parse(std::string_view source);

// A description line first is what makes a .lua file in a subfolder a script rather than a module
bool StartsWithDescription(std::string_view bytes);

}
