// Settings: the menu of pages beside the open page, or one of them at a time in a narrow window; changes save and apply through Host.
#include <algorithm>
#include <cmath>
#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "imgui_internal.h"
#include "Gamescope.h"
#include "PosixCompat.h"
#include "RewindSettings.h"
#include "RewindStates.h"
#include "SaveLocations.h"
#include "SaveStart.h"
#include "Input.h"
#include "Library.h"
#include "MetadataSync.h"
#include "PauseMenu.h"
#include "Screens.h"
#include "Settings.h"
#include "SettingsPages.h"
#include "SettingsPreview.h"
#include "SettingsRows.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "achievements/Achievements.h"
#include "layout/Layouts.h"

namespace Ui
{

namespace
{

struct Option { const char* Value; const char* Name; };

const Option kRenderers[] = {{"software", "Software"}, {"opengl", "OpenGL"}, {"compute", "Compute"}, {"vulkan", "Vulkan (Experimental)"}};
const Option kSmoothTextures[] = {{"off", "Off"}, {"xbrz", "xBRZ"}, {"xbrz_outlines", "xBRZ with original outlines"}};
const Option kThemes[] = {{"light", "Light"}, {"dark", "Dark"}, {"manila", "Manila"}, {"system", "System"}};
const Option kAccents[] = {{"melon", "Melon"}, {"orange", "Orange"}, {"cyan", "Cyan"}, {"pink", "Pink"}};
const Option kEffects[] = {{"full", "Full"}, {"low", "Low"}, {"off", "Off"}};
const Option kScreens[] = {{"together", "Together"}, {"detached", "Detached (two windows)"}};
const Option kFits[] = {{"aspect", "Keep aspect"}, {"integer", "Integer scale"}, {"stretch", "Stretch"}};
const Option kFullscreen[] = {{"borderless", "Borderless"}, {"exclusive", "Exclusive"}};
// The app's video_filtering list, which leaves out SCANLINES; --filter scanlines shows it.
const Option kFiltering[] = {{"none", "None"}, {"linear", "Linear"}, {"xbr2", "2xBR"}, {"hq2x", "HQ2X"}, {"hq4x", "HQ4X"},
    {"quilez", "Quilez"}, {"lcd", "LCD"}, {"scale2x", "Scale2x"}, {"fxaa", "FXAA"}, {"sharp", "Sharp (no shimmer)"}, {"mmpx", "MMPX"}};
const Option kWidescreenDefaults[] = {{"off", "Off"}, {"16:10", "16:10"}, {"16:9", "16:9"}, {"20:9", "20:9"}, {"21:9", "21:9"}};
const Option kMicSources[] = {{"none", "None"}, {"blow", "Blow"}, {"device", "Device microphone"}};
const Option kConsoles[] = {{"ds", "DS"}, {"dsi", "DSi"}};
const Option kLatency[] = {{"low", "Low (Slower)"}, {"medium", "Medium"}, {"high", "High (Faster)"}};
const Option kInterpolations[] = {{"none", "None"}, {"linear", "Linear"}, {"cosine", "Cosine"}, {"cubic", "Cubic"}};
const Option kBitrates[] = {{"auto", "Auto"}, {"bit10", "10-bit"}, {"bit16", "16-bit"}};
const Option kAdaptive3D[] = {{"0", "Off"}, {"1", "Auto"}, {"2", "Half rate"}, {"3", "Third rate"}};
const Option kRewindPositions[] = {{"top", "Top"}, {"bottom", "Bottom"}};
const Option kSpeeds[] = {{"-1", "Unlimited"}, {"1.5", "1.5x"}, {"2", "2x"}, {"3", "3x"}, {"4", "4x"}, {"8", "8x"}};
const Option kStateLocations[] = {{"save_dir", "Save file directory"}, {"rom_dir", "ROM directory"}, {"internal_dir", "Internal directory"}};
const Option kKeptBackups[] = {{"3", "3"}, {"5", "5"}, {"10", "10"}, {"20", "20"}, {"50", "50"}};

constexpr int MAX_RESOLUTION = 16;
constexpr int VOLUME_STEPS = 10;
constexpr float MENU_ITEM_HEIGHT = 44;
constexpr float MENU_ITEM_SPACING = 0.04f;
constexpr float HINTS_GAP = 10;

const char* kRaRestart = "Restart the game to apply the new RetroAchievements settings.";
const char* kDots = "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2";

const char* kNextGame = "Applies when a game starts";

template <size_t N> int IndexOf(const Option (&options)[N], const std::string& value)
{
    for (size_t i = 0; i < N; i++)
    {
        if (value == options[i].Value)
            return (int)i;
    }
    return -1;
}

template <size_t N> std::vector<std::string> NamesOf(const Option (&options)[N])
{
    std::vector<std::string> names;
    for (const Option& option : options)
        names.push_back(option.Name);
    return names;
}

class SettingsScreen : public Screen
{
public:
    explicit SettingsScreen(const std::string& openName)
    {
        int index = SettingsPageIndex(openName);
        IsEntryPage = IsOnPage = index >= 0;
        PageIndex = std::max(index, 0);
    }

    const char* Id() const override { return "settings"; }

    bool ShowsCovered() const override { return true; }
    void Tab(App& app, int direction) override
    {
        SelectPage(app, (PageIndex + direction + SETTINGS_PAGE_COUNT) % SETTINGS_PAGE_COUNT, IsOnPage);
    }

    // from the page to the menu, unless a narrow window was opened on that page
    bool Back(App&) override
    {
        if (!IsOnPage || (IsEntryPage && !IsTwoSides))
            return false;
        FocusSide(false);
        return true;
    }

    void Clear(App& app) override
    {
        // X on the key's row: the key removed
        if (FocusedKey == "ra_key")
        {
            Host& host = app.GetHost();
            if (host.RaKeySource && !host.RaKeySource().empty() && host.RemoveRaKey)
            {
                host.RemoveRaKey();
                app.Toast("Web API key removed");
            }
            return;
        }
        // X on a folder row: back to none; on a ROM folder, out of the library
        if (FocusedKey == "bios_dir" || FocusedKey == "dsi_bios_dir")
            Change(app, FocusedKey, picojson::value(std::string()));
        else if (FocusedKey == "sram_dir")
        {
            Change(app, FocusedKey, picojson::value(std::string()));
            // the row may be off now, so the focus goes to the page's first one
            FocusSide(true);
        }
        else if (FocusedKey.rfind("rom_folder:", 0) == 0)
        {
            std::vector<std::string> folders = Store(app).GetStringList("rom_search_dirs");
            size_t index = (size_t)atoi(FocusedKey.c_str() + 11);
            if (index < folders.size())
            {
                app.Toast("Removed " + folders[index] + " from the library");
                folders.erase(folders.begin() + index);
                SetRomFolders(app, folders);
                // the focus to the row that's there now
                WantFocus = true;
                FocusId = 0;
                FocusRow = folders.empty() ? std::string("addfolder") : "rom_folder:" + std::to_string(std::min(index, folders.size() - 1));
            }
        }
    }

    void Draw(App& app) override
    {
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        SettingsSizes sizes(size.x / app.GetScale(), size.y / app.GetScale());
        IsTwoSides = sizes.IsTwoSides;
        bool isMenuShown = IsTwoSides || !IsOnPage;
        if (ScreenHeader(app, isMenuShown ? "Settings" : SETTINGS_PAGES[PageIndex].Name, true) && (IsTwoSides || !Back(app)))
            app.Pop();

        // a click beside the menu and the page gave this window the focus, where the keys would do nothing
        if (GImGui->NavWindow == ImGui::GetCurrentWindow() && !ImGui::IsAnyItemActive())
            WantFocus = true;
        // opened, back on top or on another page: the focus is about to move
        if (WantFocus)
            IgnoreHeldSideways();
        float margin = app.Px(SCREEN_MARGIN), gap = app.Px(sizes.Gap);
        ImVec2 min(win.x + margin, win.y + app.Px(HEADER_HEIGHT));
        ImVec2 max(win.x + size.x - margin, win.y + size.y - FooterHeight(app) - app.Px(HINTS_GAP));
        FocusedKey.clear();
        IsAdjustFocused = false;
        MenuResult menu;
        if (isMenuShown)
        {
            float width = IsTwoSides ? app.Px(sizes.MenuWidth) : max.x - min.x;
            menu = DrawMenu(app, min, ImVec2(min.x + width, max.y));
            min.x += width + gap;
        }
        if (IsTwoSides || !isMenuShown)
            DrawPageSide(app, sizes, min, max);
        DrawHints(app);
        // only now, or the page's first row would take the same press
        if (menu.Chosen >= 0)
        {
            IsEntryPage = false;
            SelectPage(app, menu.Chosen, true);
        }
        else if (menu.IsLeaving)
            FocusSide(true);
    }

private:
    std::shared_ptr<std::vector<Frontend::WaitingGame>> Waiting;

    // the page picked in the menu, or Right pressed on it
    struct MenuResult { int Chosen = -1; bool IsLeaving = false; };

    // the page [index], with the focus on its first row or on its menu item
    void SelectPage(App& app, int index, bool toPage)
    {
        PageIndex = index;
        ResetScroll = true;
        FocusRow.clear();
        FocusSide(toPage);
        Waiting.reset();
        PageWipe.Start(app);
        printf("ui: settings/%s\n", SETTINGS_PAGES[PageIndex].OpenName);
        fflush(stdout);
    }

    void FocusSide(bool isPage)
    {
        IsOnPage = isPage;
        WantFocus = true;
        FocusId = 0;
    }

    // the child window drawn now has the focus, also after a click; not while another item is to get it
    bool HasSideFocus() const { return !WantFocus && ImGui::IsWindowFocused(); }

    MenuResult DrawMenu(App& app, ImVec2 min, ImVec2 max)
    {
        ImGui::SetCursorScreenPos(min);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##menu", ImVec2(max.x - min.x, max.y - min.y));
        MenuResult result;
        for (int i = 0; i < SETTINGS_PAGE_COUNT; i++)
        {
            const SettingsPage& page = SETTINGS_PAGES[i];
            if (i == 0 || std::string(page.Group) != SETTINGS_PAGES[i - 1].Group)
                MenuLabel(app, page.Group);
            bool isDefault = !IsOnPage && i == PageIndex;
            if (IsTwoSides ? MenuItem(app, page, i == PageIndex, isDefault) : DetailRow(app, page.OpenName, 0, page.Name, page.Summary, isDefault))
                result.Chosen = i;
            if (IsTwoSides && i == PageIndex && MenuShownPage != PageIndex)
            {
                ImGui::ScrollToItem();
                MenuShownPage = PageIndex;
            }
        }
        if (IsTwoSides && HasSideFocus())
        {
            IsOnPage = false;
            result.IsLeaving = IsPressedSideways(ImGuiDir_Right);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        return result;
    }

    void MenuLabel(App& app, const char* text)
    {
        const TerminalColors& c = app.Terminal();
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float height = app.Px(28), right = pos.x + ImGui::GetContentRegionAvail().x;
        ImVec2 size = LabelSize(app, MONO_12, text, WIDE_SPACING);
        LabelAt(app, MONO_12, ImVec2(pos.x, pos.y + (height - size.y) / 2), c.Dim, text, WIDE_SPACING);
        DashedLineAt(app, pos.x + size.x + app.Px(10), right, pos.y + height / 2, c.Line);
        ImGui::Dummy(ImVec2(1, height));
    }

    // a line of the menu beside the page: a cut block while its page is open, and a frame for the focus
    bool MenuItem(App& app, const SettingsPage& page, bool isOpen, bool isDefault)
    {
        constexpr float kCut = 12;
        const TerminalColors& c = app.Terminal();
        ImVec2 pos = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, app.Px(MENU_ITEM_HEIGHT));
        ImVec2 end(pos.x + size.x, pos.y + size.y);
        bool isPressed = ImGui::InvisibleButton(page.OpenName, size, ImGuiButtonFlags_EnableNav);
        app.TrackFocus(isDefault);
        bool isFocused = ImGui::IsItemFocused(), isHeld = ImGui::IsItemActive();
        ImU32 fill = isOpen ? c.Accent : isHeld ? c.CellOff : ImGui::IsItemHovered() ? WithAlpha(c.CellOff, 0.5f) : 0;
        BoxAt(app, pos, end, {fill, 0, 1, 0, kCut, 0});
        if (isFocused)
            BoxAt(app, pos, end, {0, isOpen ? c.OnAccent : c.Ink, 2, isOpen ? 4.f : 0.f, kCut, 0});
        float padding = app.Px(16), height = FontPx(app, app.Mono, MONO_14);
        LabelAt(app, MONO_14, ImVec2(pos.x + padding, pos.y + (size.y - height) / 2), isOpen ? c.OnAccent : isFocused ? c.Ink : c.Text,
            FitLabel(app, MONO_14, page.Name, size.x - 2 * padding, MENU_ITEM_SPACING), MENU_ITEM_SPACING);
        return isPressed;
    }

    // the page in its panel, and the Appearance page's preview where there's room
    void DrawPageSide(App& app, const SettingsSizes& sizes, ImVec2 min, ImVec2 max)
    {
        bool isAppearance = SETTINGS_PAGES[PageIndex].Id == SettingsPageId::Appearance;
        if (isAppearance && sizes.HasPreviewColumn)
        {
            float left = max.x - app.Px(SETTINGS_PREVIEW_WIDTH);
            Preview.DrawColumn(app, ImVec2(left, min.y), max);
            max.x = left - app.Px(sizes.Gap);
        }
        else if (isAppearance && sizes.HasPreviewCard)
        {
            float height = SettingsPreview::CardHeight(app, sizes.HasResumeInCard);
            Preview.DrawCard(app, min, ImVec2(max.x, min.y + height), sizes.HasResumeInCard);
            min.y += height + app.Px(12);
        }
        BoxAt(app, min, max, {0, app.Terminal().Line, 1, 0, sizes.PanelCut, sizes.PanelCut});

        ImVec2 padding(app.Px(sizes.PagePadding), app.Px(sizes.PagePaddingVertical));
        ImGui::SetCursorScreenPos(ImVec2(min.x + padding.x, min.y + padding.y));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        if (ResetScroll)
        {
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
            ResetScroll = false;
        }
        ImGui::BeginChild("##page", ImVec2(max.x - min.x - 2 * padding.x, max.y - min.y - 2 * padding.y));
        ImVec2 c0 = ImGui::GetWindowPos(), c1(c0.x + ImGui::GetWindowSize().x * PageWipe.Progress(app), c0.y + ImGui::GetWindowSize().y);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(c0, c1, true);
        First = true;
        DrawPage(app);
        draw->PopClipRect();
        if (HasSideFocus())
        {
            IsOnPage = true;
            if (IsTwoSides && !IsAdjustFocused && !app.Busy && IsPressedSideways(ImGuiDir_Left))
                FocusSide(false);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }

    void DrawPage(App& app)
    {
        switch (SETTINGS_PAGES[PageIndex].Id)
        {
        case SettingsPageId::Display: DrawDisplay(app); break;
        case SettingsPageId::Screens: DrawScreens(app); break;
        case SettingsPageId::Controls: DrawControls(app); break;
        case SettingsPageId::Audio: DrawAudio(app); DrawMicrophone(app); break;
        case SettingsPageId::Performance: DrawPerformance(app); break;
        case SettingsPageId::Library: DrawLibrary(app); break;
        case SettingsPageId::Saves: DrawSaves(app); break;
        case SettingsPageId::RetroAchievements: DrawAchievements(app); break;
        case SettingsPageId::Cheats: DrawCheats(app); break;
        case SettingsPageId::Bios: DrawBios(app); break;
        case SettingsPageId::Appearance: DrawAppearance(app); break;
        }
    }

    void DrawHints(App& app)
    {
        bool canClear = FocusedKey == "bios_dir" || FocusedKey == "dsi_bios_dir" || FocusedKey == "sram_dir" || FocusedKey == "ra_key" || FocusedKey.rfind("rom_folder:", 0) == 0;
        ImU32 ground = app.Terminal().Ground;
        const char* sideways = "\xe2\x80\xb9 \xe2\x80\xba";
        // a narrow window has no room for the ones that aren't needed
        if (!IsTwoSides)
            FooterHints(app, {{"X|Del", "Clear", canClear}, {"A|Enter", IsOnPage ? "Select" : "Open"}, {"B|Esc", "Back"}}, ground);
        else if (!IsOnPage)
            FooterHints(app, {{sideways, "Side"}, {"L/R|Q/W", "Page"}, {"A|Enter", "Open"}, {"B|Esc", "Back"}}, ground);
        else
            FooterHints(app, {{"X|Del", "Clear", canClear}, {sideways, "Adjust", IsAdjustFocused}, {"L/R|Q/W", "Page"}, {"A|Enter", "Select"},
                {"B|Esc", "Back"}}, ground);
    }

    Frontend::Settings& Store(App& app) { return *app.GetHost().Settings; }

    void Change(App& app, const std::string& key, const picojson::value& value)
    {
        Host& host = app.GetHost();
        bool live = host.ChangeSetting ? host.ChangeSetting(key, value) : true;
        if (!live && host.GameRunning && host.GameRunning())
            app.Toast("Applies the next time a game starts");
    }

    // the first row of a page has the focus when it opens (or the row FocusRow names)
    bool TakeFirst(const char* key = nullptr)
    {
        if (!IsOnPage)
            return false;
        if (!FocusRow.empty())
        {
            bool mine = key && FocusRow == key;
            if (mine)
                FocusRow.clear();
            return mine;
        }
        bool first = First;
        First = false;
        return first;
    }

    void Track(const char* key, bool isAdjustable = false)
    {
        if (!ImGui::IsItemFocused())
            return;
        FocusedKey = key;
        IsAdjustFocused = isAdjustable;
    }

    template <size_t N> int Current(App& app, const char* key, const Option (&options)[N], const char* fallback)
    {
        int index = IndexOf(options, Store(app).GetString(key, fallback));
        return index >= 0 ? index : std::max(IndexOf(options, fallback), 0);
    }

    // a value between arrows, with the list of all of them on confirm
    template <size_t N> void Selector(App& app, const char* key, const char* label, const Option (&options)[N], const char* fallback,
        const char* detail = nullptr, bool isScale = false, bool enabled = true)
    {
        int picked = SelectorRow(app, key, label, detail, NamesOf(options), Current(app, key, options, fallback), enabled && TakeFirst(), isScale,
            enabled);
        // the row is the last item until a change draws something else
        Track(key, true);
        if (picked >= 0)
            Change(app, key, picojson::value(std::string(options[picked].Value)));
    }

    // all values side by side; true when another one was picked
    template <size_t N> bool Choices(App& app, const char* key, const char* label, const Option (&options)[N], const char* fallback,
        const char* detail = nullptr, const std::vector<ImU32>& swatches = {})
    {
        int picked = ChoicesRow(app, key, label, detail, NamesOf(options), Current(app, key, options, fallback), swatches, TakeFirst());
        Track(key, true);
        if (picked >= 0)
            Change(app, key, picojson::value(std::string(options[picked].Value)));
        return picked >= 0;
    }

    void Toggle(App& app, const char* key, const char* label, const char* detail, bool fallback, bool enabled = true)
    {
        bool value = Store(app).GetBool(key, fallback);
        bool isPressed = ToggleRow(app, key, 0, label, detail, value, enabled && TakeFirst(), enabled);
        Track(key);
        if (isPressed)
            Change(app, key, picojson::value(!value));
    }

    void Folder(App& app, const char* key, const char* label, const char* files)
    {
        std::string value = Store(app).GetString(key, "");
        std::string detail = value.empty() ? std::string("Not set: ") + files : value;
        bool isPressed = DetailRow(app, key, 0, label, detail.c_str(), TakeFirst());
        Track(key);
        if (!isPressed)
            return;
        Host& host = app.GetHost();
        if (host.Hidden || !host.PickFolder)
            app.Toast("The folder picker doesn't open in a hidden run");
        else
            host.PickFolder(value, [this, ui = &app, key](const std::string& picked) { Change(*ui, key, picojson::value(picked)); });
    }

    // The renderers this PC can run; a stored Vulkan it can't run still shows, last in the list.
    void DrawRenderer(App& app)
    {
        std::optional<bool> isVulkanSupported = app.GetHost().IsVulkanSupported();
        int index = Current(app, "video_renderer", kRenderers, "compute");
        bool isVulkan = index == IndexOf(kRenderers, "vulkan");
        std::vector<std::string> names = NamesOf(kRenderers);
        if (!isVulkan && !isVulkanSupported.value_or(false))
            names.pop_back();
        const char* detail = isVulkan && !isVulkanSupported.value_or(true) ? "Can't run on this PC" : nullptr;
        int picked = SelectorRow(app, "video_renderer", "Renderer", detail, names, index, TakeFirst());
        Track("video_renderer", true);
        if (picked >= 0)
            Change(app, "video_renderer", picojson::value(std::string(kRenderers[picked].Value)));
    }

    void DrawResolution(App& app, bool isSoftware)
    {
        std::vector<std::string> names;
        for (int scale = 1; scale <= MAX_RESOLUTION; scale++)
            names.push_back(std::to_string(scale) + "x");
        int scale = std::clamp(Store(app).GetInt("video_internal_resolution", 4), 1, MAX_RESOLUTION);
        int picked = SelectorRow(app, "video_internal_resolution", "Internal resolution", isSoftware ? "OpenGL, Compute and Vulkan only" : nullptr,
            names, scale - 1, TakeFirst(), true);
        Track("video_internal_resolution", true);
        if (picked >= 0)
            Change(app, "video_internal_resolution", picojson::value(std::to_string(picked + 1)));
    }

    void DrawFilter(App& app)
    {
        int index = Current(app, "video_filtering", kFiltering, "none");
        std::vector<std::string> names = NamesOf(kFiltering);
        // the list leaves it out, so it's only there while --filter scanlines has it on
        if (Store(app).GetString("video_filtering", "none") == "scanlines")
        {
            index = (int)names.size();
            names.push_back("Scanlines");
        }
        int picked = SelectorRow(app, "video_filtering", "Filter", nullptr, names, index, TakeFirst());
        Track("video_filtering", true);
        if (picked >= 0)
            Change(app, "video_filtering", picojson::value(std::string(kFiltering[picked].Value)));
    }

    void DrawDisplay(App& app)
    {
        Frontend::Settings& s = Store(app);
        std::string renderer = s.GetString("video_renderer", "compute");
        bool soft = renderer == "software";
        bool canDrawSeams = renderer == "opengl" || renderer == "vulkan";
        SectionLabel(app, "Renderer");
        DrawRenderer(app);
        DrawResolution(app, soft);
        SectionLabel(app, "Enhancements");
        Toggle(app, "video_hires_capture", "Upscaled display capture", "Keeps copied screens, like the White 2 title, sharp when upscaled", false);
        Toggle(app, "video_filter_2d", "Smooth 2D edges", "Smooths jagged 2D edges at 2x and above", false);
        Toggle(app, "video_sharper_rotated_2d", "Sharper rotated 2D", "Draws rotated and scaled 2D at full resolution", false);
        if (renderer == "compute")
            Selector(app, "desktop_smooth_textures", "Smooth textures", kSmoothTextures, "off",
                "Smooths blocky 3D textures. Needs internal resolution 2x or higher");
        if (!soft)
            Selector(app, "widescreen_default", "Widescreen by default", kWidescreenDefaults, "off",
                "For games without their own widescreen choice in the Mods tab. Applies the next time a game starts");
        SectionLabel(app, "Accuracy");
        Toggle(app, "video_edge_marking", "Edge marking",
            soft ? "OpenGL, Compute and Vulkan (Software always draws it)" : "Draws the outlines games add around 3D models", true);
        Toggle(app, "video_precise_depth", "Precise depth (Experimental)", "Fixes overlap flickering in some games", false);
        Toggle(app, "video_gl_seams", "Fix floor seams",
            canDrawSeams ? "Recommended for Pok\xc3\xa9mon Gen 4 games" : "OpenGL and Vulkan only", false);
        SectionLabel(app, "Image");
        DrawFilter(app);
        Toggle(app, "video_deband", "Smooth gradients", "Smooths banding in gradients and backgrounds", false);
        Toggle(app, "video_ds_screen_colors", "DS screen colors", "The colors of the DS's own screen", false);
        Toggle(app, "video_screen_shadow", "Screen shadow", "Draws a soft outer shadow around the screens", false);
        // Frame pacing section as the app has it; Triple buffering needs VSync, Frame interpolation needs GPU renderers.
        SectionLabel(app, "Frame pacing");
        bool vsync = s.GetBool("frame_pacing_vsync", true);
        Toggle(app, "frame_pacing_vsync", "VSync", "Times frames to the screen for smoother motion", true);
        Toggle(app, "frame_pacing_lock_60hz", "Force 60 Hz", "Exclusive fullscreen runs the monitor at a multiple of 60 Hz", false);
        Toggle(app, "frame_pacing_buffer", "Triple buffering", "Smoother in heavy scenes, increases lag", true, vsync);
        Toggle(app, "frame_pacing_smooth_30fps", "Frame interpolation",
            soft ? "OpenGL, Compute and Vulkan only" : "Fills in frames in many 30 FPS games, with one frame of delay", false, !soft);
        NoteText(app, soft ? "Everything here applies to a running game at once."
            : "Everything here but Widescreen by default applies to a running game at once.");
    }

    void DrawPerformance(App& app)
    {
        SectionLabel(app, "Emulation");
        Toggle(app, "enable_jit", "Enable JIT", "Slower than the interpreter on PC. Applies when a game starts", false);
        SectionLabel(app, "Speed");
        Selector(app, "fast_forward_speed_multiplier", "Fast-forward max speed", kSpeeds, "-1");
        Selector(app, "adaptive_3d", "Adaptive 3D (Experimental)", kAdaptive3D, "0",
            "Draws the 3D scene less often (Auto: only when this PC can't hold full speed). OpenGL and Compute only");
        SectionLabel(app, "Diagnostics");
        if (DetailRow(app, "##overlay", 0, "Performance overlay", "Shows FPS, CPU, GPU and more over the game", TakeFirst()))
            app.Push(MakePerformanceOverlayScreen());
        Track("overlay");
    }

    // the global layout (input_layout_id, the app's key); a game with its own shows that one instead
    std::string LayoutName(App& app)
    {
        Host& host = app.GetHost();
        Frontend::Settings& s = Store(app);
        if (!host.Layouts)
            return "Default";
        std::string id = s.GetString("input_layout_id", "");
        const Frontend::LayoutChoice* c = id.empty() ? nullptr : host.Layouts->Find(id);
        if (!c && id.empty() && s.Find("desktop_layout"))
            c = host.Layouts->FindByName(s.GetString("desktop_layout", ""));
        return c ? c->DisplayName : host.Layouts->Default().DisplayName;
    }

    void DrawScreens(App& app)
    {
        // gamescope shows one window, so there the screens stay together and the detached ones' rows do nothing
        bool canDetach = !Frontend::IsUnderGamescope();
        bool detached = canDetach && Store(app).GetString("desktop_screens", "together") == "detached";
        SectionLabel(app, "Screens");
        if (canDetach)
            Selector(app, "desktop_screens", "Screens", kScreens, "together");
        std::string layout = LayoutName(app) + (detached ? " (when they're together; its detached layouts when it has them)" : "");
        if (DetailRow(app, "##layout", 0, "Layout", layout.c_str(), TakeFirst()))
            app.Push(MakeLayoutsScreen(LayoutsFor::Global));
        Track("input_layout_id");
        Toggle(app, "desktop_swap_screens", "Swap screens", "The bottom screen where the top one is", false);
        // in SteamOS Game Mode the app always fills the screen
        if (!canDetach)
            return;
        Host& host = app.GetHost();
        SectionLabel(app, "Window");
        if (ToggleRow(app, "##fullscreen", 0, "Fullscreen", "The main window fills the screen", host.IsFullscreen(), TakeFirst()))
            host.ToggleFullscreen();
        Selector(app, "desktop_fullscreen_mode", "Fullscreen mode", kFullscreen, "borderless", "How the main window goes fullscreen");
        SectionLabel(app, "Detached screens");
        Selector(app, "desktop_fit_top", "Top screen fit", kFits, "aspect");
        Selector(app, "desktop_fit_bottom", "Bottom screen fit", kFits, "aspect");
        Toggle(app, "desktop_bottom_no_title", "Bottom window without a title bar", "Drag it by the black bars or with Alt held", false);
        Toggle(app, "desktop_bottom_on_top", "Bottom window always on top", nullptr, false);
    }

    void DrawAppearance(App& app)
    {
        SectionLabel(app, "Look");
        Choices(app, "desktop_theme", "Theme", kThemes, "system");
        std::vector<ImU32> swatches;
        for (const Option& accent : kAccents)
            swatches.push_back(AccentColor(AccentFromSetting(accent.Value)));
        Choices(app, "terminal_accent", "Accent", kAccents, "melon", nullptr, swatches);
        const char* const moves[] = {"Splits, shears, prints, wipes and moving names", "Only short wipes", "Screens change at once"};
        if (Choices(app, "terminal_effects", "Effects", kEffects, "full", moves[(int)app.Style().Effects]))
            Preview.Play(app);
        Toggle(app, "terminal_crests", "Crests", "A pattern made from the game file", true);
    }

    void DrawBios(App& app)
    {
        bool custom = Store(app).GetBool("use_custom_bios", false);
        SectionLabel(app, "System");
        Selector(app, "console_type", "Console", kConsoles, "ds", "Applies when a game starts. DSi needs its BIOS, firmware and NAND");
        SectionLabel(app, "Firmware");
        if (DetailRow(app, "##firmware", 0, "Internal firmware settings", "Nickname, birthday, language, MAC address", TakeFirst()))
            app.Push(MakeFirmwareScreen());
        Track("firmware");
        Toggle(app, "use_custom_bios", "Use custom BIOS and firmware",
            custom ? kNextGame : "Off: the built-in FreeBIOS. Applies when a game starts", false);
        Folder(app, "bios_dir", "DS BIOS folder", "bios9.bin, bios7.bin, firmware.bin");
        Folder(app, "dsi_bios_dir", "DSi BIOS folder", "bios9.bin, bios7.bin, firmware.bin, nand.bin");
        Toggle(app, "show_bios", "Show boot screen", custom ? kNextGame : "Needs the custom BIOS and firmware", false);
        Toggle(app, "custom_randomize_mac_address", "Randomize MAC address", custom ? "A random MAC address at every start. Some games may think they "
            "run on a different system, which can break time based events" : "For your own firmware. The internal one has its own switch", false, custom);
        SectionLabel(app, "Clock");
        Toggle(app, "sync_rtc_to_device", "Sync clock to device time",
            "Moves the DS clock forward to the computer's time when the game resumes. Never moves it backward", true);
    }

    void DrawCheats(App& app)
    {
        SectionLabel(app, "Cheats");
        Toggle(app, "cheats_enabled", "Enable cheats", "Off in hardcore mode", false);
        if (DetailRow(app, "##cheatgames", 0, "Games with cheats", "Folders, cheats and which are on"))
            app.Push(MakeCheatGamesScreen());
        Track("cheatgames");
        if (DetailRow(app, "##importcheats", 0, "Import cheats", "From an XML or a usrcheat.dat database. It replaces the last imported one"))
            ImportCheats(app);
        Track("importcheats");
        if (DangerRow(app, "##deletecheats", "Delete imported cheats", "The ones you made stay", "Delete"))
            AskDeleteImportedCheats(app);
        Track("deletecheats");
    }

    void DrawAudio(App& app)
    {
        SectionLabel(app, "Sound");
        Toggle(app, "sound_enabled", "Enable sound", nullptr, true);
        DrawVolume(app);
        Toggle(app, "mute_fast_forward_audio", "Mute audio while fast forwarding", nullptr, true);
        Selector(app, "audio_latency", "Audio latency", kLatency, "medium", nullptr, true);
        NoteText(app, "Unmuted, fast forward plays its sound sped up at the max speed, or none when that's unlimited.");
        SectionLabel(app, "Quality");
        Selector(app, "audio_interpolation", "Interpolation", kInterpolations, "none");
        Selector(app, "audio_bitrate", "Bitrate", kBitrates, "bit16", "Auto: 10-bit for DS games, as a DS plays them, and 16-bit for DSi games");
    }

    void DrawMicrophone(App& app)
    {
        SectionLabel(app, "Microphone");
        std::string own = app.GetHost().GameMicSource ? app.GetHost().GameMicSource() : "";
        Selector(app, "mic_source", "Microphone source", kMicSources, "none", own.empty() ? nullptr : ("This game has its own: " + own).c_str());
        NoteText(app, "Blow is a steady blowing sound. The device microphone is only open while a game listens to it.");
    }

    void DrawVolume(App& app)
    {
        int volume = std::clamp(Store(app).GetInt("volume", 256), 0, 256);
        int step = (int)std::lround(volume * VOLUME_STEPS / 256.0);
        auto percent = [&](int shown)
        {
            // a stored volume between two steps shows as it is
            return std::to_string(shown == step ? (int)std::lround(volume * 100 / 256.0) : shown * 100 / VOLUME_STEPS) + "%";
        };
        int picked = SliderRow(app, "volume", 0, "Volume", percent, step, VOLUME_STEPS, TakeFirst());
        Track("volume", true);
        if (picked >= 0 && picked != step)
            Change(app, "volume", picojson::value((double)std::lround(picked * 256.0 / VOLUME_STEPS)));
    }

    void DrawControls(App& app)
    {
        Host& host = app.GetHost();
        SectionLabel(app, "Controller");
        std::string detail = "Keyboard";
        if (host.Input)
        {
            for (const Frontend::Input::Pad& pad : host.Input->Pads())
                detail += ", " + pad.Name;
            if (host.Input->Pads().empty())
                detail += " (no controller connected)";
        }
        if (DetailRow(app, "##input", 0, "Buttons and hotkeys", detail.c_str(), TakeFirst()))
            app.Push(MakeInputScreen());
        Track("input");
        Toggle(app, "desktop_rumble", "Controller rumble", "When a game rumbles (with the Rumble Pak)", true);
        NoteText(app, "The right stick moves a touch cursor over the bottom screen; the right trigger taps it. The mouse touches too.");
    }

    void SetRomFolders(App& app, const std::vector<std::string>& folders)
    {
        picojson::array list;
        for (const std::string& f : folders)
            list.emplace_back(f);
        Change(app, "rom_search_dirs", picojson::value(list));
    }

    // another folder in place of [folders]' [index], or a new one at its end
    void PickRomFolder(App& app, const std::vector<std::string>& folders, size_t index)
    {
        Host& host = app.GetHost();
        if (host.Hidden || !host.PickFolder)
        {
            app.Toast("The folder picker doesn't open in a hidden run");
            return;
        }
        std::string start = folders.empty() ? "" : folders[std::min(index, folders.size() - 1)];
        host.PickFolder(start, [this, ui = &app, folders, index](const std::string& picked)
        {
            std::vector<std::string> changed = folders;
            changed.resize(std::max(folders.size(), index + 1));
            changed[index] = picked;
            for (size_t i = 0; i < folders.size(); i++)
            {
                if (i != index && Frontend::Library::SameFolder(folders[i], picked))
                {
                    ui->Toast("That folder is in the library already");
                    return;
                }
            }
            SetRomFolders(*ui, changed);
        });
    }

    // a slider over whole numbers from [least] to [most]
    void NumberSlider(App& app, const char* key, const char* label, int value, int least, int most, const std::function<std::string(int)>& format,
        bool enabled)
    {
        int step = std::clamp(value, least, most) - least;
        int picked = SliderRow(app, key, 0, label, [&](int shown) { return format(shown + least); }, step, most - least, enabled && TakeFirst(), enabled);
        Track(key, true);
        if (picked >= 0 && picked != step)
            Change(app, key, picojson::value((double)(picked + least)));
    }

    void DrawRewind(App& app)
    {
        using namespace Frontend;
        const Frontend::Settings& s = Store(app);
        bool isOn = s.GetBool("enable_rewind", false);
        int period = s.GetInt("rewind_period", REWIND_PERIOD_DEFAULT_SECONDS), steps = s.GetInt("rewind_window", DefaultRewindSteps(MemoryBytes()));
        auto seconds = [](int value) { return std::to_string(value) + "s"; };
        SectionLabel(app, "Rewind");
        Toggle(app, "enable_rewind", "Rewind",
            isOn ? nullptr : "Saves a state every few seconds so you can jump back a little. Uses extra memory", false);
        NumberSlider(app, "rewind_period", "Save period", period, 1, REWIND_PERIOD_MAX_SECONDS, seconds, isOn);
        NumberSlider(app, "rewind_window", "Rewind length", steps, 1, REWIND_STEPS_MAX,
            [&](int value) { return seconds(value * REWIND_STEP_SECONDS); }, isOn);
        Selector(app, "rewind_window_position", "Rewind window position", kRewindPositions, "bottom", nullptr, false, isOn);
        if (isOn)
            NoteText(app, RewindMemoryText(MakeRewindSettings(isOn, period, steps), ComputerRewindMemory()));
    }

    // the ROM folders (rom_search_dirs, the app's key), each one changed with A or removed with X, then adding one and a rescan
    void DrawLibrary(App& app)
    {
        Host& host = app.GetHost();
        Frontend::Settings& s = Store(app);
        std::vector<std::string> folders = s.GetStringList("rom_search_dirs");
        SectionLabel(app, "ROM folders");
        for (size_t i = 0; i < folders.size(); i++)
        {
            std::string key = "rom_folder:" + std::to_string(i);
            std::string name = Frontend::PathToUtf8(Frontend::PathFromUtf8(folders[i]).filename());
            if (name.empty())
                name = folders[i];
            std::string id = "##" + key;
            if (DetailRow(app, id.c_str(), 0, name.c_str(), folders[i].c_str(), TakeFirst(key.c_str())))
                PickRomFolder(app, folders, i);
            if (ImGui::IsItemFocused())
                FocusedKey = key;
        }
        if (DetailRow(app, "##addfolder", 0, "Add a ROM folder", nullptr, TakeFirst("addfolder")))
            PickRomFolder(app, folders, folders.size());
        Track("addfolder");
        SectionLabel(app, "Library");
        std::string status;
        if (host.Library)
        {
            Frontend::Library::Progress progress = host.Library->GetProgress();
            size_t games = host.Library->Entries()->size();
            if (progress.Scanning)
                status = progress.Found ? "Scanning " + std::to_string(progress.Done) + " of " + std::to_string(progress.Found) : std::string("Scanning");
            else
                status = std::to_string(games) + (games == 1 ? " game" : " games");
        }
        if (DetailRow(app, "##rescan", 0, "Rescan the library", status.c_str(), TakeFirst("rescan")) && host.Library)
        {
            host.Library->Rescan();
            app.Toast("Scanning the ROM folders again");
        }
        Track("rescan");
        NoteText(app, "The library looks in these folders and their subfolders for .nds and .dsi files, and for .zip and .7z archives with "
                  "one in them. A rescan reads only new and changed files. Files that are online-only (OneDrive) are listed without "
                  "being downloaded.");
        if (s.IsOverridden("rom_search_dirs"))
            NoteText(app, "--rom-folder set these folders for this run: changes here last until it ends.");
    }

    // where the saves are, with what happens to the ones that exist
    void DrawSaveFiles(App& app)
    {
        SectionLabel(app, "Save files");
        Frontend::SaveSettings saves = Frontend::SaveSettings::Read(Store(app));
        bool isBeside = saves.IsBesideRom, hasFolder = !saves.Folder.Path.empty();
        Toggle(app, "use_rom_dir", "Save next to ROM file", isBeside ? "New games save beside their ROMs"
            : hasFolder ? "New games save in the folder below" : "Pick a folder below. Until then, new games still save beside their ROMs", true);
        std::string folder = Frontend::PathToUtf8(saves.Folder.Path);
        bool isUsed = !isBeside || hasFolder;
        bool isPressed = DetailRow(app, "sram_dir", 0, "Save file directory", hasFolder ? folder.c_str() : "Not set", isUsed && TakeFirst(), isUsed);
        Track("sram_dir");
        std::string earlier;
        for (const Frontend::SaveFolder& other : saves.Earlier)
            earlier += (earlier.empty() ? "" : ", ") + Frontend::PathToUtf8(other.Path);
        if (saves.Earlier.size() > 1)
            earlier = std::to_string(saves.Earlier.size()) + " folders: " + earlier;
        bool isForgetting = !earlier.empty() && DangerRow(app, "##earliersaves", "Earlier save folders", earlier, "Forget");
        if (!earlier.empty())
            Track("earliersaves");
        NoteText(app, "Applies when a game starts. Saves you have are never moved or deleted: each game goes on with the save it used last, wherever that "
            "is, and asks when another one turns up. New games need the folder picked here to be there. A GBA game in slot 2 always saves beside its ROM.");
        if (isForgetting)
            AskForgetFolders(app);
        DrawWaitingSaves(app);
        if (isPressed)
            PickSaveFolder(app, folder);
    }

    // the games whose last save is still in the profile, read once each time the page opens
    void DrawWaitingSaves(App& app)
    {
        if (!Waiting)
        {
            Waiting = std::make_shared<std::vector<Frontend::WaitingGame>>();
            if (app.GetHost().ListWaitingSaves)
                app.GetHost().ListWaitingSaves([weak = std::weak_ptr(Waiting)](std::vector<Frontend::WaitingGame> games)
                {
                    printf("ui: %zu games with a waiting save\n", games.size());
                    if (auto waiting = weak.lock())
                        *waiting = std::move(games);
                });
        }
        if (Waiting->empty())
            return;
        SectionLabel(app, "Saves waiting for their folder");
        for (size_t i = 0; i < Waiting->size(); i++)
        {
            const Frontend::WaitingGame& game = (*Waiting)[i];
            const bool isUnknown = game.Problem == Frontend::KeptProblem::NoState;
            const std::string name = isUnknown ? "Unknown game" : Frontend::PathToUtf8(Frontend::PathFromUtf8(game.Rom).stem());
            const std::string folder = Frontend::PathToUtf8(isUnknown ? game.Folder : Frontend::PathFromUtf8(game.Target.File).parent_path());
            time_t when = (time_t)game.Time;
            tm local {};
            char date[64] = "";
            if (game.Time && localtime_s(&local, &when) == 0)
                strftime(date, sizeof(date), "%b %d, %Y, %I:%M %p, ", &local);
            std::string id = "##waiting" + std::to_string(i);
            if (DetailRow(app, id.c_str(), 0, name.c_str(), (std::string(date) + (isUnknown ? "in " : "for ") + folder).c_str()))
                app.Push(MakeWaitingSave(game, [weak = std::weak_ptr(Waiting), kept = game.Folder]
                {
                    if (auto waiting = weak.lock())
                        std::erase_if(*waiting, [&](const Frontend::WaitingGame& other) { return other.Folder == kept; });
                }));
            Track("waiting");
        }
    }

    void AskForgetFolders(App& app)
    {
        QuestionSpec question;
        question.Id = "settings/saves/forget";
        question.Title = "Forget the earlier save folders?";
        question.Body = "Nothing in them is deleted, but games don't look for saves and save states there anymore. A game with its only save there "
            "starts with a new one."
            + std::string(Waiting && !Waiting->empty() ? " The saves that wait for their folder are kept, and still go there once it can be reached." : "");
        question.Yes = "Forget";
        question.No = "Cancel";
        question.IsYesDanger = true;
        question.Accept = [this](App& app)
        {
            Change(app, Frontend::EARLIER_SAVE_FOLDERS_KEY, picojson::value(picojson::array()));
            // its row is gone
            FocusSide(true);
        };
        app.Push(MakeQuestionScreen(std::move(question)));
    }

    void PickSaveFolder(App& app, const std::string& start)
    {
        Host& host = app.GetHost();
        if (host.Hidden || !host.PickFolder)
            app.Toast("The folder picker doesn't open in a hidden run");
        else
            host.PickFolder(start, [this, ui = &app](const std::string& picked) { Change(*ui, "sram_dir", picojson::value(picked)); });
    }

    void DrawSaves(App& app)
    {
        DrawSaveFiles(app);
        SectionLabel(app, "Save backups");
        const bool hasFolder = !Frontend::SaveSettings::Read(Store(app)).Folder.Path.empty();
        Toggle(app, "save_backup_on_game_start", "Back up when a game starts", hasFolder ? "Copy your save before the game loads it. With a save folder also when the "
            "game ends" : "Copy your save before the game loads it", true);
        Toggle(app, "save_backup_on_state_load", "Back up when loading a save state", "Copy your save each time you load a save state", true);
        std::string detail = "Keeps the newest " + std::string(kKeptBackups[Current(app, "save_backups_to_keep", kKeptBackups, "10")].Name)
            + ". Lowering this deletes older ones the next time a backup is made.";
        Selector(app, "save_backups_to_keep", "Backups to keep per game", kKeptBackups, "10", detail.c_str());
        SectionLabel(app, "Save states");
        Selector(app, "save_state_location", "Save state location", kStateLocations, "save_dir",
            "Applies when a game starts. The states you have stay where they are and are still listed");
        DrawRewind(app);
    }

    // The metadata sync rows: Web API key, test, libretro thumbnails, Refresh, Clear art, status.
    void DrawMetadata(App& app)
    {
        Host& host = app.GetHost();
        Frontend::MetadataSync* sync = host.Metadata;
        // the key typed, stored once the keyboard closes (blank changes nothing, as the app's dialog)
        if (EditingKey && !app.KeyboardOpen())
        {
            EditingKey = false;
            std::string key = KeyBuffer;
            KeyBuffer.assign(KeyBuffer.size(), '\0');
            KeyBuffer.clear();
            key.erase(0, key.find_first_not_of(" \t"));
            key.erase(key.find_last_not_of(" \t") + 1);
            if (!key.empty() && host.SaveRaKey)
            {
                bool stored = host.SaveRaKey(key);
                if (sync)
                    sync->ResetKeyTest();
                if (stored)
                    app.Toast("Web API key saved");
            }
        }
        SectionLabel(app, "Game library");
        // what the sync has done and is doing
        if (sync && host.Library)
        {
            Frontend::MetadataSync::Status st = sync->GetStatus();
            size_t games = 0, withArt = 0;
            // held, as a scan can put another list in its place meanwhile
            std::shared_ptr<const std::vector<Frontend::LibraryEntry>> entries = host.Library->Entries();
            for (const Frontend::LibraryEntry& e : *entries)
            {
                if (e.State != Frontend::LibraryEntry::kRead)
                    continue;
                games++;
                withArt += e.ArtFile.empty() ? 0 : 1;
            }
            std::string line = "Art: " + std::to_string(withArt) + " of " + std::to_string(games) + (games == 1 ? " game" : " games");
            if (st.LastSync > 0)
            {
                time_t t = (time_t)(st.LastSync / 1000);
                tm local {};
                localtime_s(&local, &t);
                char when[64];
                strftime(when, sizeof(when), "%b %d, %I:%M %p", &local);
                line += std::string(", last synced ") + when;
            }
            else
                line += ", never synced";
            if (st.Off)
                line += ". Off for this run (--no-sync)";
            else if (st.Running)
                line += ". " + (st.Activity.empty() ? std::string("Syncing") : st.Activity) + "\xe2\x80\xa6";
            else if (st.Waiting)
                line += ". Waiting until the game is closed";
            else if (st.RetryLater)
                line += ". Stopped early, it tries again later" + (st.LastStop.empty() ? std::string() : " (" + st.LastStop + ")");
            else if (!st.LastStop.empty())
                line += ". Last sync: " + st.LastStop;
            NoteText(app, line);
        }
        std::string source = host.RaKeySource ? host.RaKeySource() : "";
        std::string keyDetail = source.empty() ? "Not set: details and art then come from the libretro thumbnails only"
            : source == "saved" ? "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2  Saved, encrypted for your Windows account"
            : "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2  From the command line, for this run only";
        if (DetailRow(app, "##ra_key", 0, "Web API key", keyDetail.c_str(), TakeFirst("ra_key")))
        {
            KeyBuffer.clear();
            EditingKey = true;
            app.OpenKeyboard(&KeyBuffer, "RetroAchievements Web API key", 64, true);
        }
        Track("ra_key");
        if (sync)
        {
            Frontend::MetadataSync::Status st = sync->GetStatus();
            using T = Frontend::MetadataSync::KeyTest;
            const char* test = st.Test == T::Testing ? "Testing\xe2\x80\xa6" : st.Test == T::Valid ? "The key works"
                : st.Test == T::Rejected ? "RetroAchievements rejected the key" : st.Test == T::Failed ? "Couldn't reach RetroAchievements"
                : st.Test == T::Empty ? "No key to test" : nullptr;
            if (DetailRow(app, "##ra_key_test", 0, "Test the key", test, TakeFirst("ra_key_test")))
                sync->TestKey("");
            Track("ra_key_test");
        }
        Toggle(app, "desktop_libretro_thumbnails", "Use libretro thumbnails",
            "Box art and title screens by No-Intro name, for games RetroAchievements has no art for; no account needed", true);
        if (DetailRow(app, "##refresh_metadata", 0, "Refresh metadata", "Over two weeks old, or art that failed",
                TakeFirst("refresh_metadata")) && sync)
        {
            sync->RefreshMetadata();
            app.Toast(sync->GetStatus().Off ? "Marked for a refresh: --no-sync holds it until the next run" : "Refreshing what's due");
        }
        Track("refresh_metadata");
        if (DangerRow(app, "##clear_art", "Clear downloaded art", "The next sync downloads it again", "Clear", TakeFirst("clear_art")) && sync)
        {
            sync->ClearArt();
            app.Toast("Downloaded art cleared");
        }
        Track("clear_art");

        NoteText(app, "Game details and art come from RetroAchievements with your Web API key (on retroachievements.org, under Settings), "
                  "and from the libretro thumbnails, which need no account. Each game is looked up once and its art kept in the profile's "
                  "media folder; nothing syncs while a game runs.");
    }

    // The account, hardcore and rich presence (restart needed), the indicators, then the metadata sync
    void DrawAchievements(App& app)
    {
        Frontend::Achievements* ra = app.GetHost().Achievements;
        if (ra && ra->IsEnabled())
        {
            DrawRaAccount(app, *ra);
            DrawRaSettings(app, *ra);
        }
        else
            NoteText(app, "RetroAchievements is off for this run (--no-ra).");
        // where the app has them too: the sync's details and art come from there
        DrawMetadata(app);
    }

    void DrawRaSettings(App& app, Frontend::Achievements& ra)
    {
        Host& host = app.GetHost();
        Frontend::Settings& s = Store(app);
        bool running = host.GameRunning && host.GameRunning();
        SectionLabel(app, "Gameplay");
        bool hardcore = s.GetBool("ra_hardcore_enabled", false);
        if (ToggleRow(app, "##ra_hardcore_enabled", 0, "Hardcore mode",
                "No loading states and no Lua scripts; leaderboards count. Applies the next time a game starts.", hardcore, TakeFirst()))
        {
            Change(app, "ra_hardcore_enabled", picojson::value(!hardcore));
            if (running)
                app.Toast(kRaRestart);
        }
        Track("ra_hardcore_enabled");
        // hardcore always sends it (Achievements' ping shim); --ra-hardcore stands in for the switch for the run
        bool hardcoreRun = ra.HardcoreRunOverride().value_or(s.GetBool("ra_hardcore_enabled", false));
        bool presence = hardcoreRun || s.GetBool("ra_rich_presence", true);
        if (ToggleRow(app, "##ra_rich_presence", 0, "Rich presence",
                hardcoreRun ? "Always on in hardcore mode" : "Show what you're doing in the game on your RetroAchievements profile.", presence,
                !hardcoreRun && TakeFirst(), !hardcoreRun))
        {
            Change(app, "ra_rich_presence", picojson::value(!presence));
            if (running)
                app.Toast(kRaRestart);
        }
        Track("ra_rich_presence");
        if (std::optional<bool> run = ra.HardcoreRunOverride())
            NoteText(app, *run ? "--ra-hardcore on: this run's games are hardcore whatever the switch says."
                           : "--ra-hardcore off: this run's games are softcore whatever the switch says.");

        SectionLabel(app, "On-screen indicators");
        Toggle(app, "ra_active_challenge_indicators", "Challenge indicators",
            "Shows on-screen indicators while certain achievements can be earned", true);
        Toggle(app, "ra_progress_indicators", "Progress indicators",
            "Shows on-screen indicators when progress is made toward an achievement", true);
        Toggle(app, "ra_leaderboard_indicators", "Leaderboard trackers",
            "Shows on-screen indicators when a leaderboard attempt is in progress", true);
    }

    void DrawRaAccount(App& app, Frontend::Achievements& ra)
    {
        using State = Frontend::Achievements::LoginState;
        Frontend::Achievements::User user = ra.GetUser();
        SectionLabel(app, "Account");
        if (user.State == State::LoggingIn)
        {
            NoteText(app, "Logging in\xe2\x80\xa6");
            return;
        }
        if (user.State == State::LoggedIn)
        {
            std::string name = user.DisplayName.empty() ? user.UserName : user.DisplayName;
            NoteText(app, "Logged in as " + name + "\n" + std::to_string(user.Score) + " points \xc2\xb7 " + std::to_string(user.SoftcoreScore)
                + " softcore points");
            if (DangerRow(app, "##ra_logout", "Log out", "", "Log out", TakeFirst("ra_logout")))
                AskLogout(app);
            Track("ra_logout");
            return;
        }
        // logged out, also after a login that failed
        if (DetailRow(app, "##ra_login", 0, "Log in", user.State == State::Expired ? "Your RetroAchievements login expired." : "Not logged in",
                TakeFirst("ra_login")))
            app.Push(MakeRaLoginScreen());
        Track("ra_login");
    }

    void AskLogout(App& app)
    {
        printf("ui: ask log out\n");
        fflush(stdout);
        app.Push(MakePanelScreen("ra/logout", "Log out of RetroAchievements?", "You can't unlock achievements while playing until you log in again.",
            [](App& app)
        {
            int pressed = PanelButtons(app, {{"Cancel", true}, {"Log out", false, true}});
            if (pressed < 0)
                return;
            app.Pop();
            Frontend::Achievements* ra = app.GetHost().Achievements;
            if (pressed == 1 && ra)
                ra->Logout();
        }));
    }

    std::string FocusRow;
    std::string KeyBuffer;
    bool EditingKey = false;
    int PageIndex = 0;
    // the focus is on the page, not the menu; a narrow window shows only that one of them
    bool IsOnPage = false;
    // Settings was opened on this page, so Back in a narrow window leaves it
    bool IsEntryPage = false;
    bool IsTwoSides = true;
    // the row with the focus takes Left and Right
    bool IsAdjustFocused = false;
    bool ResetScroll = true;
    // the page the menu last scrolled to
    int MenuShownPage = -1;
    Motion PageWipe {MotionKind::Wipe};
    SettingsPreview Preview;
    bool First = true;
    std::string FocusedKey;
};

}

std::unique_ptr<Screen> MakeSettingsScreen(const std::string& openName)
{
    return std::make_unique<SettingsScreen>(openName);
}

namespace
{

// the login panel's fields, kept by the panel while the keyboard edits them
struct RaLoginFields
{
    bool Prefilled = false;
    std::string UserName, Password;
    // the login was sent: its answer closes the panel, or toasts why it failed
    bool Sent = false;
};

void ForgetPassword(std::string& password)
{
    password.assign(password.size(), '\0');
    password.clear();
}

void RaLoginRows(App& app, RaLoginFields& f)
{
    using State = Frontend::Achievements::LoginState;
    Frontend::Achievements* ra = app.GetHost().Achievements;
    if (!ra)
        return;
    Frontend::Achievements::User user = ra->GetUser();
    if (!f.Prefilled)
    {
        f.Prefilled = true;
        f.UserName = user.UserName;
    }
    if (f.Sent && user.State == State::LoggedIn)
    {
        f.Sent = false;
        ForgetPassword(f.Password);
        app.Toast("Logged in as " + (user.DisplayName.empty() ? user.UserName : user.DisplayName));
        app.Pop();
        return;
    }
    if (f.Sent && user.State != State::LoggingIn)
    {
        f.Sent = false;
        app.Toast("Login failed: " + (user.Message.empty() ? std::string("no reason given") : user.Message));
        // to the password, which was cleared
        app.RefocusDefault();
    }
    bool busy = f.Sent;
    // the fields stay enabled while the login is on its way, so the focus has somewhere to be (editing them changes nothing sent)
    float padding = app.Px(DIALOG_PADDING), gap = app.Px(12), field = FontPx(app, app.Mono, MONO_12) + app.Px(6 + 44);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(pos.x + padding, pos.y));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, gap));
    ImGui::BeginChild("##fields", ImVec2(ImGui::GetContentRegionAvail().x - padding, 2 * (field + gap)), ImGuiChildFlags_NavFlattened);
    if (TextField(app, "##ra_user", {"Username", f.UserName, "Not set"}, f.UserName.empty()))
        app.OpenKeyboard(&f.UserName, "Username", 64);
    if (TextField(app, "##ra_password", {"Password", f.Password.empty() ? "" : kDots, "Not set"}, !f.UserName.empty()))
        app.OpenKeyboard(&f.Password, "Password", 128, true);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    std::string name = f.UserName;
    name.erase(0, name.find_first_not_of(" \t"));
    name.erase(name.find_last_not_of(" \t") + 1);
    bool ready = !busy && !name.empty() && !f.Password.empty();
    int pressed = PanelButtons(app, {{"Cancel"}, {busy ? "Logging in\xe2\x80\xa6" : "Log in", false, false, ready}});
    if (pressed == 0)
        app.Pop();
    else if (pressed == 1)
    {
        printf("ui: ra login sent\n");
        fflush(stdout);
        ra->LoginWithPassword(name, f.Password);
        ForgetPassword(f.Password);
        f.Sent = true;
        // the button is disabled from now on: the focus goes to the password
        app.RefocusDefault();
    }
}

}

std::unique_ptr<Screen> MakeRaLoginScreen()
{
    auto fields = std::make_shared<RaLoginFields>();
    return MakePanelScreen("settings/achievements/login", "Log in to RetroAchievements", "", [fields](App& app) { RaLoginRows(app, *fields); });
}

}
