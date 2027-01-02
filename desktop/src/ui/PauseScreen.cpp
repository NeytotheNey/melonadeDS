// The pause menu: the frozen game beside or over its tabs Game, States, Tools and System; hardcore sessions have no Load state or Mods.
#include <algorithm>
#include <cmath>
#include <optional>

#include "imgui_internal.h"
#include "FrozenFrame.h"
#include "Gamescope.h"
#include "Input.h"
#include "PauseLayout.h"
#include "PauseMenu.h"
#include "Screens.h"
#include "Settings.h"
#include "Ui.h"
#include "Widgets.h"
#include "layout/Layouts.h"
#include "lua/LuaSession.h"

namespace Ui
{

namespace
{

enum class PauseTab { Game, States, Tools, System };
constexpr int QUICK_SLOTS = 4;
// how much of a second row of quick slots shows, so its edge reads as more to come
constexpr float SCROLL_PEEK = 24;

// A big title cut in two, its halves [offset] left and right of the middle with a colored fringe, once [slipped] is 1.
void ShearedTitleAt(App& app, const char* text, ImVec2 pos, float width, float size, float offset, float slipped)
{
    const TerminalColors& c = app.Terminal();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float room = Snap(app, offset), shift = Snap(app, room * slipped), fringe = Snap(app, offset * 0.42f);
    BigLine line = FitBig(app, text, size, width - 2 * room, FLT_MAX, 6);
    pos = Snap(app, pos);
    float hinge = pos.y + (1 + BIG_CAPITAL_PIXELS / 2) * line.Pixel, reach = ImGui::GetWindowSize().y;
    auto half = [&](float top, float bottom, float x, float fringeX, ImU32 fringeColor)
    {
        draw->PushClipRect(ImVec2(pos.x, top), ImVec2(pos.x + width, bottom), true);
        BigAt(app, line, ImVec2(pos.x + fringeX, pos.y), fringeColor);
        BigAt(app, line, ImVec2(pos.x + x, pos.y), c.ShearInk);
        draw->PopClipRect();
    };
    half(pos.y - reach, hinge, room - shift, room - shift + fringe, c.ShearLeft);
    half(hinge, pos.y + reach, room + shift, room + shift - fringe, c.ShearRight);
}

bool IsFirmware(App& app)
{
    Host& host = app.GetHost();
    return host.IsFirmware && host.IsFirmware();
}

bool IsGba(App& app)
{
    Host& host = app.GetHost();
    return host.IsGba && host.IsGba();
}

bool HasStates(App& app)
{
    return !IsFirmware(app);
}

std::vector<PauseTab> TabsOf(App& app)
{
    if (!HasStates(app))
        return {PauseTab::Game, PauseTab::Tools, PauseTab::System};
    return {PauseTab::Game, PauseTab::States, PauseTab::Tools, PauseTab::System};
}

const char* TabName(PauseTab tab)
{
    switch (tab)
    {
    case PauseTab::States: return "States";
    case PauseTab::Tools: return "Tools";
    case PauseTab::System: return "System";
    default: return "Game";
    }
}

// a box with an arrow, whose danger one is outlined in red and fills with it; true when chosen
bool ActionButton(App& app, const char* id, const char* text, ImVec2 size, bool isDanger)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos(), max(pos.x + size.x, pos.y + size.y);
    bool pressed = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    app.TrackFocus(false);
    bool held = ImGui::IsItemActive(), active = held || ImGui::IsItemFocused(), isHovered = ImGui::IsItemHovered();
    ImU32 fill = isHovered ? WithAlpha(isDanger ? c.Danger : c.RowFill, isDanger ? 0.2f : 0.5f) : 0;
    ImU32 border = c.Line, ink = c.Ink, arrow = c.Dim;
    if (isDanger)
    {
        fill = active ? c.Danger : fill;
        border = c.Danger;
        ink = arrow = !active ? c.Danger : c.Dark ? IM_COL32_BLACK : IM_COL32_WHITE;
    }
    else if (active)
    {
        fill = held && c.Dark ? c.Pressed : c.RowFill;
        border = c.RowBar;
        ink = c.RowTitle;
        arrow = c.RowDetail;
    }
    BoxAt(app, pos, max, {fill, border, active || isDanger ? 2.f : 1.f});
    float side = app.Px(18), arrowWidth = LabelSize(app, MONO_14, ARROW_NEXT).x, room = size.x - 2 * side - app.Px(10) - arrowWidth;
    float spacing = LabelSize(app, MONO_14, text, WIDE_SPACING).x <= room ? WIDE_SPACING : 0;
    float y = (pos.y + max.y - FontPx(app, app.Mono, MONO_14)) / 2;
    LabelAt(app, MONO_14, ImVec2(pos.x + side, y), ink, FitLabel(app, MONO_14, text, room, spacing), spacing);
    LabelAt(app, MONO_14, ImVec2(max.x - side - arrowWidth, y), arrow, ARROW_NEXT);
    return pressed;
}

class PauseScreen : public Screen
{
public:
    explicit PauseScreen(PauseTab tab = PauseTab::Game, bool isSaving = true) : Current(tab), IsSaving(isSaving) {}

    const char* Id() const override
    {
        switch (Current)
        {
        case PauseTab::States: return IsSaving ? "pause/save" : "pause/load";
        case PauseTab::Tools: return "pause/tools";
        case PauseTab::System: return "pause/system";
        default: return "pause";
        }
    }
    bool ShowsCovered() const override { return true; }

    bool Back(App&) override
    {
        if (Current == PauseTab::Game)
            return false;
        OpenTab(PauseTab::Game);
        return true;
    }

    void Tab(App& app, int direction) override
    {
        if (app.Busy)
            return;
        std::vector<PauseTab> tabs = TabsOf(app);
        int count = (int)tabs.size(), index = (int)(std::find(tabs.begin(), tabs.end(), Current) - tabs.begin());
        OpenTab(tabs[(index + direction + count) % count]);
    }

    // X and Y on a used slot: delete it, once asked
    void Clear(App& app) override { Extra(app); }
    void Extra(App& app) override
    {
        if (!app.Busy && Current == PauseTab::States && States.UsedSlot() >= 0)
            Slots.AskDelete(app, States.UsedSlot());
    }

    void Draw(App& app) override
    {
        bool isFirstFrame = !HasDrawn;
        if (isFirstFrame)
            Shear.Start(app);
        HasDrawn = true;
        if (IsHardcore(app))
            IsSaving = true;
        // the Game tab doesn't wait for the save folder to show itself
        if (HasStates(app))
            Slots.Update(app, isFirstFrame && Current == PauseTab::Game);

        const TerminalColors& c = app.Terminal();
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        PauseLayout layout = MakePauseLayout(size.x / app.GetScale(), size.y / app.GetScale());
        float slipped = Shear.Progress(app), extent = app.Px(layout.FrameExtent);
        Frame.Draw(app, win, layout.SideBySide ? ImVec2(win.x + extent, win.y + size.y) : ImVec2(win.x + size.x, win.y + extent),
            layout.SideBySide, slipped);
        ShearedTitleAt(app, "PAUSED", ImVec2(win.x + app.Px(layout.TitleStart), win.y + app.Px(layout.TitleTop)),
            size.x - app.Px(layout.TitleStart), layout.TitleSize, app.Px(layout.TitleOffset), slipped);

        float left = Snap(app, win.x + app.Px(layout.BodyStart)), right = Snap(app, win.x + size.x - app.Px(layout.BodyEnd)), gap = app.Px(layout.Gap);
        float y = win.y + app.Px(layout.BodyTop);
        DrawHeader(app, left, right, y);
        y += FontPx(app, app.Mono, MONO_13) + gap;
        std::vector<PauseTab> tabs = TabsOf(app);
        std::vector<TabSpec> names;
        for (PauseTab tab : tabs)
            names.push_back({TabName(tab), ""});
        int clicked = TabRow(app, ImVec2(left, y), right - left, names, (int)(std::find(tabs.begin(), tabs.end(), Current) - tabs.begin()));
        y = Snap(app, y + app.Px(44) + gap);

        // Resume reaches over the frame, or to the window's edge under it, so the Game tab is wider than the rest
        bool isGame = Current == PauseTab::Game;
        float bodyLeft = isGame ? Snap(app, left - app.Px(layout.ResumeOverlap)) : left, bodyRight = isGame && !layout.SideBySide ? win.x + size.x : right;
        ImVec2 body(bodyRight - bodyLeft, std::max(win.y + size.y - FooterHeight(app) - gap - y, 1.f));
        ImGui::SetCursorScreenPos(ImVec2(bodyLeft, y));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##tab", body, ImGuiChildFlags_NavFlattened);
        // the window's name goes with the tab and the mode, and the items' ids stay
        ImGui::PushOverrideID(ImHashStr("pause menu"));
        // less two pixels, which the parts' rounding to whole ones may take
        DrawTab(app, layout, (body.y - LineWidth(app, 2)) / app.GetScale());
        ImGui::PopID();
        ImGui::EndChild();
        ImGui::PopStyleVar();

        bool canDelete = Current == PauseTab::States && States.UsedSlot() >= 0;
        FooterHints(app, {{"Y|Del", "Delete", canDelete}, {"A|Enter", "Select"}, {"B|Esc", "Back"}, {"L R|Q W", "Tabs"}, {"START|M", "Resume"}},
            c.Ground, layout.SideBySide ? app.Px(layout.BodyStart - SCREEN_MARGIN) : 0);
        if (clicked >= 0 && !app.Busy)
            OpenTab(tabs[clicked]);
    }

private:
    // an item of the Game tab's boxes, or a row of Tools and System, which shows a switch when [On] is given
    using Press = void (*)(PauseScreen& menu, App& app);
    struct Button
    {
        const char* Id;
        const char* Text;
        Press OnPress;
        bool IsDanger = false;
    };
    struct Row
    {
        const char* Id;
        const char* Title;
        const char* Summary;
        Press OnPress;
        std::optional<bool> On = {};
    };

    void OpenTab(PauseTab tab, int slot = -1)
    {
        if (tab == Current && slot < 0)
            return;
        Current = tab;
        States.WantedSlot = slot;
        if (tab == PauseTab::States)
            Slots.Refresh();
        FocusId = 0;
        WantFocus = true;
        LogId();
    }

    void OpenStates(bool isSaving, int slot)
    {
        IsSaving = isSaving;
        OpenTab(PauseTab::States, slot);
    }

    void LogId() const
    {
        printf("ui: %s\n", Id());
        fflush(stdout);
    }

    static void DrawHeader(App& app, float left, float right, float y)
    {
        const TerminalColors& c = app.Terminal();
        Host& host = app.GetHost();
        const char* tag = IsGba(app) ? "GBA" : "DS";
        right -= LabelSize(app, MONO_13, tag).x;
        LabelAt(app, MONO_13, ImVec2(right, y), IsGba(app) ? c.GbaTag : c.DsTag, tag);
        right -= app.Px(12);
        std::string renderer = host.RendererStatus ? host.RendererStatus() : "";
        float width = LabelSize(app, MONO_13, renderer).x;
        if (width > 0 && width < (right - left) / 2)
        {
            LabelAt(app, MONO_13, ImVec2(right - width, y), c.Dim, renderer);
            right -= width + app.Px(12);
        }
        LabelAt(app, MONO_13, ImVec2(left, y), c.Ink, FitLabel(app, MONO_13, host.GameTitle ? host.GameTitle() : "", right - left));
    }

    void DrawTab(App& app, const PauseLayout& layout, float height)
    {
        switch (Current)
        {
        case PauseTab::Game:
            DrawGame(app, layout, height);
            break;
        case PauseTab::States:
            if (States.Draw(app, Slots, height, IsSaving))
            {
                States.WantedSlot = -1;
                WantFocus = true;
                LogId();
            }
            break;
        case PauseTab::Tools:
            DrawRows(app, ToolRows(app), layout, height);
            break;
        case PauseTab::System:
            DrawRows(app, SystemRows(), layout, height);
            break;
        }
    }

    // ---- Game

    static std::vector<Button> GameButtons(App& app)
    {
        std::vector<Button> buttons;
        bool hasStates = HasStates(app);
        if (hasStates)
            buttons.push_back({"##save", "Save state", [](PauseScreen& menu, App&) { menu.OpenStates(true, 0); }});
        if (hasStates && !IsHardcore(app))
            buttons.push_back({"##load", "Load state", [](PauseScreen& menu, App&) { menu.OpenStates(false, menu.Slots.Newest()); }});
        if (hasStates && !IsHardcore(app) && app.GetHost().Settings->GetBool("enable_rewind", false))
            buttons.push_back({"##rewind", "Rewind", [](PauseScreen&, App& app)
            {
                if (RefusesWithOthers(app))
                    return;
                // in the menu's place, as leaving it goes back to the game
                app.CloseAll();
                app.Push(MakeRewindScreen());
            }});
        if (!IsGba(app))
            buttons.push_back({"##swap", "Swap screens", [](PauseScreen&, App& app)
            {
                if (app.GetHost().ToggleSwap)
                    app.GetHost().ToggleSwap();
                app.CloseAll();
            }});
        buttons.push_back({"##exit", IsFirmware(app) ? "Exit" : "Exit game", ExitGame, true});
        return buttons;
    }

    static void ExitGame(PauseScreen&, App& app)
    {
        if (app.GetHost().QuitToStart)
            app.GetHost().QuitToStart();
    }

    void DrawGame(App& app, const PauseLayout& layout, float height)
    {
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float full = ImGui::GetContentRegionAvail().x / app.GetScale();
        float width = full - (layout.SideBySide ? layout.ResumeOverlap : layout.BodyEnd), left = pos.x + app.Px(layout.ResumeOverlap);
        std::vector<Button> buttons = GameButtons(app);
        std::vector<int> rows = ActionRows((int)buttons.size(), width >= 400);
        int columns = QuickSlotColumns(width, layout.SideBySide), cardRows = QUICK_SLOTS / columns;
        float cardWidth = (width - SLOT_GAP * (columns - 1)) / columns;
        GameTabHeights heights;
        if (layout.SideBySide)
        {
            bool isOneLine = PauseSlots::DateFits(app, app.Px(cardWidth), SlotDates::Brief);
            heights = FitGameTab(cardRows > 1 ? height - SCROLL_PEEK : height, layout.ResumeHeight, (int)rows.size(), cardWidth,
                PauseSlots::LabelHeight(isOneLine ? 1 : 2), PauseSlots::LabelHeight(1));
        }
        else
            heights = StackedGameTab(height, layout.ResumeHeight, (int)rows.size(), cardWidth, cardRows);

        float shrunk = heights.Resume / layout.ResumeHeight;
        if (ResumeButton(app, "##resume", "Resume", app.Px(full), heights.Resume, layout.ResumeSize * shrunk,
                layout.SideBySide ? (app.UsingPad() ? "START" : "ESC") : nullptr, true) && !app.Busy)
            app.CloseAll();

        float y = pos.y + app.Px(heights.Resume + heights.Gap);
        size_t next = 0;
        for (size_t row = 0; row < rows.size(); row++)
        {
            float buttonWidth = app.Px((width - PAUSE_BUTTON_GAP * (rows[row] - 1)) / rows[row]);
            for (int i = 0; i < rows[row]; i++)
            {
                const Button& button = buttons[next++];
                ImGui::SetCursorScreenPos(ImVec2(left + i * (buttonWidth + app.Px(PAUSE_BUTTON_GAP)), y));
                if (ActionButton(app, button.Id, button.Text, ImVec2(buttonWidth, app.Px(heights.Buttons[row])), button.IsDanger) && !app.Busy)
                    button.OnPress(*this, app);
            }
            y += app.Px(heights.Buttons[row] + (row + 1 < rows.size() ? heights.ButtonGap : heights.Gap));
        }
        if (HasStates(app))
            DrawQuickSlots(app, layout, heights, ImVec2(left, y), columns, cardWidth);
    }

    void DrawQuickSlots(App& app, const PauseLayout& layout, const GameTabHeights& heights, ImVec2 pos, int columns, float cardWidth)
    {
        SlotCardSpec card;
        card.Size = ImVec2(app.Px(cardWidth), std::floor(app.Px(heights.Card)));
        if (!heights.ShowsDates)
            card.Dates = SlotDates::None;
        else if (layout.SideBySide && !PauseSlots::DateFits(app, card.Size.x, SlotDates::Full))
            card.Dates = SlotDates::Brief;
        for (int i = 0; i < QUICK_SLOTS; i++)
        {
            card.Number = i;
            ImGui::SetCursorScreenPos(ImVec2(pos.x + (i % columns) * (card.Size.x + app.Px(SLOT_GAP)),
                pos.y + (i / columns) * (card.Size.y + app.Px(SLOT_GAP))));
            if (!Slots.Card(app, card).Pressed || app.Busy || !Slots.IsListed())
                continue;
            if (Slots.Exists(i) && !IsHardcore(app))
                Slots.Load(app, i);
            else
                OpenStates(true, i);
        }
    }

    // ---- Tools and System

    static std::vector<Row> ToolRows(App& app)
    {
        Host& host = app.GetHost();
        std::vector<Row> rows;
        if (!IsHardcore(app) && host.CheatRom && host.CheatRom())
            rows.push_back({"##cheats", "Cheats", "Codes for this game", [](PauseScreen&, App& app) { app.Push(MakeGameCheatsScreen(*app.GetHost().CheatRom())); }});
        // while this session loaded a script, even once they're all switched off (the app's filterRomPauseMenuOption)
        if (!IsHardcore(app) && host.Lua && host.Lua->HasScripts())
            rows.push_back({"##mods", "Mods", "Scripts running with this game", [](PauseScreen&, App& app) { app.Push(MakeModsScreen()); }});
        // while the RetroAchievements session has a game with achievements
        if (HasAchievementList(host))
            rows.push_back({"##achievements", "Achievements", "RetroAchievements progress",
                [](PauseScreen&, App& app) { app.Push(MakeAchievementsScreen()); }});
        rows.push_back({"##overlay", "Performance overlay", "FPS, CPU, GPU, RAM and temperature", [](PauseScreen&, App& app)
        {
            bool isOn = app.GetHost().Settings->GetBool("perf_overlay_enabled", false);
            app.GetHost().ChangeSetting("perf_overlay_enabled", picojson::value(!isOn));
        }, host.Settings->GetBool("perf_overlay_enabled", false)});
        if (std::optional<std::string> id = host.Input && host.GameKeyMapping ? host.GameKeyMapping() : std::nullopt)
        {
            const Frontend::MappingSet* set = host.Input->FindSet(*id);
            rows.push_back({"##keymapping", "Key mapping", set ? set->Name.c_str() : id->empty() ? "Default" : GONE_KEY_PROFILE,
                [](PauseScreen&, App& app) { app.Push(MakeKeyProfilesScreen(KeyProfilesFor::InGame)); }});
        }
        // one screen: no second window, and the layouts are the DS's
        if (IsGba(app))
            return rows;
        // gamescope shows one window
        if (!Frontend::IsUnderGamescope() && host.IsDetached && host.SetDetached)
            rows.push_back({"##detach", "Detached screens", "Each screen in its own window",
                [](PauseScreen&, App& app) { app.GetHost().SetDetached(!app.GetHost().IsDetached()); }, host.IsDetached()});
        const Frontend::LayoutChoice* inUse = host.Layouts && host.LayoutInUse ? host.Layouts->Find(host.LayoutInUse()) : nullptr;
        rows.push_back({"##layout", "Layout", inUse ? inUse->DisplayName.c_str() : "",
            [](PauseScreen&, App& app) { app.Push(MakeLayoutsScreen(LayoutsFor::InGame)); }});
        // the layout in use in the layout editor; a built-in one can't change, so a new layout starts from what it shows
        bool isBuiltIn = inUse && inUse->BuiltIn != Frontend::BuiltInLayout::None;
        rows.push_back({"##editlayout", isBuiltIn ? "New layout from this one" : "Edit layout", "Place and size of the screens",
            [](PauseScreen&, App& app) { (void)OpenLayoutEditor(app, {LayoutEditorOpen::What::InUse, ""}); }});
        return rows;
    }

    static std::vector<Row> SystemRows()
    {
        return {
            {"##settings", "Settings", "Video, audio and controls", [](PauseScreen&, App& app) { app.Push(MakeSettingsScreen()); }},
            {"##reset", "Reset", "Restart the game from the top", [](PauseScreen&, App& app)
            {
                if (app.GetHost().Reset)
                    app.GetHost().Reset();
                app.CloseAll();
                app.Toast("Reset");
            }},
            {"##tostart", "Exit", "Back to the game list", ExitGame},
            {"##quit", "Quit melonadeDS", "Close the program", [](PauseScreen&, App& app)
            {
                if (app.GetHost().Quit)
                    app.GetHost().Quit();
            }},
        };
    }

    void DrawRows(App& app, const std::vector<Row>& rows, const PauseLayout& layout, float height)
    {
        for (size_t i = 0; i < rows.size(); i++)
        {
            const Row& row = rows[i];
            FlatRowSpec spec;
            spec.Title = row.Title;
            spec.Summary = row.Summary;
            spec.End = row.On ? RowEnd::Toggle : RowEnd::Arrow;
            spec.On = row.On.value_or(false);
            spec.Height = layout.SideBySide ? FitMenuRow(layout.RowHeight, height) : layout.RowHeight;
            if (FlatRow(app, row.Id, spec, i == 0).Pressed && !app.Busy)
                row.OnPress(*this, app);
        }
    }

    PauseTab Current;
    bool IsSaving;
    bool HasDrawn = false;
    Motion Shear {MotionKind::Shear};
    FrozenFrame Frame;
    PauseSlots Slots;
    StatesTab States;
};

}

std::unique_ptr<Screen> MakePauseScreen()
{
    return std::make_unique<PauseScreen>();
}

std::unique_ptr<Screen> MakeStatesScreen(bool save)
{
    return std::make_unique<PauseScreen>(PauseTab::States, save);
}

std::unique_ptr<Screen> MakePendingUnlocksQuestion(std::function<void()> stop)
{
    printf("ui: ask stop with unlocks pending\n");
    fflush(stdout);
    QuestionSpec question;
    question.Id = "ra/pending";
    question.Title = "Some unlocks haven't reached RetroAchievements yet.";
    question.Body = "Stop now and they're lost.";
    question.Yes = "Stop anyway";
    question.No = "Keep playing";
    question.IsYesDanger = true;
    question.Accept = [stop = std::move(stop)](App&) { stop(); };
    return MakeQuestionScreen(std::move(question));
}

}
