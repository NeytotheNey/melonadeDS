// A game's own settings, PLAY over the tabs Config and Mods (the app's romdetails); changes go to library.db at once and apply at the next boot.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "imgui_internal.h"
#include "GbaWideView.h"
#include "Input.h"
#include "Library.h"
#include "LibraryCards.h"
#include "LuaOptionControls.h"
#include "RomFile.h"
#include "Screens.h"
#include "Settings.h"
#include "SettingsRows.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "camera/WidescreenLaunch.h"
#include "layout/LayoutEditing.h"
#include "layout/LayoutGeometry.h"
#include "layout/Layouts.h"
#include "lua/LuaScriptDataStore.h"
#include "lua/LuaScriptFolderSync.h"
#include "lua/LuaScriptStorage.h"
#include "lua/LuaSession.h"

namespace Ui
{

namespace
{

using Frontend::LibraryEntry;
using Frontend::RomConfig;

const RomConfig::Console kConsoles[] = {RomConfig::Console::Default, RomConfig::Console::Ds, RomConfig::Console::Dsi};
const RomConfig::MicSource kMicSources[] = {RomConfig::MicSource::Default, RomConfig::MicSource::None, RomConfig::MicSource::Blow,
    RomConfig::MicSource::Device};
const RomConfig::GbaSlot kSlots[] = {RomConfig::GbaSlot::None, RomConfig::GbaSlot::GbaRom, RomConfig::GbaSlot::RumblePak,
    RomConfig::GbaSlot::MemoryExpansion, RomConfig::GbaSlot::MotionPakHomebrew, RomConfig::GbaSlot::MotionPakRetail};
// RomModsConfig.WIDE_CAMERA_MAX_WIDTHS: the camera's widest views to pick from
const int kCameraMaxWidths[] = {426, 448, 512, 640, Frontend::MAX_WIDE_VIEW_WIDTH};
// WidescreenAspect.DEFAULT
constexpr const char* kDefaultAspect = "16:9";

enum { CONFIG_TAB, MODS_TAB, TAB_COUNT };
// longer rows would leave a value far from its title
constexpr float PAGE_WIDTH = 860;
constexpr float WIDE_MIN_WIDTH = 520;
constexpr float LOW_MAX_HEIGHT = 560;
constexpr float ART_WIDTH = 60;
constexpr float HEADER_ROW_HEIGHT = 67;
constexpr float PLAY_WIDTH = 160;

// WidescreenAspect.fromViewWidth: the ratio whose width is closest to [viewWidth], as an index into WidescreenAspectKeys
int AspectIndexOf(int viewWidth)
{
    const std::vector<std::string>& keys = Frontend::WidescreenAspectKeys();
    int best = 0;
    for (int i = 1; i < (int)keys.size(); i++)
    {
        if (std::abs(Frontend::WidescreenViewWidth(keys[i]) - viewWidth) < std::abs(Frontend::WidescreenViewWidth(keys[best]) - viewWidth))
            best = i;
    }
    return best;
}

class GameSettingsScreen : public Screen
{
public:
    GameSettingsScreen(const LibraryEntry& entry, bool atMods)
        : Entry(entry), IsGba(entry.System == Frontend::RomSystem::Gba), TabIndex(atMods ? MODS_TAB : CONFIG_TAB),
          Start(TabIndex == MODS_TAB ? FocusStart::ScriptFolder : FocusStart::Play)
    {
    }
    // (the future waits for its thread)
    ~GameSettingsScreen() override { IsClosing = true; }

    const char* Id() const override { return "library/game-settings"; }
    bool ShowsCovered() const override { return true; }
    // while the game is unpacked and started
    bool IsWaiting() const override { return IsStarting; }
    bool Back(App&) override { return IsStarting; }
    void MenuButton(App& app) override { Play(app); }
    void Tab(App&, int direction) override { SelectTab(TabIndex + direction); }

    void Clear(App& app) override
    {
        // X: the display name back to the banner's, the GBA ROM unset
        RomConfig c = Current(app);
        if (FocusedRow == "name" && !c.CustomName.empty())
        {
            c.CustomName.clear();
            Store(app, c);
            app.Toast(!IsGba ? "The banner's title again" : HasRaTitle() ? "RetroAchievements' title again" : "The file name again");
        }
        else if (FocusedRow == "gbarom" && !c.GbaRomPath.empty())
        {
            c.GbaRomPath.clear();
            Store(app, c);
        }
    }

    void Draw(App& app) override
    {
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        RomConfig config = Current(app);
        StoreTypedName(app, config);
        // cancelled in the box over it
        IsStarting = IsStarting && app.GetHost().IsBooting();
        // opened, back on top or on another tab: the focus is about to move
        if (WantFocus)
            IgnoreHeldSideways();
        // the press that opened this from the library may still be held, and doesn't start the game
        IsArmed = IsArmed || !IsConfirmHeld();

        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(PAGE_WIDTH)), x = Snap(app, win.x + (size.x - width) / 2);
        float gap = app.Px(size.y < app.Px(LOW_MAX_HEIGHT) ? 8 : 12);
        LibraryEntry shown = Entry;
        shown.Config = config;
        float y = DrawHeader(app, shown, ImVec2(x, win.y + app.Px(16)), width, gap) + gap;
        bool isWide = size.x >= app.Px(WIDE_MIN_WIDTH);
        if (float warning = SaveClashAt(app, Entry, ImVec2(x, y), width, app.Px(LOW_MAX_HEIGHT)); warning > 0)
            y += warning + gap;
        int clicked = TabRow(app, ImVec2(x, y), width, {{isWide ? "Configuration" : "Config", ""}, {"Mods", ""}}, TabIndex);
        if (clicked >= 0)
            SelectTab(clicked);
        y += app.Px(44) + gap;

        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        // a scroll position for each tab
        ImGui::BeginChild(TabIndex == CONFIG_TAB ? "##config" : "##mods", ImVec2(width, win.y + size.y - FooterHeight(app) - app.Px(10) - y),
            ImGuiChildFlags_NavFlattened);
        FocusedRow.clear();
        IsAdjustFocused = false;
        if (TabIndex == CONFIG_TAB)
            DrawConfig(app, config);
        else
        {
            // WideMelon is for DS games, EXPAND for the GBA games it knows
            if (!IsGba)
                DrawWidescreen(app, config);
            else if (HasExpand())
                DrawExpand(app, config);
            DrawLuaScripts(app);
        }
        ImGui::Dummy(ImVec2(1, app.Px(12)));
        ImGui::EndChild();
        ImGui::PopStyleVar();
        DrawHints(app, isWide, (FocusedRow == "name" && !config.CustomName.empty()) || (FocusedRow == "gbarom" && !config.GbaRomPath.empty()));
    }

private:
    enum class FocusStart { Play, FirstRow, ScriptFolder };

    void SelectTab(int tab)
    {
        if (tab < 0 || tab >= TAB_COUNT || tab == TabIndex || IsStarting)
            return;
        TabIndex = tab;
        FocusFrom(FocusStart::FirstRow);
        printf("ui: library/game-settings tab %s\n", tab == MODS_TAB ? "mods" : "config");
        fflush(stdout);
    }

    void FocusFrom(FocusStart start)
    {
        Start = start;
        WantFocus = true;
        FocusId = 0;
    }

    static bool IsConfirmHeld()
    {
        for (ImGuiKey key : {ImGuiKey_GamepadFaceDown, ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space})
        {
            if (ImGui::IsKeyDown(key))
                return true;
        }
        return ImGui::IsMouseDown(ImGuiMouseButton_Left);
    }

    void Play(App& app)
    {
        Host& host = app.GetHost();
        if (IsStarting || !host.BootRom)
            return;
        printf("ui: play %s\n", Entry.Path.c_str());
        fflush(stdout);
        // (refused while another game is starting)
        IsStarting = host.BootRom(Entry.Path);
    }

    // the display name typed on the keyboard, stored once it closes (blank: the banner's again, as in the app)
    void StoreTypedName(App& app, RomConfig& config)
    {
        if (!EditingName || app.KeyboardOpen())
            return;
        EditingName = false;
        std::string name = NameBuffer;
        while (!name.empty() && name.back() == ' ')
            name.pop_back();
        while (!name.empty() && name.front() == ' ')
            name.erase(name.begin());
        if (name == BannerName())
            name.clear();
        if (name != config.CustomName)
        {
            config.CustomName = name;
            Store(app, config);
        }
    }

    // the back box, the game and PLAY, which is under them in a narrow window; returns the bottom
    float DrawHeader(App& app, const LibraryEntry& shown, ImVec2 pos, float width, float gap)
    {
        const TerminalColors& c = app.Terminal();
        bool isWide = ImGui::GetWindowSize().x >= app.Px(WIDE_MIN_WIDTH);
        float space = app.Px(14), box = app.Px(44), x = pos.x + box + space, right = pos.x + width;
        float textX = x + app.Px(ART_WIDTH) + space, textWidth = right - textX - (isWide ? app.Px(PLAY_WIDTH) + space : 0);
        std::vector<BigLine> titles = WrapBig(app, shown.Name(), BIG_TITLE, textWidth, 2);
        float line = BigLineHeight(titles[0]), small = FontPx(app, app.Mono, MONO_12), texts = titles.size() * line + small;
        float height = std::max(app.Px(HEADER_ROW_HEIGHT), texts), middle = pos.y + height / 2;

        ImGui::SetCursorScreenPos(ImVec2(pos.x, middle - box / 2));
        BoxButtonSpec back;
        back.Text = ARROW_BACK;
        back.Compact = true;
        // for the mouse only, since a controller has B
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        bool isBack = BoxButton(app, "##back", back);
        ImGui::PopItemFlag();
        if (isBack && !IsStarting)
            app.Pop();

        ImVec2 art(x, middle - app.Px(HEADER_ROW_HEIGHT) / 2);
        GameThumbnail(app, Crests, shown, art, ImVec2(art.x + app.Px(ART_WIDTH), art.y + app.Px(HEADER_ROW_HEIGHT)), 4);
        float y = middle - texts / 2;
        for (const BigLine& title : titles)
        {
            BigAt(app, title, ImVec2(textX, y + BigLineTop(title)), c.Ink);
            y += line;
        }
        TextAt(app, app.Mono, MONO_12, ImVec2(textX, y), c.Dim, Ellipsize(app, app.Mono, MONO_12, Entry.FileName, textWidth).c_str());

        float bottom = pos.y + height;
        ImVec2 play(isWide ? right - app.Px(PLAY_WIDTH) : pos.x, isWide ? middle - app.Px(HEADER_ROW_HEIGHT) / 2 : bottom + gap);
        DrawPlay(app, play, isWide ? app.Px(PLAY_WIDTH) : width);
        return isWide ? bottom : play.y + app.Px(HEADER_ROW_HEIGHT);
    }

    void DrawPlay(App& app, ImVec2 pos, float width)
    {
        Frontend::Library* library = app.GetHost().Library;
        bool isUnpacking = IsStarting && library && library->GetProgress().Preparing;
        const char* label = isUnpacking ? "Unpacking\xe2\x80\xa6" : IsStarting ? "Starting\xe2\x80\xa6" : "Play";
        ImGui::SetCursorScreenPos(pos);
        if (!PlayButton(app, "##play", label, width, HEADER_ROW_HEIGHT, HEADER_ROW_HEIGHT, Start == FocusStart::Play))
            return;
        if (IsArmed)
            Play(app);
        else
            printf("ui: play ignored (the press began on the library)\n");
    }

    void DrawHints(App& app, bool isWide, bool canClear)
    {
        ImU32 ground = app.Terminal().Ground;
        if (isWide)
            FooterHints(app, {{"X|Del", "Clear", canClear}, {"\xe2\x80\xb9 \xe2\x80\xba", "Adjust", IsAdjustFocused}, {"L/R|Q/W", "Tab"},
                {"START|M", "Play"}, {"A|Enter", "Select"}, {"B|Esc", "Back"}}, ground);
        else
            FooterHints(app, {{"X|Del", "Clear", canClear}, {"L/R|Q/W", "Tab"}, {"A|Enter", "Select"}, {"B|Esc", "Back"}}, ground);
    }

    void DrawConfig(App& app, RomConfig config)
    {
        std::string name = config.CustomName.empty() ? BannerName() + (!IsGba ? "  (from the banner)" : HasRaTitle() ? "  (from RetroAchievements)" : "  (from the file name)") : config.CustomName;
        if (DetailRow(app, "##name", 0, "Display name", name.c_str(), Start == FocusStart::FirstRow))
        {
            NameBuffer = config.CustomName.empty() ? BannerName() : config.CustomName;
            EditingName = true;
            app.OpenKeyboard(&NameBuffer, "Display name", 60);
        }
        Track("name");
        if (!IsGba)
        {
            DrawConsole(app, config);
            DrawDoubleArm9Clock(app, config);
            DrawLayout(app, config);
        }
        DrawKeyMapping(app, config);
        if (!IsGba)
        {
            DrawMicSource(app, config);
            DrawGbaSlot(app, config);
        }
        if (DetailRow(app, "##savebackups", 0, "Save backups", "Your save is copied when a game starts and when you load a save state, if those are "
                "on in Settings > Saves and rewind. Unchanged saves aren't copied again."))
            app.Push(MakeSaveBackupsScreen(Entry.Path));
        Track("savebackups");
        if (DangerRow(app, "##reset", "Reset to defaults", config.IsDefault() ? "Nothing changed" : IsGba ? "This game's display name, key mapping and mods" : "This game's configuration and mods", "Reset",
                false, !config.IsDefault()))
        {
            Store(app, RomConfig());
            app.Toast("Back to the defaults");
            FocusFrom(FocusStart::FirstRow);
        }
        Track("reset");
    }

    // Default: the Console setting's
    static bool IsDsiDefault(App& app)
    {
        Host& host = app.GetHost();
        return host.Settings && host.Settings->GetString("console_type", "ds") == "dsi";
    }

    bool BootsAsDsi(App& app, const RomConfig& config) const
    {
        return Entry.DsiWare || config.ConsoleType == RomConfig::Console::Dsi || (config.ConsoleType == RomConfig::Console::Default && IsDsiDefault(app));
    }

    void DrawConsole(App& app, RomConfig& config)
    {
        // a DSiWare title only boots as a DSi
        if (Entry.DsiWare)
        {
            SelectorRow(app, "##console", "Boot system", nullptr, {"DSi (DSiWare)"}, 0, false, false, false);
            return;
        }
        bool isDsiDefault = IsDsiDefault(app);
        std::vector<std::string> names;
        for (RomConfig::Console console : kConsoles)
            names.push_back(console == RomConfig::Console::Default ? isDsiDefault ? "Default (DSi)" : "Default (DS)" : RomConfig::ConsoleName(console));
        int picked = SelectorRow(app, "##console", "Boot system", BootsAsDsi(app, config) ? "DSi needs its BIOS, firmware and NAND (Settings > BIOS and firmware)"
            : "Applies when the game starts", names, IndexOf(kConsoles, config.ConsoleType));
        Track("console", true);
        if (picked >= 0)
        {
            config.ConsoleType = kConsoles[picked];
            Store(app, config);
        }
    }

    void DrawDoubleArm9Clock(App& app, RomConfig& config)
    {
        // a DSi sets its own ARM9 clock
        if (ToggleRow(app, "##doublearm9clock", 0, "Double CPU speed", "For games that slow down in certain moments. Uses more power.", config.DoubleArm9Clock, false,
                !BootsAsDsi(app, config)))
        {
            config.DoubleArm9Clock = !config.DoubleArm9Clock;
            Store(app, config);
        }
        Track("doublearm9clock");
    }

    void DrawLayout(App& app, const RomConfig& config)
    {
        // the app's per-game layout (RomConfig.layoutId), "Use global layout" by default
        Host& host = app.GetHost();
        std::string detail = "Use global layout";
        if (!config.LayoutId.empty())
        {
            const Frontend::LayoutChoice* c = host.Layouts ? host.Layouts->Find(config.LayoutId) : nullptr;
            detail = c ? c->DisplayName : "A layout that's gone (the global one shows)";
        }
        if (DetailRow(app, "##layout", 0, "Layout", detail.c_str()))
            app.Push(MakeLayoutsScreen(LayoutsFor::Game, &Entry));
        Track("layout");
    }

    void DrawKeyMapping(App& app, const RomConfig& config)
    {
        const Frontend::Input* input = app.GetHost().Input;
        std::string detail = "Default";
        if (!config.ControllerProfileId.empty())
        {
            const Frontend::MappingSet* set = input ? input->FindSet(config.ControllerProfileId) : nullptr;
            detail = set ? set->Name : GONE_KEY_PROFILE;
        }
        if (DetailRow(app, "##keymapping", 0, "Key mapping", detail.c_str()))
            app.Push(MakeKeyProfilesScreen(KeyProfilesFor::Game, &Entry));
        Track("keymapping");
    }

    void DrawMicSource(App& app, RomConfig& config)
    {
        // Default: the setting's, which it says
        Host& host = app.GetHost();
        std::string stored = host.Settings ? host.Settings->GetString("mic_source", "none") : "none";
        RomConfig::MicSource global = stored == "blow" ? RomConfig::MicSource::Blow : stored == "device" ? RomConfig::MicSource::Device
            : RomConfig::MicSource::None;
        std::vector<std::string> names;
        for (RomConfig::MicSource source : kMicSources)
            names.push_back(source == RomConfig::MicSource::Default ? std::string("Default (") + RomConfig::MicSourceName(global) + ")"
                : RomConfig::MicSourceName(source));
        int picked = SelectorRow(app, "##mic", "Microphone source", "Applies when the game starts", names, IndexOf(kMicSources, config.Mic));
        Track("mic", true);
        if (picked >= 0)
        {
            config.Mic = kMicSources[picked];
            Store(app, config);
        }
    }

    void DrawGbaSlot(App& app, RomConfig& config)
    {
        std::vector<std::string> names;
        for (RomConfig::GbaSlot slot : kSlots)
            names.push_back(RomConfig::GbaSlotName(slot));
        bool isMotionPak = config.Gba == RomConfig::GbaSlot::MotionPakHomebrew || config.Gba == RomConfig::GbaSlot::MotionPakRetail;
        int picked = SelectorRow(app, "##gbaslot", "GBA slot", config.Gba == RomConfig::GbaSlot::RumblePak
            ? "For games that rumble. Applies when the game starts" : isMotionPak
            ? "Moves with a controller's motion sensors, or a handheld's own. Applies when the game starts" : "Applies when the game starts", names,
            IndexOf(kSlots, config.Gba));
        Track("gbaslot", true);
        if (picked >= 0)
        {
            config.Gba = kSlots[picked];
            Store(app, config);
        }
        if (config.Gba != RomConfig::GbaSlot::GbaRom)
            return;
        std::string detail = config.GbaRomPath.empty() ? std::string("Not set: a .gba file (its save is next to it)") : config.GbaRomPath;
        bool isPressed = DetailRow(app, "##gbarom", 0, "GBA ROM", detail.c_str());
        Track("gbarom");
        if (!isPressed)
            return;
        Host& host = app.GetHost();
        if (host.Hidden || !host.PickGbaRom)
            app.Toast("The file dialog doesn't open in a hidden run");
        else
            host.PickGbaRom(config.GbaRomPath, [this, ui = &app](const std::string& picked)
            {
                RomConfig changed = Current(*ui);
                changed.GbaRomPath = picked;
                Store(*ui, changed);
            });
    }

    // Widescreen rows in RomModsUi order; the width is kept with the software renderer.
    void DrawWidescreen(App& app, RomConfig config)
    {
        Host& host = app.GetHost();
        SectionLabel(app, "Widescreen");
        if (host.Settings && host.Settings->GetString("video_renderer", "compute") == "software")
            NoteText(app, "Needs the OpenGL, Compute or Vulkan renderer. With the software renderer the game shows at its normal width.");
        std::string defaultAspect = host.Settings ? host.Settings->GetString("widescreen_default", "off") : "off";
        std::optional<int> wideViewWidth = Frontend::EffectiveWideViewWidth(config.WideOff, config.WideViewWidth, defaultAspect);
        if (ToggleRow(app, "##wide", 0, "Use widescreen", "Widens the 3D view; 2D, menus and touch stay the same. Applies "
                "when the game starts", wideViewWidth.has_value(), Start == FocusStart::FirstRow))
        {
            // switched off is stored too, or the widescreen default would have it on again
            config.WideOff = wideViewWidth.has_value();
            int onWidth = Frontend::WidescreenViewWidth(defaultAspect);
            config.WideViewWidth = wideViewWidth ? std::nullopt : std::optional<int>(onWidth > 0 ? onWidth : Frontend::WidescreenViewWidth(kDefaultAspect));
            Store(app, config);
        }
        Track("wide");
        if (!wideViewWidth)
            return;

        const std::vector<std::string>& aspects = Frontend::WidescreenAspectKeys();
        int picked = SelectorRow(app, "##wideaspect", "Aspect ratio", nullptr, aspects, AspectIndexOf(*wideViewWidth));
        Track("wideaspect", true);
        if (picked >= 0)
        {
            config.WideOff = false;
            config.WideViewWidth = Frontend::WidescreenViewWidth(aspects[picked]);
            Store(app, config);
        }

        DrawCamera(app, config, "Look around with the right stick, zoom out with the zoom hotkey, or drag and scroll the top screen. Applies when the game starts");
        if (!config.WideCamera)
            return;
        DrawCameraMaxWidth(app, config, *wideViewWidth);
        DrawCameraMoves(app, config, "Pok\xc3\xa9mon Platinum, HG/SS and Gen 5 zoom back in for text boxes; battles and menus always do");
    }

    // Whether EXPAND knows this game: by the metadata sync's CRC32, or one read here while the tab shows, which never downloads an online-only file
    bool HasExpand()
    {
        if (Expand)
            return *Expand;
        if (!Entry.Crc32.empty())
            Expand = MelonDSAndroid::GbaWideView::isKnown((uint32_t)strtoul(Entry.Crc32.c_str(), nullptr, 16));
        else if (Entry.State != LibraryEntry::kRead)
            return false;
        else if (!RomCrc32.valid())
            RomCrc32 = std::async(std::launch::async, [this, path = Frontend::PathFromUtf8(Entry.Path)] { return Frontend::ReadRomCrc32(path, IsClosing); });
        else if (RomCrc32.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            std::optional<uint32_t> crc = RomCrc32.get();
            Expand = crc && MelonDSAndroid::GbaWideView::isKnown(*crc);
        }
        return Expand.value_or(false);
    }

    void DrawExpand(App& app, RomConfig config)
    {
        SectionLabel(app, "Widescreen");
        if (ToggleRow(app, "##expand", 0, "EXPAND", "Draws the map and battles past the edges of the game's screen, to fill the window. Applies when the game starts",
                config.GbaExpand, Start == FocusStart::FirstRow))
        {
            config.GbaExpand = !config.GbaExpand;
            Store(app, config);
        }
        Track("expand");
        if (!config.GbaExpand)
            return;
        DrawCamera(app, config, "Look around with the right stick, zoom out with the zoom hotkey, or drag and scroll the picture. Applies when the game starts");
        if (config.WideCamera)
            DrawCameraMoves(app, config, "Zooms back in for text boxes; battles and menus always do");
    }

    void DrawCamera(App& app, RomConfig& config, const char* detail)
    {
        if (ToggleRow(app, "##widecamera", 0, "Camera", detail, config.WideCamera))
        {
            config.WideCamera = !config.WideCamera;
            Store(app, config);
        }
        Track("widecamera");
    }

    void DrawCameraMaxWidth(App& app, RomConfig& config, int shownWidth)
    {
        // only widths past the shown one zoom out at all; a stored width that isn't one of them comes last, as it is
        int maxWidth = Frontend::ValidWideCameraMaxWidth(config.WideCameraMaxWidth);
        std::vector<int> widths;
        for (int w : kCameraMaxWidths)
        {
            if (w > shownWidth)
                widths.push_back(w);
        }
        int index = (int)(std::find(widths.begin(), widths.end(), maxWidth) - widths.begin());
        if (index == (int)widths.size())
            widths.push_back(maxWidth);
        std::vector<std::string> names;
        for (int w : widths)
            names.push_back(std::to_string(w) + " pixels wide");
        int picked = SelectorRow(app, "##widemax", "Zoom out up to", nullptr, names, index);
        Track("widemax", true);
        if (picked >= 0)
        {
            config.WideCameraMaxWidth = widths[picked];
            Store(app, config);
        }
        if (maxWidth <= shownWidth)
            NoteText(app, "That isn't wider than the screen is shown, so the camera only looks around. Pick a wider one to zoom out.");
    }

    // how the camera moves on its own
    void DrawCameraMoves(App& app, RomConfig& config, const char* textDetail)
    {
        if (ToggleRow(app, "##widecenter", 0, "Return to center when moving", "Eases the view back to the middle while you walk "
                "with the D-pad or left stick", config.WideCameraReturnToCenter))
        {
            config.WideCameraReturnToCenter = !config.WideCameraReturnToCenter;
            Store(app, config);
        }
        Track("widecenter");
        if (ToggleRow(app, "##widetext", 0, "Auto zoom in on text", textDetail, config.WideCameraZoomOnText))
        {
            config.WideCameraZoomOnText = !config.WideCameraZoomOnText;
            Store(app, config);
        }
        Track("widetext");
    }

    // Lua scripts rows; changes apply at next boot; disabled under RA hardcore.
    void DrawLuaScripts(App& app)
    {
        // read when the section first shows, as the app syncs when the Mods tab shows
        if (!LuaSynced)
            SyncLuaScripts(app);
        RomConfig config = Current(app);
        Host& host = app.GetHost();
        LuaLocked = host.HardcoreAtNextStart && host.HardcoreAtNextStart();
        bool on = !LuaLocked;
        SectionLabel(app, "Lua scripts");
        if (LuaLocked)
            NoteText(app, "Lua scripts are off while hardcore mode is on.");
        std::string folder = config.LuaScriptFolder.empty() ? "None" : config.LuaScriptFolder;
        if (DetailRow(app, "##luafolder", 0, "Script folder", folder.c_str(), (Start == FocusStart::ScriptFolder || (IsGba && !HasExpand() && Start == FocusStart::FirstRow)) && on, on))
            PickLuaFolder(app);
        Track("luafolder");
        if (!config.LuaScriptFolder.empty() && DangerRow(app, "##luaremove", "Remove folder", "The files stay", "Remove", false, on))
        {
            SetLuaFolder(app, "");
            return;
        }
        if (LuaFolderRead == config.LuaScriptFolder && !LuaFolderReadable)
        {
            if (DetailRow(app, "##luamissing", 0, "Can't find the folder", "Pick it again to use its scripts", false, on))
                PickLuaFolder(app);
        }
        else if (!config.LuaScriptFolder.empty() && config.LuaScripts.empty())
            NoteText(app, "No .lua files in this folder");
        for (const Frontend::RomLuaScript& script : config.LuaScripts)
        {
            ImGui::PushID(script.FileName.c_str());
            DrawLuaScript(app, script);
            ImGui::PopID();
        }
    }

    void DrawLuaScript(App& app, const Frontend::RomLuaScript& script)
    {
        auto found = LuaHeaders.find(script.FileName);
        const Frontend::LuaScriptHeader* header = found != LuaHeaders.end() ? &found->second : nullptr;
        std::string detail = header && header->Description ? *header->Description : "";
        if (header && header->UnreadableOptionCount > 0)
        {
            int count = header->UnreadableOptionCount;
            detail += (detail.empty() ? "" : " \xc2\xb7 ") + std::to_string(count) + (count == 1 ? " option line skipped" : " option lines skipped");
        }
        if (ToggleRow(app, "##luascript", 0, script.FileName.c_str(), detail.c_str(), script.Enabled, false, !LuaLocked))
        {
            RomConfig config = Current(app);
            for (Frontend::RomLuaScript& s : config.LuaScripts)
            {
                if (s.FileName == script.FileName)
                    s.Enabled = !s.Enabled;
            }
            Store(app, config);
        }
        Track("luascript");

        bool showOptions = script.Enabled && header && !header->Options.empty() && !LuaLocked;
        auto size = LuaDataSizes.find(script.FileName);
        if (!showOptions && size == LuaDataSizes.end())
            return;
        ImGui::Indent(app.Px(16));
        if (showOptions)
        {
            GameSettingsScreen* self = this;
            std::string fileName = script.FileName;
            if (LuaOptionRows(app, header->Options, Frontend::ResolveValues(header->Options, script.Options),
                    [self, fileName](App& app, const std::string& key, const std::string& value) { self->StoreLuaOption(app, fileName, key, value); }))
                IsAdjustFocused = true;
        }
        if (size != LuaDataSizes.end())
        {
            // rounded up, so a few bytes don't show as 0 KB
            std::string label = "Saved data: " + std::to_string((size->second + 1023) / 1024) + " KB";
            if (DangerRow(app, "##luadata", label.c_str(), "", "Clear", false, !LuaLocked))
                AskClearLuaData(app, script.FileName);
        }
        ImGui::Unindent(app.Px(16));
    }

    // the app's syncLuaScripts: the list brought in step with the folder and stored if that changed, the headers read, the sizes again
    void SyncLuaScripts(App& app)
    {
        LuaSynced = true;
        RomConfig config = Current(app);
        std::optional<std::filesystem::path> folder;
        if (!config.LuaScriptFolder.empty())
            folder = Frontend::PathFromUtf8(config.LuaScriptFolder);
        std::optional<std::vector<std::string>> names;
        bool isListingComplete = true;
        std::map<std::string, Frontend::LuaScriptHeader> headers;
        if (folder)
        {
            if (auto listed = Frontend::LuaScriptStorage::ListScripts(*folder))
            {
                names.emplace();
                isListingComplete = listed->IsComplete;
                if (!isListingComplete)
                    fprintf(stderr, "lua: the script folder couldn't be listed whole: scripts in its subfolders that aren't listed are kept\n");
                for (const Frontend::LuaScriptStorage::ScriptFile& file : listed->Scripts)
                {
                    names->push_back(file.Name);
                    if (std::optional<Frontend::LuaScriptHeader> header = Frontend::LuaScriptStorage::ReadHeader(file.Path))
                    {
                        if (IsGba)
                            Frontend::DropLayoutOptions(header->Options);
                        headers[file.Name] = *header;
                    }
                }
                // an empty listing while scripts are known is taken as a hidden folder (see LuaScriptFolderSync::Sync)
                if (Frontend::LuaScriptFolderSync::IsSuspiciouslyEmpty(config.LuaScripts.size(), *names))
                    names.reset();
            }
            if (!names)
                fprintf(stderr, "lua: the game's script folder %s can't be read, so its script list stays as it was\n",
                    config.LuaScriptFolder.c_str());
        }
        std::vector<Frontend::RomLuaScript> synced =
            Frontend::LuaScriptFolderSync::Sync(config.LuaScripts, folder.has_value(), names, isListingComplete);
        if (synced != config.LuaScripts)
        {
            config.LuaScripts = synced;
            Store(app, config);
        }
        // while the folder can't be read, the headers read from it before stay
        if (names)
            LuaHeaders = std::move(headers);
        else if (LuaFolderRead != config.LuaScriptFolder)
            LuaHeaders.clear();
        LuaFolderRead = config.LuaScriptFolder;
        LuaFolderReadable = !folder || names.has_value();
        RefreshLuaDataSizes(app);
    }

    void PickLuaFolder(App& app)
    {
        Host& host = app.GetHost();
        if (host.Hidden || !host.PickFolder)
        {
            app.Toast("The folder picker doesn't open in a hidden run");
            return;
        }
        host.PickFolder(Current(app).LuaScriptFolder, [this, ui = &app](const std::string& picked) { SetLuaFolder(*ui, picked); });
    }

    // the app's updateLuaScriptFolder: the same folder keeps the switches and is read again, another one (or none) starts the list over
    void SetLuaFolder(App& app, const std::string& folder)
    {
        RomConfig config = Current(app);
        if (folder != config.LuaScriptFolder)
        {
            config.LuaScriptFolder = folder;
            config.LuaScripts.clear();
            Store(app, config);
        }
        SyncLuaScripts(app);
    }

    void StoreLuaOption(App& app, const std::string& fileName, const std::string& key, const std::string& value)
    {
        RomConfig config = Current(app);
        for (Frontend::RomLuaScript& script : config.LuaScripts)
        {
            if (script.FileName == fileName)
            {
                script.Options[key] = value;
                Store(app, config);
                return;
            }
        }
    }

    // the key the scripts' data is kept under, as a boot makes it; none for a DS game without a game code (homebrew for the GBA can have an empty one)
    std::optional<std::string> LuaDataGameKey() const
    {
        if (Entry.GameCode.empty() && !IsGba)
            return std::nullopt;
        return Frontend::LuaScriptDataStore::GetGameKey(Entry.GameCode, Frontend::Library::ConfigKey(Entry));
    }

    void RefreshLuaDataSizes(App& app)
    {
        LuaDataSizes.clear();
        Frontend::LuaSession* lua = app.GetHost().Lua;
        std::optional<std::string> key = LuaDataGameKey();
        if (!lua || !key)
            return;
        for (const Frontend::RomLuaScript& script : Current(app).LuaScripts)
        {
            if (int64_t size = lua->DataStore().GetSize(*key, script.FileName); size > 0)
                LuaDataSizes[script.FileName] = size;
        }
    }

    void AskClearLuaData(App& app, const std::string& fileName)
    {
        GameSettingsScreen* self = this;
        app.Push(MakePanelScreen("library/game-settings/clear-lua-data", "Clear saved data?",
            "What " + fileName + " saved for this game is deleted. This can't be undone.", [self, fileName](App& app)
            {
                int pressed = PanelButtons(app, {{"Cancel", true}, {"Clear", false, true}});
                if (pressed < 0)
                    return;
                app.Pop();
                if (pressed == 1)
                {
                    // not while the game runs scripts, which would write it back (LuaScriptDataStore::SetSessionGameKey)
                    Frontend::LuaSession* lua = app.GetHost().Lua;
                    std::optional<std::string> key = self->LuaDataGameKey();
                    if (lua && key)
                        lua->DataStore().Delete(*key, fileName);
                    self->RefreshLuaDataSizes(app);
                }
            }));
    }

    template <typename T, size_t N> static int IndexOf(const T (&values)[N], T value)
    {
        for (size_t i = 0; i < N; i++)
        {
            if (values[i] == value)
                return (int)i;
        }
        return 0;
    }

    RomConfig Current(App& app) const
    {
        Frontend::Library* lib = app.GetHost().Library;
        return lib ? lib->GetConfig(Frontend::Library::ConfigKey(Entry)) : Entry.Config;
    }

    void Store(App& app, const RomConfig& config)
    {
        Frontend::Library* lib = app.GetHost().Library;
        if (lib && !lib->SetConfig(Frontend::Library::ConfigKey(Entry), config))
            app.Toast("Couldn't save it in the library; it holds until the app closes");
    }

    // the name without a display name of its own: the banner's title, or the file name
    std::string BannerName() const
    {
        LibraryEntry e = Entry;
        e.Config = RomConfig();
        return e.Name();
    }

    // a GBA game has no banner: its name is RetroAchievements' title, else the file name
    bool HasRaTitle() const { return Entry.RaGame && !Entry.RaGame->Title.empty(); }

    void Track(const char* row, bool isAdjustable = false)
    {
        if (!ImGui::IsItemFocused())
            return;
        FocusedRow = row;
        IsAdjustFocused = isAdjustable;
    }

    LibraryEntry Entry;
    const bool IsGba;
    // whether EXPAND knows the game, once that's known, and the CRC32 read for it; closing the screen stops the read
    std::optional<bool> Expand;
    std::atomic<bool> IsClosing = false;
    std::future<std::optional<uint32_t>> RomCrc32;
    CrestCache Crests;
    int TabIndex;
    // what takes the focus next; the script folder with --open library/settings/mods
    FocusStart Start;
    // nothing was held at some point since the screen opened, so a press on PLAY counts
    bool IsArmed = false;
    bool IsStarting = false;
    // the row with the focus takes Left and Right
    bool IsAdjustFocused = false;
    // a game started now would be hardcore: the Lua scripts' rows are disabled (set as the section draws)
    bool LuaLocked = false;
    std::string FocusedRow;
    std::string NameBuffer;
    bool EditingName = false;

    // The script folder as last read: folder, readability, each script's header, and saved data sizes.
    bool LuaSynced = false;
    std::string LuaFolderRead;
    bool LuaFolderReadable = true;
    std::map<std::string, Frontend::LuaScriptHeader> LuaHeaders;
    std::map<std::string, int64_t> LuaDataSizes;
};

}

std::unique_ptr<Screen> MakeGameSettingsScreen(const LibraryEntry& entry, bool atMods)
{
    return std::make_unique<GameSettingsScreen>(entry, atMods);
}

}
