// The home screen: the controls, sort, filter, search, focus and the menu; the views are in LibraryListGrid.cpp and LibraryMosaic.cpp.
#include <algorithm>
#include <optional>

#include "imgui_internal.h"
#include "Icons.h"
#include "LibraryScreen.h"
#include "MetadataSync.h"
#include "PosixCompat.h"
#include "Screens.h"
#include "Settings.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

struct SortOption { const char* Mode; const char* Order; const char* Name; };
// the app's SortingMode and SortingOrder (alphabetically ascending by default, recently played descending)
const SortOption kSorts[] = {
    {"alphabetically", "ascending", "Title A\xe2\x80\x93Z"},
    {"alphabetically", "descending", "Title Z\xe2\x80\x93" "A"},
    {"recently_played", "descending", "Recently played"},
    {"recently_played", "ascending", "Least recently played"},
};
constexpr int kSortCount = 4;
const char* const kFilters[] = {"All", "Played", "Not played"};
// rom_list_view_mode's values, the app's (its RomListViewMode, lowercased)
const char* const kViews[] = {"list", "grid", "mosaic"};
const char* const kViewNames[] = {"List", "Grid", "Mosaic"};
constexpr int kViewCount = 3;
// how long confirm (or the mouse) is held on a tile for the game's settings instead of its details
constexpr double kHoldSeconds = 0.5;

// a pill in the controls row: outlined, or filled when [selected] (M3's filter chip)
bool Chip(App& app, const char* id, ImWchar icon, const std::string& label, bool selected, float maxWidth = 0)
{
    const Palette& p = app.Colors();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float h = app.Px(44);
    float chrome = app.Px(14 + 24 + 8 + 18);
    std::string text = maxWidth > 0 && !label.empty() ? Ellipsize(app, app.Medium, 16, label, maxWidth - chrome) : label;
    ImVec2 ts = TextSize(app, app.Medium, 16, text.c_str());
    // (an icon alone on a narrow window)
    float w = text.empty() ? app.Px(56) : chrome + ts.x;
    bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    app.TrackFocus(false);
    bool focused = ImGui::IsItemFocused(), hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 max(pos.x + w, pos.y + h);
    float r = app.Px(12);
    ImU32 base = selected || focused ? p.SecondaryContainer : p.Surface;
    ImU32 on = selected || focused ? p.OnSecondaryContainer : p.OnSurfaceVariant;
    ImU32 bg = held ? Blend(base, on, 0.12f) : hovered ? Blend(base, on, 0.08f) : base;
    draw->AddRectFilled(pos, max, bg, r);
    if (!selected && !focused)
        draw->AddRect(pos, max, p.Outline, r, std::max(1.f, app.Px(1.5f)));
    if (focused)
        FocusRing(app, draw, pos, max, r);
    if (text.empty())
    {
        IconAt(app, icon, 22, ImVec2(pos.x + w / 2, pos.y + h / 2), on);
        return pressed;
    }
    IconAt(app, icon, 22, ImVec2(pos.x + app.Px(14 + 12), pos.y + h / 2), on);
    TextAt(app, app.Medium, 16, ImVec2(pos.x + app.Px(14 + 24 + 8), pos.y + (h - ts.y) / 2), on, text.c_str());
    return pressed;
}

// List | Grid | Mosaic: a segment each; returns the one chosen, or -1
int Segmented(App& app, const char* const* labels, const ImWchar* icons, int count, int selected)
{
    const Palette& p = app.Colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 start = ImGui::GetCursorScreenPos();
    float h = app.Px(44), r = h / 2;
    float x = start.x;
    int chosen = -1;
    std::vector<float> edges {x};
    for (int i = 0; i < count; i++)
    {
        bool iconOnly = !labels[i][0];
        ImVec2 ts = TextSize(app, app.Medium, 16, labels[i]);
        float w = iconOnly ? app.Px(60) : app.Px(18 + 22 + 8 + 20) + ts.x;
        ImGui::SetCursorScreenPos(ImVec2(x, start.y));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##segment", ImVec2(w, h), ImGuiButtonFlags_EnableNav))
            chosen = i;
        app.TrackFocus(false);
        ImGui::PopID();
        bool focused = ImGui::IsItemFocused(), hovered = ImGui::IsItemHovered();
        bool on = i == selected;
        ImDrawFlags corners = i == 0 ? ImDrawFlags_RoundLeft : i == count - 1 ? ImDrawFlags_RoundRight : ImDrawFlags_RoundNone;
        ImU32 base = on ? p.SecondaryContainer : p.Surface;
        ImU32 fg = on ? p.OnSecondaryContainer : p.OnSurface;
        draw->AddRectFilled(ImVec2(x, start.y), ImVec2(x + w, start.y + h), hovered || focused ? Blend(base, fg, 0.08f) : base, r, corners);
        if (iconOnly)
            IconAt(app, icons[i], 22, ImVec2(x + w / 2, start.y + h / 2), fg);
        else
        {
            IconAt(app, on ? Icon::Check : icons[i], 20, ImVec2(x + app.Px(18 + 11), start.y + h / 2), fg);
            TextAt(app, app.Medium, 16, ImVec2(x + app.Px(18 + 22 + 8), start.y + (h - ts.y) / 2), fg, labels[i]);
        }
        if (focused)
            FocusRing(app, draw, ImVec2(x, start.y), ImVec2(x + w, start.y + h), i == 0 || i == count - 1 ? r : 0);
        x += w;
        edges.push_back(x);
    }
    // the outline over the segments, with the lines between them
    ImU32 line = p.Outline;
    float t = std::max(1.f, app.Px(1.5f));
    draw->AddRect(start, ImVec2(x, start.y + h), line, r, t);
    for (size_t i = 1; i + 1 < edges.size(); i++)
        draw->AddLine(ImVec2(edges[i], start.y), ImVec2(edges[i], start.y + h), line, t);
    ImGui::SetCursorScreenPos(ImVec2(x, start.y));
    return chosen;
}

// a round icon button
bool IconButton(App& app, const char* id, ImWchar icon, float d)
{
    const Palette& p = app.Colors();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(d, d), ImGuiButtonFlags_EnableNav);
    app.TrackFocus(false);
    bool focused = ImGui::IsItemFocused(), hovered = ImGui::IsItemHovered();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 c(pos.x + d / 2, pos.y + d / 2);
    if (focused)
        draw->AddCircleFilled(c, d / 2, p.SecondaryContainer);
    else if (hovered)
        draw->AddCircleFilled(c, d / 2, WithAlpha(p.OnSurface, 0.08f));
    if (focused)
        draw->AddCircle(c, d / 2 + app.Px(4), p.Primary, 0, std::max(2.f, IM_ROUND(app.Px(3))));
    IconAt(app, icon, 26, c, focused ? p.OnSecondaryContainer : p.OnSurfaceVariant);
    return pressed;
}

}

std::string LowerAscii(std::string text)
{
    for (char& c : text)
        c = (char)tolower((unsigned char)c);
    return text;
}

bool LibraryScreen::Back(App&)
{
    if (MenuOpen)
        CloseMenu();
    // the root: nothing to go back to
    return true;
}

void LibraryScreen::Tab(App& app, int direction)
{
    if (MenuOpen)
        return;
    SetView(app, (View(app) + direction + kViewCount) % kViewCount);
}

void LibraryScreen::MenuButton(App&)
{
    // Start / Guide: the menu, or closed again
    if (MenuOpen)
        CloseMenu();
    else
        OpenMenu();
}

void LibraryScreen::Clear(App& app)
{
    // X: the search cleared
    if (!MenuOpen && !Query.empty())
    {
        Query.clear();
        app.Toast("Search cleared");
    }
}

void LibraryScreen::Draw(App& app)
{
    const Palette& p = app.Colors();
    Host& host = app.GetHost();
    Frontend::Library* lib = host.Library;
    ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float pad = app.Px(40), footer = FooterHeight(app);
    if (lib)
        lib->EnsureScanned();
    if (!SavedFocusRead && host.Settings)
    {
        // the game focused last time (its path), until another one is
        SavedFocus = host.Settings->GetString("desktop_library_focus", "");
        SavedFocusRead = true;
    }
    Frontend::Library::Progress progress = lib ? lib->GetProgress() : Frontend::Library::Progress();
    Rebuild(app);
    if (!SavedFocusSettled)
    {
        // Focus the last-focused game once the list has it; the first scan publishes games bit by bit.
        bool found = std::any_of(Visible.begin(), Visible.end(), [&](const LibraryEntry* e) { return _stricmp(e->Path.c_str(), SavedFocus.c_str()) == 0; });
        if (found && FocusedRom && !MenuOpen)
        {
            FocusedRom = 0;
            if (lib)
                lib->LastFocused = 0;
            WantFocus = true;
            FocusId = 0;
        }
        if (SavedFocus.empty() || found || (progress.Scanned && lib && !lib->Busy()))
            SavedFocusSettled = true;
    }
    size_t total = Source ? Source->size() : 0;
    std::vector<std::string> folders = host.Settings ? host.Settings->GetStringList("rom_search_dirs") : std::vector<std::string>();

    // When the content changes, its default item takes the focus, except after a search or filter.
    int shape = !Visible.empty() ? 0 : progress.Scanning ? 1 : total > 0 ? 2 : folders.empty() ? 3 : 4;
    if (shape != Shape && Shape != -1 && shape != 1 && shape != 2 && Shape != 2 && !MenuOpen)
    {
        WantFocus = true;
        FocusId = 0;
    }
    Shape = shape;

    // --open library/details, library/settings or library/settings/mods: the first game's, once the scan is done
    if (OpenFirst != LibraryOpen::None && lib && !lib->Busy() && progress.Scanned)
    {
        LibraryOpen open = OpenFirst;
        OpenFirst = LibraryOpen::None;
        if (!Visible.empty())
        {
            FocusedRom = Visible[0]->Id;
            if (open == LibraryOpen::Details)
                app.Push(MakeGameDetailsScreen(*Visible[0]));
            else
                app.Push(MakeGameSettingsScreen(*Visible[0], open == LibraryOpen::SettingsMods));
        }
    }

    bool menu = MenuOpen;
    if (menu && MenuFocus)
    {
        MenuFocus = false;
        WantFocus = true;
        FocusId = 0;
    }
    if (menu)
        ImGui::BeginDisabled();

    // the app bar: the name, and what the library is doing on the right
    float mark = app.Px(44);
    ImVec2 m0(win.x + pad, win.y + app.Px(22));
    draw->AddRectFilled(m0, ImVec2(m0.x + mark, m0.y + mark), p.PrimaryContainer, app.Px(12));
    IconAt(app, Icon::VideogameAsset, 28, ImVec2(m0.x + mark / 2, m0.y + mark / 2), p.OnPrimaryContainer);
    ImVec2 name = TextSize(app, app.Medium, 28, "melonade");
    TextAt(app, app.Medium, 28, ImVec2(m0.x + mark + app.Px(14), m0.y + (mark - name.y) / 2), p.OnSurface, "melonade");
    TextAt(app, app.Medium, 28, ImVec2(m0.x + mark + app.Px(14) + name.x, m0.y + (mark - name.y) / 2), p.Primary, "DS");
    std::string status;
    if (progress.Preparing)
        status = "Unpacking " + progress.PreparingName + "\xe2\x80\xa6";
    else if (progress.Scanning && progress.Found > 0)
        status = "Scanning " + std::to_string(progress.Done) + " of " + std::to_string(progress.Found);
    else if (progress.Scanning)
        status = "Looking for games\xe2\x80\xa6";
    else if (total > 0)
        status = std::to_string(total) + (total == 1 ? " game" : " games");
    // the metadata sync at work (Settings > Library says what it's doing)
    bool syncing = !progress.Scanning && !progress.Preparing && total > 0 && host.Metadata && host.Metadata->GetStatus().Running;
    if (syncing)
        status += "  \xc2\xb7  Getting details and art\xe2\x80\xa6";
    if (!status.empty())
    {
        float room = win.x + size.x - pad - (m0.x + mark + app.Px(200));
        std::string fitted = Ellipsize(app, app.Regular, 16, status, std::max(room, app.Px(60)));
        ImVec2 s = TextSize(app, app.Regular, 16, fitted.c_str());
        float sx = win.x + size.x - pad - s.x;
        TextAt(app, app.Regular, 16, ImVec2(sx, m0.y + (mark - s.y) / 2), p.OnSurfaceVariant, fitted.c_str());
        if (progress.Scanning || progress.Preparing || syncing)
            IconAt(app, Icon::Sync, 20, ImVec2(sx - app.Px(16), m0.y + mark / 2), p.Primary);
    }

    // the controls: view, sort, filter, search, and the menu on the right
    float rowY = win.y + app.Px(88);
    ImGui::SetCursorScreenPos(ImVec2(win.x + pad, rowY));
    // a narrow window: the controls as icons
    bool compact = size.x < app.Px(980);
    const char* views[] = {compact ? "" : kViewNames[0], compact ? "" : kViewNames[1], compact ? "" : kViewNames[2]};
    const ImWchar viewIcons[] = {Icon::ViewList, Icon::GridView, Icon::Mosaic};
    int current = View(app);
    int view = Segmented(app, views, viewIcons, kViewCount, current);
    if (view >= 0)
        SetView(app, view);
    float gap = app.Px(12);
    float menuD = app.Px(44);
    float right = win.x + size.x - pad - menuD - gap;
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x + gap, rowY));
    int sort = SortIndex(app);
    if (Chip(app, "##sort", Icon::Sort, compact ? std::string() : std::string("Sort: ") + kSorts[sort].Name, false, std::max(app.Px(120), right - ImGui::GetCursorScreenPos().x)))
        SetSort(app, (sort + 1) % kSortCount);
    ImGui::SameLine(0, gap);
    if (Chip(app, "##filter", Icon::FilterList, compact ? std::string() : Filter ? std::string(kFilters[Filter]) : std::string("Filter"), Filter != 0,
            std::max(app.Px(110), right - ImGui::GetCursorScreenPos().x)))
        Filter = (Filter + 1) % 3;
    ImGui::SameLine(0, gap);
    bool searchFocused = false;
    if (Chip(app, "##search", Icon::Search, compact ? std::string() : Query.empty() ? std::string("Search") : "\xe2\x80\x9c" + Query + "\xe2\x80\x9d", !Query.empty(),
            std::max(app.Px(110), right - ImGui::GetCursorScreenPos().x)))
        app.OpenKeyboard(&Query, "Search the library", 40);
    searchFocused = ImGui::IsItemFocused();
    ImGui::SetCursorScreenPos(ImVec2(win.x + size.x - pad - menuD, rowY));
    if (IconButton(app, "##menu", Icon::MoreVert, menuD))
        OpenMenu();
    MenuButtonId = ImGui::GetItemID();

    // the scan's progress under the controls
    float top = rowY + app.Px(44) + app.Px(22);
    if (progress.Scanning)
    {
        float y = top - app.Px(10), x0 = win.x + pad, x1 = win.x + size.x - pad;
        float t = std::max(2.f, app.Px(3));
        draw->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + t), p.SurfaceContainerHighest, t);
        if (progress.Found > 0)
            draw->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + (x1 - x0) * std::min(1.f, (float)progress.Done / progress.Found), y + t), p.Primary, t);
    }

    float contentH = win.y + size.y - footer - top;
    bool gamesFocused = false;
    FocusedPart = Part::Tile;
    if (Visible.empty())
        DrawEmpty(app, progress, folders, total, ImVec2(win.x + pad, top), ImVec2(size.x - 2 * pad, contentH));
    else if (current == 2)
        gamesFocused = DrawMosaic(app, ImVec2(win.x + pad, top), ImVec2(size.x - 2 * pad, contentH));
    else if (current == 1)
        gamesFocused = DrawGrid(app, ImVec2(win.x + pad, top), ImVec2(size.x - 2 * pad, contentH));
    else
        gamesFocused = DrawList(app, ImVec2(win.x + pad, top), ImVec2(size.x - 2 * pad, contentH));
    if (menu)
        ImGui::EndDisabled();
    if (menu)
        DrawMenu(app, rowY + app.Px(52));

    if (!gamesFocused)
        LoggedRom = 0;
    if (menu)
        FooterHints(app, {{"A|Enter", "Choose"}, {"B|Esc", "Close"}}, p.SurfaceContainerLowest);
    else if (searchFocused && !Query.empty())
        FooterHints(app, {{"A|Enter", "Edit search"}, {"X|Del", "Clear search"}, {"L/R|Q/W", "View"}}, p.SurfaceContainerLowest);
    else if (gamesFocused && FocusedPart == Part::Continue)
        FooterHints(app, {{"A|Enter", "Continue"}, {"L/R|Q/W", "View"}}, p.SurfaceContainerLowest);
    else if (gamesFocused && FocusedPart == Part::Menu)
        FooterHints(app, {{"A|Enter", "Game settings"}, {"L/R|Q/W", "View"}}, p.SurfaceContainerLowest);
    else if (gamesFocused)
        FooterHints(app, {{"A|Enter", "Details"}, {"Hold A|Hold Enter", "Game settings"}, {"L/R|Q/W", "View"}}, p.SurfaceContainerLowest);
    else
        FooterHints(app, {{"A|Enter", "Select"}, {"L/R|Q/W", "View"}}, p.SurfaceContainerLowest);
}

// 0 list, 1 grid, 2 mosaic (the desktop's default is the grid; the app's, the list)
int LibraryScreen::View(App& app) const
{
    Host& host = app.GetHost();
    std::string mode = host.Settings ? host.Settings->GetString("rom_list_view_mode", "grid") : "grid";
    for (int i = 0; i < kViewCount; i++)
    {
        if (mode == kViews[i])
            return i;
    }
    return 1;
}

void LibraryScreen::SetView(App& app, int view)
{
    Host& host = app.GetHost();
    if (view == View(app))
        return;
    if (host.ChangeSetting)
        host.ChangeSetting("rom_list_view_mode", picojson::value(std::string(kViews[view])));
    // The focus stays on the same game across views; FocusId is kept for the controls.
    WantFocus = true;
    PendingFocus = 0;
    InsideTile = 0;
    printf("ui: library %s\n", kViews[view]);
    fflush(stdout);
}

int LibraryScreen::SortIndex(App& app) const
{
    Host& host = app.GetHost();
    if (!host.Settings)
        return 0;
    std::string mode = host.Settings->GetString("rom_sorting_mode", "alphabetically");
    std::string order = host.Settings->GetString("rom_sorting_order", mode == "recently_played" ? "descending" : "ascending");
    for (int i = 0; i < kSortCount; i++)
    {
        if (mode == kSorts[i].Mode && order == kSorts[i].Order)
            return i;
    }
    return 0;
}

void LibraryScreen::SetSort(App& app, int index)
{
    Host& host = app.GetHost();
    if (!host.ChangeSetting)
        return;
    host.ChangeSetting("rom_sorting_mode", picojson::value(std::string(kSorts[index].Mode)));
    host.ChangeSetting("rom_sorting_order", picojson::value(std::string(kSorts[index].Order)));
}

// the games shown: filtered, searched and sorted again when one of those or the library changed
void LibraryScreen::Rebuild(App& app)
{
    Frontend::Library* lib = app.GetHost().Library;
    std::shared_ptr<const std::vector<LibraryEntry>> entries = lib ? lib->Entries() : nullptr;
    int sort = SortIndex(app);
    if (entries == Source && sort == BuiltSort && Filter == BuiltFilter && Query == BuiltQuery)
        return;
    Source = entries;
    BuiltSort = sort;
    BuiltFilter = Filter;
    BuiltQuery = Query;
    Visible.clear();
    if (!Source)
        return;
    // the app searches the title and the file name
    std::string q = LowerAscii(Query);
    struct Keyed { std::string Name; const LibraryEntry* E; };
    std::vector<Keyed> keyed;
    keyed.reserve(Source->size());
    for (const LibraryEntry& e : *Source)
    {
        if ((Filter == 1 && !e.LastPlayed) || (Filter == 2 && e.LastPlayed))
            continue;
        std::string name = LowerAscii(e.Name());
        if (!q.empty() && name.find(q) == std::string::npos && LowerAscii(e.FileName).find(q) == std::string::npos)
            continue;
        keyed.push_back({std::move(name), &e});
    }
    bool byName = sort <= 1, ascending = std::string(kSorts[sort].Order) == "ascending";
    std::stable_sort(keyed.begin(), keyed.end(), [&](const Keyed& a, const Keyed& b)
    {
        auto byTitle = [&] { return a.Name != b.Name ? a.Name < b.Name : a.E->FileName < b.E->FileName; };
        if (byName)
            return ascending ? byTitle() : (a.Name != b.Name ? a.Name > b.Name : a.E->FileName > b.E->FileName);
        int64_t x = a.E->LastPlayed, y = b.E->LastPlayed;
        // as the app: never played after the played ones (newest first), or before them (oldest first), by title among themselves
        if (!x && !y)
            return byTitle();
        if (!x || !y)
            return ascending ? !x : !y;
        return ascending ? x < y : x > y;
    });
    for (const Keyed& k : keyed)
        Visible.push_back(k.E);
    VisibleGen++;
}

// the game the focus goes to when there's nothing to give it back to: the last one focused (the one just played), else the first
int LibraryScreen::DefaultIndex(App& app) const
{
    Frontend::Library* lib = app.GetHost().Library;
    int64_t want = FocusedRom ? FocusedRom : lib ? lib->LastFocused : 0;
    for (size_t i = 0; i < Visible.size(); i++)
    {
        if (Visible[i]->Id == want)
            return (int)i;
    }
    // the one focused when the app last closed
    if (!want && !SavedFocus.empty())
    {
        for (size_t i = 0; i < Visible.size(); i++)
        {
            if (_stricmp(Visible[i]->Path.c_str(), SavedFocus.c_str()) == 0)
                return (int)i;
        }
    }
    return 0;
}

void LibraryScreen::Focused(App& app, const LibraryEntry& e, Part part)
{
    // said when it moves, for --ui-script checks
    if (LoggedRom != e.Id || LoggedPart != part)
    {
        printf("ui: library focus %s%s\n", e.Name().c_str(), part == Part::Continue ? " (Continue)" : part == Part::Menu ? " (menu button)" : "");
        fflush(stdout);
        LoggedRom = e.Id;
        LoggedPart = part;
    }
    FocusedRom = e.Id;
    FocusedPart = part;
    Host& host = app.GetHost();
    if (host.Library)
        host.Library->LastFocused = e.Id;
    // kept for the next run, written when the settings are next saved (a game starting, the app closing)
    if (host.Settings && SavedFocusSettled && e.Path != SavedFocus)
    {
        SavedFocus = e.Path;
        host.Settings->Set("desktop_library_focus", picojson::value(e.Path), false);
    }
}

void LibraryScreen::Open(App& app, const LibraryEntry& e)
{
    Focused(app, e);
    app.Push(MakeGameDetailsScreen(e));
}

void LibraryScreen::OpenSettings(App& app, const LibraryEntry& e)
{
    printf("ui: game settings of %s\n", e.Name().c_str());
    fflush(stdout);
    app.Push(MakeGameSettingsScreen(e));
}

// After a tile: release opens details, holding kHoldSeconds opens settings.
void LibraryScreen::TilePress(App& app, const LibraryEntry& e)
{
    ImGuiID id = ImGui::GetItemID();
    auto enterDown = [] { return ImGui::IsKeyDown(ImGuiKey_Enter) || ImGui::IsKeyDown(ImGuiKey_KeypadEnter); };
    // (Enter activates an item for one frame, and again as it repeats, so a press of Enter is followed by the key itself)
    if (ImGui::IsItemActivated() && !(PressId == id && PressEnter))
    {
        PressId = id;
        PressStart = ImGui::GetTime();
        PressFired = false;
        PressMouse = GImGui->ActiveIdSource == ImGuiInputSource_Mouse;
        PressEnter = !PressMouse && enterDown();
    }
    if (PressId != id)
        return;
    bool down = PressEnter ? enterDown() : ImGui::IsItemActive();
    if (down && !PressFired && ImGui::GetTime() - PressStart >= kHoldSeconds)
    {
        PressFired = true;
        OpenSettings(app, e);
    }
    else if (!down)
    {
        PressId = 0;
        PressEnter = false;
        if (!PressFired && (!PressMouse || ImGui::IsItemHovered()))
            Open(app, e);
    }
}

// after an item: the focus it was to get (PendingFocus), now that it's there
void LibraryScreen::ClaimFocus()
{
    if (!PendingFocus || ImGui::GetItemID() != PendingFocus)
        return;
    ImGui::SetFocusID(PendingFocus, ImGui::GetCurrentWindow());
    GImGui->NavCursorVisible = true;
    GImGui->NavHighlightItemUnderNav = true;
    ImGui::ScrollToItem();
    PendingFocus = 0;
}

// a child the games scroll in, with room for the focus ring; [width] the games' width
void LibraryScreen::BeginGames(App& app, const char* id, ImVec2 pos, float width, float height)
{
    float ring = app.Px(12);
    ImGui::SetCursorScreenPos(ImVec2(pos.x - ring, pos.y - ring));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ring, ring));
    ImGui::BeginChild(id, ImVec2(width + 2 * ring, height + ring), ImGuiChildFlags_NavFlattened | ImGuiChildFlags_AlwaysUseWindowPadding);
}

void LibraryScreen::EndGames()
{
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

// nothing to show: why, and what to do about it
void LibraryScreen::DrawEmpty(App& app, const Frontend::Library::Progress& progress, const std::vector<std::string>& folders, size_t total,
    ImVec2 pos, ImVec2 area)
{
    const Palette& p = app.Colors();
    float width = std::min(area.x, app.Px(620));
    float x = pos.x + (area.x - width) / 2, y = pos.y + app.Px(24);
    ImWchar icon = Icon::CreateNewFolder;
    std::string heading, text;
    enum class Action { AddFolder, Rescan, ShowAll, None };
    std::vector<Action> actions;
    if (total > 0)
    {
        icon = Icon::Search;
        if (!Query.empty())
        {
            heading = "No games match \xe2\x80\x9c" + Query + "\xe2\x80\x9d";
            text = Filter ? "The search looks at the titles and file names of the games the filter shows." : "The search looks at the titles and file names.";
        }
        else if (Filter == 1)
        {
            heading = "Nothing played yet";
            text = "Games you play show up here.";
        }
        else
        {
            heading = "Everything here has been played";
            text = "There are no games you haven't played.";
        }
        actions = {Action::ShowAll};
    }
    else if (progress.Scanning)
    {
        icon = Icon::Sync;
        heading = "Looking for games\xe2\x80\xa6";
        text = progress.Found > 0 ? "Reading " + progress.Current : "Going through your ROM folders.";
    }
    else if (folders.empty())
    {
        heading = "Add a ROM folder";
        text = "The library shows the games in the folders you add and their subfolders: .nds and .dsi files, and .zip and .7z archives "
               "with one in them.";
        actions = {Action::AddFolder};
    }
    else
    {
        icon = Icon::Folder;
        heading = "No games in your ROM folders";
        text = "No .nds or .dsi files, or .zip or .7z archives with one in them, were found in " + std::to_string(folders.size())
            + (folders.size() == 1 ? " folder." : " folders.");
        actions = {Action::AddFolder, Action::Rescan};
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float d = app.Px(72);
    draw->AddRectFilled(ImVec2(x, y), ImVec2(x + d, y + d), p.SecondaryContainer, app.Px(20));
    IconAt(app, icon, 40, ImVec2(x + d / 2, y + d / 2), p.OnSecondaryContainer);
    y += d + app.Px(20);
    ImVec2 h = TextAt(app, app.Medium, 26, ImVec2(x, y), p.OnSurface, heading.c_str(), width);
    y += h.y + app.Px(10);
    ImVec2 t = TextAt(app, app.Regular, 17, ImVec2(x, y), p.OnSurfaceVariant, text.c_str(), width);
    y += t.y + app.Px(28);
    Host& host = app.GetHost();
    bool first = true;
    for (Action action : actions)
    {
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        bool chosen = false;
        switch (action)
        {
        case Action::AddFolder:
            chosen = BigButton(app, "##addfolder", Icon::CreateNewFolder, "Add a ROM folder", nullptr, true, app.Px(380), first);
            if (chosen)
                AddFolder(app);
            break;
        case Action::Rescan:
            chosen = BigButton(app, "##rescan", Icon::Refresh, "Rescan the library", nullptr, false, app.Px(380), first);
            if (chosen && host.Library)
                host.Library->Rescan();
            break;
        case Action::ShowAll:
            chosen = BigButton(app, "##showall", Icon::FilterList, "Show all games", nullptr, true, app.Px(380), first);
            if (chosen)
            {
                Query.clear();
                Filter = 0;
            }
            break;
        default:
            break;
        }
        first = false;
        y += ImGui::GetItemRectSize().y + app.Px(14);
    }
    // a game file outside the folders still opens
    if (total == 0 && !progress.Scanning)
    {
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        if (BigButton(app, "##openrom", Icon::FolderOpen, "Open ROM", ".nds, .dsi, .zip or .7z file", false, app.Px(380), actions.empty()))
            host.OpenRom();
    }
}

void LibraryScreen::AddFolder(App& app)
{
    Host& host = app.GetHost();
    if (host.Hidden || !host.PickFolder)
    {
        app.Toast("The folder picker doesn't open in a hidden run");
        return;
    }
    std::vector<std::string> folders = host.Settings ? host.Settings->GetStringList("rom_search_dirs") : std::vector<std::string>();
    host.PickFolder(folders.empty() ? "" : folders.back(), [ui = &app, folders](const std::string& picked)
    {
        for (const std::string& f : folders)
        {
            if (Frontend::Library::SameFolder(f, picked))
            {
                ui->Toast("That folder is in the library already");
                return;
            }
        }
        picojson::array list;
        for (const std::string& f : folders)
            list.emplace_back(f);
        list.emplace_back(picked);
        if (ui->GetHost().ChangeSetting)
            ui->GetHost().ChangeSetting("rom_search_dirs", picojson::value(list));
    });
}

void LibraryScreen::OpenMenu()
{
    // the focus moves into it next frame, once the games under it are disabled (this frame's would take it)
    MenuOpen = true;
    MenuFocus = true;
    printf("ui: library menu\n");
    fflush(stdout);
}

void LibraryScreen::CloseMenu()
{
    MenuOpen = false;
    WantFocus = true;
    FocusId = MenuButtonId;
}

void LibraryScreen::DrawMenu(App& app, float y)
{
    const Palette& p = app.Colors();
    Host& host = app.GetHost();
    ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    // over the whole screen, dimming it; a click outside the panel closes it
    ImGui::SetCursorScreenPos(win);
    ImGui::BeginChild("##menuscrim", size, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(win, ImVec2(win.x + size.x, win.y + size.y), WithAlpha(p.Scrim, 0.32f));
    float panelW = std::min(app.Px(360), size.x - 2 * app.Px(16));
    float padIn = app.Px(10);
    float panelH = 5 * (app.Px(52) + app.Px(4)) + 2 * padIn;
    ImVec2 p0(win.x + size.x - app.Px(40) - panelW, y);
    ImVec2 p1(p0.x + panelW, p0.y + panelH);
    draw->AddRectFilled(ImVec2(p0.x, p0.y + app.Px(2)), ImVec2(p1.x, p1.y + app.Px(4)), WithAlpha(p.Scrim, 0.25f), app.Px(20));
    draw->AddRectFilled(p0, p1, p.SurfaceContainer, app.Px(20));
    if (ImGui::IsMouseClicked(0) && !ImGui::IsMouseHoveringRect(p0, p1, false))
        CloseMenu();
    ImGui::SetCursorScreenPos(p0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padIn, padIn));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, app.Px(4)));
    ImGui::BeginChild("##menupanel", ImVec2(panelW, panelH), ImGuiChildFlags_NavFlattened | ImGuiChildFlags_AlwaysUseWindowPadding,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
    enum class Item { None, OpenRom, Folders, Rescan, Settings, Quit } choice = Item::None;
    if (MenuRow(app, "##m_open", Icon::FolderOpen, "Open ROM\xe2\x80\xa6", nullptr, true)) choice = Item::OpenRom;
    if (MenuRow(app, "##m_folders", Icon::Folder, "ROM folders", nullptr)) choice = Item::Folders;
    if (MenuRow(app, "##m_rescan", Icon::Refresh, "Rescan the library", nullptr)) choice = Item::Rescan;
    if (MenuRow(app, "##m_settings", Icon::Settings, "Settings", nullptr)) choice = Item::Settings;
    if (MenuRow(app, "##m_quit", Icon::Power, "Quit", nullptr)) choice = Item::Quit;
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::EndChild();
    if (choice != Item::None)
        CloseMenu();
    switch (choice)
    {
    case Item::OpenRom: host.OpenRom(); break;
    case Item::Folders: app.Push(MakeSettingsScreen("library")); break;
    case Item::Rescan:
        if (host.Library)
            host.Library->Rescan();
        app.Toast("Scanning the ROM folders again");
        break;
    case Item::Settings: app.Push(MakeSettingsScreen()); break;
    case Item::Quit: host.Quit(); break;
    default: break;
    }
}

std::unique_ptr<Screen> MakeLibraryScreen(LibraryOpen open)
{
    return std::make_unique<LibraryScreen>(open);
}

}
