// Card drawing shared by the library and details screens: downloaded art or tinted banner icon, and facts text.
#pragma once

#include <cstdint>
#include <string>

#include "imgui.h"
#include "Library.h"

namespace Ui
{

class App;

// Draws the art on its tinted card, or the banner icon; true if it was downloaded art.
bool GameArt(App& app, ImDrawList* draw, const Frontend::LibraryEntry& entry, ImVec2 min, ImVec2 max, float rounding, float fraction);
// The same with the icon centered in [iconMin, iconMax], for a mosaic tile.
bool GameArtIn(App& app, ImDrawList* draw, const Frontend::LibraryEntry& entry, ImVec2 min, ImVec2 max, float rounding, ImVec2 iconMin,
    ImVec2 iconMax, float fraction);

// Draws [file]'s image over [min, max], whole or cover; false if not loaded yet.
bool ArtImage(App& app, ImDrawList* draw, const Frontend::ArtRef& file, bool topScreen, ImVec2 min, ImVec2 max, float rounding, bool cover);
// a title screen's file (title.png), which shows its top screen when it fills a tile
bool IsTitleArt(const Frontend::ArtRef& file);
// a darkening along the bottom of [min, max] from [top] down, under text drawn over art
void Scrim(App& app, ImDrawList* draw, ImVec2 min, ImVec2 max, float top, float rounding);

// "Played 3 days ago", "Played yesterday", ... ("" when never); [now] in ms since 1970 (0: the clock's)
std::string PlayedText(int64_t lastPlayedMs, int64_t now = 0);
// the date and time it was played, "Nov 18, 2026, 9:41 PM" ("Never" when never)
std::string PlayedDate(int64_t lastPlayedMs);
// the region as a short tag ("USA", "EUR", "JPN", ...)
std::string RegionShort(const std::string& gameCode);
// "128 MB", "512 KB"
std::string SizeText(uint64_t bytes);
// "today", "yesterday", "3 days ago" for a time in ms since 1970
std::string DaysAgo(int64_t ms);

// Where the game's details came from: cached, not found, no hash, no key, not downloaded.
std::string MetadataCredit(const Frontend::LibraryEntry& entry, bool hasKey);
// where its art came from (RetroAchievements or the libretro thumbnails, with its No-Intro name), or why there's none
std::string ArtCredit(const Frontend::LibraryEntry& entry, bool libretro);

}
