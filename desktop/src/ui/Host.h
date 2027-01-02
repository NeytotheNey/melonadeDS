// What the menus ask of the frontend; called on the UI thread, starts and stops are queued.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "picojson/picojson.h"
#include "SaveBackups.h"
#include "SaveSlots.h"
#include "cheats/CheatModel.h"
#include "layout/LayoutEditing.h"

namespace Frontend { class Settings; class Input; class Library; class MetadataSync; class Layouts; class Backgrounds; class LuaSession; class Achievements; class BadgeCache; class Cheats; class Multiplayer; }

namespace Ui
{

// the game's top screen over its bottom one, or a GBA game's one, as rows of RGBA
struct GamePicture
{
    std::vector<unsigned char> Rgba;
    int Width = 0, Height = 0;
};

// The rewind window's states, oldest first, with the screens' picture of each as rows of BGRA.
struct RewindList
{
    struct State
    {
        int Frame = 0;
        std::vector<unsigned char> Bgra;
    };
    std::vector<State> States;
    // the game's frame now, and the pictures' size
    int CurrentFrame = 0, Width = 0, Height = 0;
};

// why a rewind, a state load or fast forward was refused
constexpr const char* NOT_WITH_OTHERS = "Not available during multiplayer or online play";

struct Host
{
    Frontend::Settings* Settings = nullptr;
    // the input mapping: the menus' controller buttons by each pad's face layout, and the bindings the setup screen changes
    Frontend::Input* Input = nullptr;
    // the running game's own microphone source, "" without one
    std::function<std::string()> GameMicSource;
    // the game library: its list, its scan and its folders (rom_search_dirs, changed through ChangeSetting)
    Frontend::Library* Library = nullptr;
    // the metadata and art sync (its status, the key test, Refresh metadata, Clear downloaded art)
    Frontend::MetadataSync* Metadata = nullptr;
    // The library may still ask in this run whether to download covers: not in hidden and --no-sync runs, and only once.
    bool MayAskForCovers = false;
    // Saves or removes the RA Web API key; false if it could not be stored (used for the run only).
    std::function<bool(const std::string& key)> SaveRaKey;
    std::function<void()> RemoveRaKey;
    // where the key in use came from: "" none, "saved", "command line" (--ra-web-api-key, for the run only)
    std::function<std::string()> RaKeySource;
    // a hidden (scripted) run: no file dialog
    bool Hidden = false;
    // a started game has its launch card (not in test runs, whose pictures would vary with it)
    bool HasLaunchCard = true;
    // the game session's Lua scripts (the pause menu's Mods), and the scripts' saved data (a game's settings show its size and clear it)
    Frontend::LuaSession* Lua = nullptr;

    // RetroAchievements (Settings > RetroAchievements: the login and its settings); IsEnabled() is false with --no-ra
    Frontend::Achievements* Achievements = nullptr;
    // its badges and game icons on disk (the popups, the indicators and the achievement list); null with --no-ra
    Frontend::BadgeCache* Badges = nullptr;
    // the running game's session is hardcore (no state loads, no Lua), and a game started now would be (the game settings' Mods tab)
    std::function<bool()> HardcoreSession;
    std::function<bool()> HardcoreAtNextStart;
    // the running game is in a multiplayer session or online: no rewind, state loads or fast forward
    std::function<bool()> PlayingWithOthers;
    // the running DS game's multiplayer session (the pause menu's Multiplayer)
    Frontend::Multiplayer* Play = nullptr;

    std::function<bool()> GameRunning;
    // the game running is a GBA one: one screen, and no layouts
    std::function<bool()> IsGba;
    // the game's name (its ROM's file name without the extension) and "Compute 4x", or "mGBA"
    std::function<std::string()> GameTitle;
    std::function<std::string()> RendererStatus;
    // whether this PC can run the Vulkan renderer, nothing until the check the first call starts is done
    std::function<std::optional<bool>()> IsVulkanSupported;

    // The game's last frame, 256 x 384 times up to 4 (a GBA game's 240 x 160), or an empty picture on failure; [done] comes in a later pass, when the asker may be gone
    std::function<void(std::function<void(GamePicture picture)> done)> CaptureGame;

    std::function<void()> Reset;
    // the savestate slots of the game; a save or load runs on the emulator thread and [done] comes back on the UI thread
    std::function<std::vector<Frontend::SaveSlots::Slot>()> ListSlots;
    std::function<std::string()> SlotFileNames;
    std::function<void(int slot, std::function<void(bool ok)> done)> SaveSlot;
    std::function<void(int slot, std::function<void(bool ok)> done)> LoadSlot;
    // the states to rewind to, and going back to the one of [frame]; [done] comes back on the UI thread, when the asker may be gone
    std::function<void(std::function<void(RewindList list)> done)> ListRewind;
    std::function<void(int frame, std::function<void(bool ok)> done)> LoadRewind;
    // the slot's state and screenshot deleted (to the recycle bin)
    std::function<bool(int slot)> DeleteSlot;

    // The save backups of the game at [romPath] and a restore, off the UI thread; [done] comes in a later pass, when the asker may be gone.
    std::function<void(const std::string& romPath, std::function<void(std::optional<std::vector<Frontend::SaveBackup>> backups)> done)> ListSaveBackups;
    std::function<void(const std::string& romPath, const std::string& name, std::function<void(Frontend::RestoreResult result)> done)> RestoreSaveBackup;

    // Queued game actions (stop, quit, open dialog, boot); BootRom is false with a toast while another game starts.
    std::function<void()> QuitToStart;
    std::function<void()> Quit;
    std::function<void()> OpenRom;
    std::function<bool(const std::string& path)> BootRom;
    // The player's own DS or DSi firmware without a game, queued too; a toast says why it can't start.
    std::function<void(bool isDsi)> BootFirmware;
    // the firmware runs, which has no save states, rewind or cheats
    std::function<bool()> IsFirmware;
    // a game BootRom started isn't there yet; false again once it is, failed or was cancelled
    std::function<bool()> IsBooting;

    // The layouts to pick from, the one in use, its source (run, game, global), and a pick while a game runs.
    Frontend::Layouts* Layouts = nullptr;
    Frontend::Backgrounds* Backgrounds = nullptr;
    std::function<std::string()> LayoutInUse;
    std::function<std::string()> LayoutSource;
    std::function<void(const std::string& id)> PickLayoutInGame;
    // The running game's key mapping (a profile's id, empty for Default), none for the firmware; a pick plays once the menus close, false when it isn't stored.
    std::function<std::optional<std::string>()> GameKeyMapping;
    std::function<bool(const std::string& id)> PickGameKeyMapping;
    // the running game's key mapping is --rom-config's, so a pick holds for the run and isn't stored
    std::function<bool()> IsKeyMappingOfRun;
    // Layout editor hooks: the window edited, the layout shown, the base for a new layout, and the reset after layouts.json changes.
    std::function<Frontend::LayoutEditTarget(int surface)> LayoutEditTarget;
    std::function<void(const std::optional<Frontend::LayoutPreview>&)> SetLayoutPreview;
    std::function<std::optional<Frontend::UILayout>(int surface)> ShownAsLayout;
    std::function<void()> LayoutsChanged;
    // Picks a background image or SVG as PickFolder does, queued after the frame.
    std::function<void(std::function<void(const std::string& file)> picked)> PickBackgroundFile;

    std::function<bool()> IsDetached;
    std::function<void(bool)> SetDetached;
    // the main window's
    std::function<bool()> IsFullscreen;
    std::function<void()> ToggleFullscreen;
    std::function<bool()> IsSwapped;
    std::function<void()> ToggleSwap;

    // Stores a setting and applies it at once where the game allows; false if it waits for the next game.
    std::function<bool(const std::string& key, const picojson::value& value)> ChangeSetting;
    // A folder (UTF-8) from the system's dialog, before this returns, or from the file browser screen, later; [picked] isn't called without one.
    std::function<void(const std::string& start, std::function<void(const std::string& path)> picked)> PickFolder;
    // a GBA ROM (a game's GBA slot), the same way, starting next to the [current] one
    std::function<void(const std::string& current, std::function<void(const std::string& path)> picked)> PickGbaRom;

    // the cheat database, the running game as it knows it (none without one), and a file to import (a database, or a GBA game's cheat file), picked as a folder is
    Frontend::Cheats* Cheats = nullptr;
    std::function<std::optional<Frontend::CheatRom>()> CheatRom;
    std::function<void(bool isGba, std::function<void(const std::string& path)> picked)> PickCheatFile;
};

}
