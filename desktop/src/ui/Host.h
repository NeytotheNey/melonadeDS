// What the menus ask of the frontend; called on the UI thread, starts and stops are queued.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "picojson/picojson.h"
#include "SaveSlots.h"
#include "layout/LayoutEditing.h"

namespace Frontend { class Settings; class Input; class Library; class MetadataSync; class Layouts; class Backgrounds; class LuaSession; class Achievements; class BadgeCache; }

namespace Ui
{

struct Host
{
    Frontend::Settings* Settings = nullptr;
    // the input mapping: the menus' controller buttons by each pad's face layout, and the bindings the setup screen changes
    Frontend::Input* Input = nullptr;
    // the game library: its list, its scan and its folders (rom_search_dirs, changed through ChangeSetting)
    Frontend::Library* Library = nullptr;
    // the metadata and art sync (its status, the key test, Refresh metadata, Clear downloaded art)
    Frontend::MetadataSync* Metadata = nullptr;
    // Saves or removes the RA Web API key; false if it could not be stored (used for the run only).
    std::function<bool(const std::string& key)> SaveRaKey;
    std::function<void()> RemoveRaKey;
    // where the key in use came from: "" none, "saved", "command line" (--ra-web-api-key, for the run only)
    std::function<std::string()> RaKeySource;
    // a hidden (scripted) run: no file dialog
    bool Hidden = false;
    // the game session's Lua scripts (the pause menu's Mods), and the scripts' saved data (a game's settings show its size and clear it)
    Frontend::LuaSession* Lua = nullptr;

    // RetroAchievements (Settings > Achievements: the login and its settings); IsEnabled() is false with --no-ra
    Frontend::Achievements* Achievements = nullptr;
    // its badges and game icons on disk (the popups, the indicators and the achievement list); null with --no-ra
    Frontend::BadgeCache* Badges = nullptr;
    // the running game's session is hardcore (no state loads, no Lua), and a game started now would be (the game settings' Lua section)
    std::function<bool()> HardcoreSession;
    std::function<bool()> HardcoreAtNextStart;

    std::function<bool()> GameRunning;
    // the game's name (its ROM's file name without the extension) and "Compute 4x"
    std::function<std::string()> GameTitle;
    std::function<std::string()> RendererStatus;
    // whether this PC can run the Vulkan renderer, nothing until the check the first call starts is done
    std::function<std::optional<bool>()> IsVulkanSupported;

    std::function<void()> Reset;
    // the savestate slots of the game; a save or load runs on the emulator thread and [done] comes back on the UI thread
    std::function<std::vector<Frontend::SaveSlots::Slot>()> ListSlots;
    std::function<std::string()> SlotFileNames;
    std::function<void(int slot, std::function<void(bool ok)> done)> SaveSlot;
    std::function<void(int slot, std::function<void(bool ok)> done)> LoadSlot;
    // the slot's state and screenshot deleted (to the recycle bin)
    std::function<bool(int slot)> DeleteSlot;

    // Queued game actions (stop, quit, open dialog, boot); BootRom is false with a toast while another game starts.
    std::function<void()> QuitToStart;
    std::function<void()> Quit;
    std::function<void()> OpenRom;
    std::function<bool(const std::string& path)> BootRom;

    // The layouts to pick from, the one in use, its source (run, game, global), and a pick while a game runs.
    Frontend::Layouts* Layouts = nullptr;
    Frontend::Backgrounds* Backgrounds = nullptr;
    std::function<std::string()> LayoutInUse;
    std::function<std::string()> LayoutSource;
    std::function<void(const std::string& id)> PickLayoutInGame;
    // Layout editor hooks: the window edited, the layout shown, the base for a new layout, and the reset after layouts.json changes.
    std::function<Frontend::LayoutEditTarget(int surface)> LayoutEditTarget;
    std::function<void(const std::optional<Frontend::LayoutPreview>&)> SetLayoutPreview;
    std::function<std::optional<Frontend::UILayout>(int surface)> ShownAsLayout;
    std::function<void()> LayoutsChanged;
    // Picks a background image or SVG through the file dialog, queued after the frame; [done] gets the file or nothing.
    std::function<void(std::function<void(const std::optional<std::string>& file)> done)> PickBackgroundFile;

    std::function<bool()> IsDetached;
    std::function<void(bool)> SetDetached;
    std::function<bool()> IsSwapped;
    std::function<void()> ToggleSwap;

    // Stores a setting and applies it at once where the game allows; false if it waits for the next game.
    std::function<bool(const std::string& key, const picojson::value& value)> ChangeSetting;
    // the Windows folder picker (UTF-8), starting in [start]; nothing when it was cancelled, or in a hidden run
    std::function<std::optional<std::string>(const std::string& start)> PickFolder;
    // the file dialog for a GBA ROM (a game's GBA slot), the same way
    std::function<std::optional<std::string>(const std::string& start)> PickGbaRom;
};

}
