// A game's own settings, stored in rom_config by RA hash (path if none); only non-default fields.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lua/LuaScriptFolderSync.h"

namespace Frontend
{

struct RomConfig
{
    enum class Console { Default, Ds, Dsi };
    enum class GbaSlot { None, GbaRom, RumblePak, MemoryExpansion, MotionPakHomebrew, MotionPakRetail };
    // Default: the mic_source setting's
    enum class MicSource { Default, None, Blow, Device };

    Console ConsoleType = Console::Default;
    // DS mode only: the emulated ARM9 at twice its clock (NDS::DoubleARM9Clock)
    bool DoubleArm9Clock = false;
    MicSource Mic = MicSource::Default;
    // the name the library shows instead of the banner's title ("ROM display name" in the app); empty: the banner's
    std::string CustomName;
    GbaSlot Gba = GbaSlot::None;
    // GBA ROM for GbaSlot::GbaRom (UTF-8), kept while another slot is chosen; save is next to it.
    std::string GbaRomPath;
    // The game's own layout id; empty or missing uses the global layout.
    std::string LayoutId;
    // The game's own key mapping, a MappingSet's id; empty or missing plays with Default.
    std::string ControllerProfileId;
    // The app's RomModsConfig widescreen fields.
    std::optional<int> WideViewWidth;
    // Widescreen switched off for this game, whatever the widescreen_default setting is.
    bool WideOff = false;
    bool WideCamera = false;
    std::optional<int> WideCameraMaxWidth;
    bool WideCameraReturnToCenter = true;
    std::optional<float> WideCameraZoom;
    bool WideCameraZoomOnText = true;
    // EXPAND, for a GBA game the core knows; its camera has the fields above, apart from the widest view
    bool GbaExpand = false;
    // The app's RomModsConfig Lua fields: script folder and the scripts found in it.
    std::string LuaScriptFolder;
    std::vector<RomLuaScript> LuaScripts;

    // RomModsConfig.validWideCameraZoom: the remembered zoom if it's a usable one (the camera clamps it to the game's range), otherwise 1
    float ValidWideCameraZoom() const;

    bool IsDefault() const { return *this == RomConfig(); }
    bool operator==(const RomConfig& o) const
    {
        return ConsoleType == o.ConsoleType && DoubleArm9Clock == o.DoubleArm9Clock && Mic == o.Mic && CustomName == o.CustomName && Gba == o.Gba && GbaRomPath == o.GbaRomPath
            && LayoutId == o.LayoutId && ControllerProfileId == o.ControllerProfileId && WideViewWidth == o.WideViewWidth
            && WideOff == o.WideOff && WideCamera == o.WideCamera
            && WideCameraMaxWidth == o.WideCameraMaxWidth && WideCameraReturnToCenter == o.WideCameraReturnToCenter
            && WideCameraZoom == o.WideCameraZoom && WideCameraZoomOnText == o.WideCameraZoomOnText && GbaExpand == o.GbaExpand
            && LuaScriptFolder == o.LuaScriptFolder && LuaScripts == o.LuaScripts;
    }
    bool operator!=(const RomConfig& o) const { return !(*this == o); }

    // the rows to store (key, value), the defaults left out
    std::map<std::string, std::string> ToFields() const;
    // from the stored rows; keys it doesn't know are skipped
    static RomConfig FromFields(const std::map<std::string, std::string>& fields);
    // the keys ToFields can write, which a store replaces (other keys stay)
    static const std::vector<std::string>& Keys();

    // --rom-config KEY=VALUE; false with [error] for an unknown key or value.
    bool Apply(const std::string& key, const std::string& value, std::string& error);

    // for the menus and the log
    static const char* ConsoleName(Console c);
    static const char* GbaSlotName(GbaSlot s);
    static const char* MicSourceName(MicSource s);
    // the fields that differ from the default, for the log: "console DSi, GBA slot Rumble Pak" ("defaults" when none)
    std::string Describe() const;
};

}
