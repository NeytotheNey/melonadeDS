// What the cheat screens share: the form for one of the player's cheats, and names from imported files on one line.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "cheats/CheatModel.h"
#include "Screen.h"

namespace Ui
{

// A new cheat in the folder, or [cheat] to change when it has an id; [isGba]: with a GBA game's codes.
std::unique_ptr<Screen> MakeCheatFormScreen(int64_t folderId, const Frontend::Cheat& cheat, bool isGba);

// picks a GBA game's cheat file and adds it to the cheats of [rom]
void ImportGbaCheats(App& app, const Frontend::CheatRom& rom);

// [text] with its line breaks and other control characters as spaces, at most [maxBytes] long
std::string OneLine(const std::string& text, size_t maxBytes);

}
