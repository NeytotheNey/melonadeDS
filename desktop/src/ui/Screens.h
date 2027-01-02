// The screens, one file each
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Library.h"
#include "Screen.h"

namespace Frontend { struct CheatRom; struct LuaScriptStatus; }

namespace Ui
{

class App;
struct Host;

// What the library opens by itself after its scan (--open library/...).
enum class LibraryOpen { None, Details, Settings, SettingsMods };
// the game library, the home screen when no game runs
std::unique_ptr<Screen> MakeLibraryScreen(LibraryOpen open = LibraryOpen::None);
// a game's details, with Play and its settings
std::unique_ptr<Screen> MakeGameDetailsScreen(const Frontend::LibraryEntry& entry);
// A game's own settings, stored by RA hash; [atMods] opens the Mods tab.
std::unique_ptr<Screen> MakeGameSettingsScreen(const Frontend::LibraryEntry& entry, bool atMods = false);
// the save backups of the game at [romPath], to restore one
std::unique_ptr<Screen> MakeSaveBackupsScreen(const std::string& romPath);
// the box over the menus while [name], a zip or 7z, is unpacked to be played; [cancel] has to close it, as does whoever opened it once it's done
constexpr const char* UNPACKING_ID = "unpacking";
std::unique_ptr<Screen> MakeUnpackingScreen(const std::string& name, std::function<void()> cancel);
std::unique_ptr<Screen> MakePauseScreen();
// The question before stopping or quitting with an unsent unlock: Keep playing or Stop anyway.
std::unique_ptr<Screen> MakePendingUnlocksQuestion(std::function<void()> stop);
// the pause menu's Mods: the session's scripts, each with a switch for this session only and its Options (ui/ModsScreen.cpp)
std::unique_ptr<Screen> MakeModsScreen();
// The pause menu's Multiplayer: hosting, joining and the session's players; only while a DS game runs.
std::unique_ptr<Screen> MakeMultiplayerScreen(App& app);
// The pause menu's Achievements by set and progress; shown while HasAchievementList.
std::unique_ptr<Screen> MakeAchievementsScreen();
// the running game's RetroAchievements session has its game loaded, with achievements
bool HasAchievementList(Host& host);
// a script's options over the pause menu: saved to the game's settings and the script restarted with them, or cancelled
std::unique_ptr<Screen> MakeLuaOptionsScreen(const Frontend::LuaScriptStatus& script);
// The cheats (ui/CheatsScreen.cpp): the running game's folders from the pause menu, or every game that has some.
std::unique_ptr<Screen> MakeGameCheatsScreen(const Frontend::CheatRom& rom);
std::unique_ptr<Screen> MakeCheatGamesScreen();
// Settings > Cheats: picks a database file and imports it, or shows the import that runs; and deletes what was imported, once asked
void ImportCheats(App& app);
void AskDeleteImportedCheats(App& app);
// the pause menu on its States tab, to save or to load
std::unique_ptr<Screen> MakeStatesScreen(bool save);
// the running game's rewind states over it, at the edge rewind_window_position names; one goes back to it, and leaving goes on with the game
std::unique_ptr<Screen> MakeRewindScreen();
// the settings, on the page [openName] opens (SettingsPages.cpp), or on their menu
std::unique_ptr<Screen> MakeSettingsScreen(const std::string& openName = "");
// Settings > Performance's Performance overlay (--open settings/performance/overlay)
std::unique_ptr<Screen> MakePerformanceOverlayScreen();
// Settings > BIOS and firmware's Internal firmware settings (--open settings/emulation/firmware)
std::unique_ptr<Screen> MakeFirmwareScreen();
// Settings > RetroAchievements' login (--open settings/achievements/login): the user name and password, and Log in
std::unique_ptr<Screen> MakeRaLoginScreen();
// The bindings of each device (input setup) in the profile [setId], a MappingSet's id, or in Default without one.
std::unique_ptr<Screen> MakeInputScreen(const std::string& setId = "");
// The key mapping profiles: to edit them, or to pick a game's own, which while it runs plays once the menus close.
enum class KeyProfilesFor { Settings, Game, InGame };
std::unique_ptr<Screen> MakeKeyProfilesScreen(KeyProfilesFor mode, const Frontend::LibraryEntry* entry = nullptr);
// what a game's row says when its profile was deleted
constexpr const char* GONE_KEY_PROFILE = "A profile that's gone (Default plays)";
// a text field and the on-screen keyboard, for tests (--open keyboard)
std::unique_ptr<Screen> MakeKeyboardTestScreen();
// The layouts: global, a game's own, or one picked while the game runs.
enum class LayoutsFor { Global, Game, InGame };
std::unique_ptr<Screen> MakeLayoutsScreen(LayoutsFor mode, const Frontend::LibraryEntry* entry = nullptr);
// The layout editor: a custom layout by id, a new one, or the one in use (built-ins start a new layout).
struct LayoutEditorOpen
{
    enum class What { Layout, New, InUse } Kind = What::New;
    std::string Id;
};
// false, with a toast, over a GBA game, whose one screen it would hide
bool OpenLayoutEditor(App& app, const LayoutEditorOpen& open);
// The in-app file browser, from [start] (home when it's gone); without [extensions] it picks a folder. [picked] isn't called when it's left.
std::unique_ptr<Screen> MakeFileBrowserScreen(const std::string& title, const std::vector<std::string>& extensions, const std::string& start,
    std::function<void(const std::string& path)> picked);
// A card with a title, [body] and [rows]; a chosen row pops the card first. [id] is its log name.
std::unique_ptr<Screen> MakePanelScreen(const std::string& id, const std::string& title, const std::string& body,
    std::function<void(App&)> rows);
// Says that [folder], the profile, can't be written to and what that loses (id "read-only").
std::unique_ptr<Screen> MakeReadOnlyScreen(const std::string& folder);
// The question before a game ends whose save [file] can't be written: another try, or leaving without it; Back goes on with a game that still runs.
constexpr const char* SAVE_FAILED_ID = "save-failed";
std::unique_ptr<Screen> MakeSaveFailedScreen(const std::string& file, std::function<void()> tryAgain, std::function<void()> leave);

}
