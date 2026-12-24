// What the library and the details draw for a game: its cover, or its crest or icon in its tint, and facts as text.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "imgui.h"
#include "CrestPattern.h"
#include "Library.h"
#include "Terminal.h"

namespace Ui
{

class App;

// the crests of the games drawn so far, kept by a screen since making one allocates
class CrestCache
{
public:
    const CrestPattern& Of(const Frontend::LibraryEntry& entry);

private:
    std::unordered_map<std::string, CrestPattern> Patterns;
};

// the box art or title screen; null when there's only a small icon, or nothing
const Frontend::ArtRef* CoverOf(const Frontend::LibraryEntry& entry);
// the game's tint, and the color its crest and frames have: the tint in the dark theme, else black
ImU32 GameTintOf(App& app, const Frontend::LibraryEntry& entry);
ImU32 GameInk(App& app, const Frontend::LibraryEntry& entry);
// [cover] cut to fill [min, max], with a frame [border] reference pixels wide; false if it's not loaded yet
bool FramedCover(App& app, const Frontend::ArtRef& cover, ImVec2 min, ImVec2 max, ImU32 ink, float border);
// What stands for a game without a cover: its crest, or without crests (terminal_crests) its icon, or its title's first letters.
void GameEmblem(App& app, CrestCache& crests, const Frontend::LibraryEntry& entry, ImVec2 min, ImVec2 max, ImU32 ink);
// a row's or header's picture: the cover, else the emblem [inset] in, on the tint in the light theme
void GameThumbnail(App& app, CrestCache& crests, const Frontend::LibraryEntry& entry, ImVec2 min, ImVec2 max, float inset);

// A game's title in the first of [sizes] that shows all of it, else cut off in the last one; too slow for every frame.
struct TitleSize { float Size; int Lines; };
std::vector<BigLine> FitTitle(App& app, const std::string& title, const std::vector<TitleSize>& sizes, float width);

// Draws the art on its tinted card, or the banner icon; true if it was downloaded art.
bool GameArt(App& app, ImDrawList* draw, const Frontend::LibraryEntry& entry, ImVec2 min, ImVec2 max, float rounding, float fraction);
// Draws [file]'s image over [min, max], whole or cover; false if not loaded yet.
bool ArtImage(App& app, ImDrawList* draw, const Frontend::ArtRef& file, ImVec2 min, ImVec2 max, float rounding, bool cover);

// the date and time it was played, "Nov 18, 2026, 9:41 PM" ("Never" when never)
std::string PlayedDate(int64_t lastPlayedMs);
// "128 MB", "512 KB"
std::string SizeText(uint64_t bytes);
// "today", "yesterday", "3 days ago" for a time in ms since 1970
std::string DaysAgo(int64_t ms);

// Where the game's details came from: cached, not found, no hash, no key, not downloaded.
std::string MetadataCredit(const Frontend::LibraryEntry& entry, bool hasKey);
// where its art came from (RetroAchievements or the libretro thumbnails, with its No-Intro name), or why there's none
std::string ArtCredit(const Frontend::LibraryEntry& entry, bool libretro);

}
