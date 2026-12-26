// The home screen: its keys, the games shown and their order, the focus, the search and the controls; its parts are in the Library*.cpp files.
#include "LibraryScreen.h"

#include <algorithm>
#include <cmath>

#include "imgui_internal.h"
#include "LibraryText.h"
#include "MetadataSync.h"
#include "PauseMenu.h"
#include "PosixCompat.h"
#include "Settings.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

struct SortOption { const char* Mode; const char* Order; const char* Name; };
// the app's SortingMode and SortingOrder, for each mode the order it starts with first
const SortOption SORTS[] = {
    {"alphabetically", "ascending", "A to Z"},
    {"alphabetically", "descending", "Z to A"},
    {"recently_played", "descending", "Recently played"},
    {"recently_played", "ascending", "Least recently played"},
};
constexpr int SORT_COUNT = 4;
const char* const FILTERS[] = {"All", "Played", "Not played"};
// rom_list_view_mode: the app calls the big picture its grid, which an old mosaic opens too
const char* const LIST_VIEW = "list";
const char* const ART_VIEW = "grid";

constexpr float WIDE_TOP = 16, LOW_TOP = 12, TALL_TOP = 12;
constexpr float TITLE_HEIGHT = 42, TITLE_GAP = 12;
// the buttons of a wide window, as wide as the app's tabs under them are
constexpr float WIDE_BUTTONS = 330;
// a tall window's status, title and PLAY under the list
constexpr float LIST_INFO = 78, LIST_PLAY = 76;
// a wide window's button for the game's settings, under PLAY
constexpr float SETTINGS_ROW = 48;
// what the hints take: all of them, without the held A, and the few of a narrow window
constexpr float ALL_HINTS = 615, SOME_HINTS = 485;
// a second press on the way into a game must not start it twice
constexpr double START_PAUSE = 1;

enum class ControlIcon { Find, Sort, List, Art, More };

// the app's ic_library_* drawings: lines in a box of 24 units
void ControlIconAt(App& app, ControlIcon icon, ImVec2 middle, ImU32 color)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float unit = app.Px(22) / 24, width = LineWidth(app, 2 * 22 / 24.f);
    ImVec2 at = Snap(app, ImVec2(middle.x - 12 * unit, middle.y - 12 * unit));
    auto line = [&](std::initializer_list<ImVec2> points, bool isClosed = false)
    {
        ImVec2 path[8];
        int count = 0;
        for (const ImVec2& p : points)
            path[count++] = ImVec2(Snap(app, at.x + p.x * unit) + width / 2, Snap(app, at.y + p.y * unit) + width / 2);
        draw->AddPolyline(path, count, color, width, isClosed ? ImDrawFlags_Closed : ImDrawFlags_None);
    };
    // a straight stroke, on whole pixels
    auto bar = [&](float x, float y, float w, float h, float stroke = 0)
    {
        stroke = std::max(stroke, width);
        ImVec2 min(Snap(app, at.x + x * unit), Snap(app, at.y + y * unit));
        FillAt(draw, min, ImVec2(min.x + (w > 0 ? Snap(app, w * unit) : stroke), min.y + (h > 0 ? Snap(app, h * unit) : stroke)), color);
    };
    switch (icon)
    {
    case ControlIcon::Find:
        line({{7, 4}, {14, 4}, {17, 7}, {17, 14}, {14, 17}, {7, 17}, {4, 14}, {4, 7}}, true);
        line({{15.5f, 15.5f}, {21, 21}});
        break;
    case ControlIcon::Sort:
        line({{7, 4}, {7, 19}});
        line({{3, 15}, {7, 19}, {11, 15}});
        line({{17, 20}, {17, 5}});
        line({{13, 9}, {17, 5}, {21, 9}});
        break;
    case ControlIcon::List:
        for (float y : {5.f, 11.f, 17.f})
        {
            bar(3, y, 3, 0);
            bar(9, y, 12, 0);
        }
        break;
    case ControlIcon::Art:
        for (float x : {4.f, 14.f})
        {
            for (float y : {4.f, 14.f})
                BoxAt(app, ImVec2(at.x + (x - 1) * unit, at.y + (y - 1) * unit), ImVec2(at.x + (x + 7) * unit, at.y + (y + 7) * unit), {0, color, 2 * 22 / 24.f});
        }
        break;
    case ControlIcon::More:
        for (float y : {4.f, 10.5f, 17.f})
            bar(10.5f, y, 0, 3, LineWidth(app, 3 * 22 / 24.f));
        break;
    }
}

}

bool TakeMove(bool isFocused, ImGuiDir dir)
{
    ImGuiContext& g = *GImGui;
    if (!isFocused || !g.NavMoveSubmitted || g.NavMoveDir != dir)
        return false;
    ImGui::NavMoveRequestCancel();
    return true;
}

// ---- keys

bool LibraryScreen::Back(App&)
{
    if (IsSortOpen)
        CloseSort();
    else if (IsSearching)
        CloseSearch();
    // the root: nothing to go back to
    return true;
}

void LibraryScreen::Tab(App& app, int)
{
    if (!IsSortOpen && HasLibrary(app))
        SetView(app, !IsList(app));
}

void LibraryScreen::MenuButton(App& app)
{
    if (!IsSortOpen)
        OpenMenu(app);
}

void LibraryScreen::Extra(App& app)
{
    if (IsSortOpen)
        CloseSort();
    else if (HasLibrary(app))
        OpenSort();
}

void LibraryScreen::Clear(App& app)
{
    // opened by the next frame, as the keyboard's X would type itself into the field
    WantsSearch = !IsSortOpen && HasLibrary(app);
}

void LibraryScreen::DeleteKey(App&)
{
    if (!IsSortOpen && IsSearching)
        CloseSearch();
}

void LibraryScreen::Details(App& app)
{
    const LibraryEntry* game = IsSortOpen ? nullptr : Shown(app);
    if (game)
        app.Push(MakeGameDetailsScreen(*game));
}

// ---- the games shown

bool LibraryScreen::IsList(App& app) const
{
    Host& host = app.GetHost();
    return host.Settings && host.Settings->GetString("rom_list_view_mode", ART_VIEW) == LIST_VIEW;
}

void LibraryScreen::SetView(App& app, bool isList)
{
    Host& host = app.GetHost();
    if (host.ChangeSetting)
        host.ChangeSetting("rom_list_view_mode", picojson::value(std::string(isList ? LIST_VIEW : ART_VIEW)));
    // no wipe from the game shown when the picture was last up
    Top.reset();
    Under.reset();
    RefocusGame();
    printf("ui: library %s\n", isList ? LIST_VIEW : ART_VIEW);
    fflush(stdout);
}

int LibraryScreen::SortIndex(App& app) const
{
    Host& host = app.GetHost();
    if (!host.Settings)
        return 0;
    std::string mode = host.Settings->GetString("rom_sorting_mode", "alphabetically");
    std::string order = host.Settings->GetString("rom_sorting_order", mode == "recently_played" ? "descending" : "ascending");
    for (int i = 0; i < SORT_COUNT; i++)
    {
        if (mode == SORTS[i].Mode && order == SORTS[i].Order)
            return i;
    }
    return 0;
}

void LibraryScreen::SetSort(App& app, int index)
{
    Host& host = app.GetHost();
    if (!host.ChangeSetting)
        return;
    host.ChangeSetting("rom_sorting_mode", picojson::value(std::string(SORTS[index].Mode)));
    host.ChangeSetting("rom_sorting_order", picojson::value(std::string(SORTS[index].Order)));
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
    Places.clear();
    VisibleGen++;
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
    bool byName = sort < 2, ascending = std::string(SORTS[sort].Order) == "ascending";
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
    {
        Places.emplace(k.E->Id, (int)Visible.size());
        Visible.push_back(k.E);
    }
}

// the place of the game shown large: the last one focused, else the one just played or focused when the app last closed, else the first
int LibraryScreen::ShownIndex(App& app)
{
    // results come up from the first while they're typed for
    if (IsTyping && !Query.empty())
        return 0;
    auto place = Places.find(ShownId);
    if (place != Places.end())
        return place->second;
    if (FallbackGen == VisibleGen)
        return Fallback;
    FallbackGen = VisibleGen;
    Fallback = 0;
    if (ShownId)
        return Fallback;
    Frontend::Library* lib = app.GetHost().Library;
    place = Places.find(lib ? lib->LastFocused : 0);
    if (place != Places.end())
        Fallback = place->second;
    else if (!SavedFocus.empty())
    {
        auto saved = std::find_if(Visible.begin(), Visible.end(), [&](const LibraryEntry* e) { return _stricmp(e->Path.c_str(), SavedFocus.c_str()) == 0; });
        Fallback = saved != Visible.end() ? (int)(saved - Visible.begin()) : 0;
    }
    return Fallback;
}

const LibraryScreen::LibraryEntry* LibraryScreen::Shown(App& app)
{
    return Visible.empty() ? nullptr : Visible[ShownIndex(app)];
}

std::vector<std::string> LibraryScreen::Folders(App& app) const
{
    Host& host = app.GetHost();
    return host.Settings ? host.Settings->GetStringList("rom_search_dirs") : std::vector<std::string>();
}

bool LibraryScreen::HasLibrary(App& app) const
{
    return (Source && !Source->empty()) || !Folders(app).empty();
}

// ---- the focus

void LibraryScreen::RefocusGame()
{
    WantsControl = false;
    WantFocus = true;
    FocusId = 0;
}

void LibraryScreen::FocusControls()
{
    WantsControl = true;
    WantFocus = true;
    FocusId = 0;
}

// The game focused when the app last closed comes back once the list has it; the first scan publishes games bit by bit.
void LibraryScreen::SettleSavedFocus(App& app, const Progress& progress)
{
    Host& host = app.GetHost();
    if (!SavedFocusRead && host.Settings)
    {
        SavedFocus = host.Settings->GetString("desktop_library_focus", "");
        SavedFocusRead = true;
    }
    if (SavedFocusSettled)
        return;
    bool isThere = std::any_of(Visible.begin(), Visible.end(), [&](const LibraryEntry* e) { return _stricmp(e->Path.c_str(), SavedFocus.c_str()) == 0; });
    if (isThere && ShownId && !IsSortOpen)
    {
        ShownId = 0;
        if (host.Library)
            host.Library->LastFocused = 0;
        FallbackGen = 0;
        RefocusGame();
    }
    if (SavedFocus.empty() || isThere || (progress.Scanned && host.Library && !host.Library->Busy()))
        SavedFocusSettled = true;
}

// When what stands in the games' place changes, or the game with the focus is gone, the new default takes the focus.
void LibraryScreen::FollowContent(App& app, const Progress& progress)
{
    if (WantsFirst)
    {
        WantsFirst = false;
        ShownId = Visible.empty() ? ShownId : Visible[0]->Id;
        RefocusGame();
    }
    size_t total = Source ? Source->size() : 0;
    int shape = !Visible.empty() ? 0 : progress.Scanning ? 1 : total > 0 ? 2 : Folders(app).empty() ? 3 : 4;
    bool isOther = shape != Shape && Shape != -1 && shape != 1, isGone = IsGameFocused && !Visible.empty() && !Places.count(ShownId);
    if ((isOther || isGone) && !IsSortOpen && !IsTyping)
        RefocusGame();
    Shape = shape;
}

// --open library/details, library/settings or library/settings/mods: the first game's details, or its settings' Config or Mods tab, once the scan is done
void LibraryScreen::OpenFirstGame(App& app, const Progress& progress)
{
    Frontend::Library* lib = app.GetHost().Library;
    if (OpenFirst == LibraryOpen::None || !lib || lib->Busy() || !progress.Scanned)
        return;
    LibraryOpen open = OpenFirst;
    OpenFirst = LibraryOpen::None;
    if (Visible.empty())
        return;
    ShownId = Visible[0]->Id;
    if (open == LibraryOpen::Details)
        app.Push(MakeGameDetailsScreen(*Visible[0]));
    else
        app.Push(MakeGameSettingsScreen(*Visible[0], open == LibraryOpen::SettingsMods));
}

// Once a run, while the player hasn't said whether to download covers: no request leaves before that
void LibraryScreen::AskForCovers(App& app, const Progress& progress)
{
    Host& host = app.GetHost();
    if (!host.MayAskForCovers || !progress.Scanned || progress.Scanning || !Source || Source->empty() || app.Top() != this || app.KeyboardOpen()
        || IsSortOpen || app.Busy || host.GameRunning() || host.IsBooting() || Frontend::CoversAnswer(*host.Settings))
        return;
    host.MayAskForCovers = false;
    QuestionSpec question;
    question.Id = "library/covers";
    question.Title = "Download game covers?";
    question.Body = "The app asks GitHub and RetroAchievements, which see your internet address and which games you have.";
    question.Yes = "Yes";
    question.No = "No";
    question.IsUnasked = true;
    auto answer = [](bool isYes) { return [isYes](App& ui) { ui.GetHost().ChangeSetting("download_covers", picojson::value(isYes)); }; };
    question.Accept = answer(true);
    question.Decline = answer(false);
    app.Push(MakeQuestionScreen(std::move(question)));
}

void LibraryScreen::Focused(App& app, const LibraryEntry& e, Part part)
{
    IsGameFocused = true;
    // it's about to go elsewhere
    if (WantFocus)
        return;
    // said when it moves, for --ui-script checks
    if (LoggedRom != e.Id || LoggedPart != part)
    {
        printf("ui: library focus %s%s\n", e.Name().c_str(), part == Part::Settings ? " (menu button)" : "");
        fflush(stdout);
        LoggedRom = e.Id;
        LoggedPart = part;
    }
    ShownId = e.Id;
    WantsControl = false;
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

// what a click on a game does that isn't shown large
void LibraryScreen::ShowGame(const LibraryEntry& e)
{
    ShownId = e.Id;
    RefocusGame();
}

// a press on the game shown large starts it, and a held one on any opens its settings
void LibraryScreen::PressGame(App& app, const LibraryEntry& e, PressKind press)
{
    if (press == PressKind::Long)
        OpenSettings(app, e);
    else if (press == PressKind::Short)
        Play(app, e);
}

void LibraryScreen::Play(App& app, const LibraryEntry& e)
{
    Host& host = app.GetHost();
    if (!host.BootRom || app.Now() - StartedAt < START_PAUSE)
        return;
    StartedAt = app.Now();
    printf("ui: play %s\n", e.Path.c_str());
    fflush(stdout);
    // (refused with a toast while another game is starting)
    (void)host.BootRom(e.Path);
}

void LibraryScreen::OpenSettings(App& app, const LibraryEntry& e)
{
    printf("ui: game settings of %s\n", e.Name().c_str());
    fflush(stdout);
    app.Push(MakeGameSettingsScreen(e));
}

// ---- the search

void LibraryScreen::StartSearch(App& app)
{
    IsSearching = IsTyping = true;
    app.OpenKeyboard(&Query, "Search the library", 40);
}

void LibraryScreen::UpdateSearch(App& app)
{
    if (WantsSearch)
    {
        WantsSearch = false;
        StartSearch(app);
    }
    if (!IsTyping || app.KeyboardOpen())
        return;
    // the keyboard closed: to the first result, or without a search back to the game
    IsTyping = false;
    if (Query.empty())
        CloseSearch();
    else
        WantsFirst = true;
}

void LibraryScreen::CloseSearch()
{
    IsSearching = IsTyping = false;
    Query.clear();
    RefocusGame();
}

// ---- the frame

void LibraryScreen::Draw(App& app)
{
    Host& host = app.GetHost();
    Frontend::Library* lib = host.Library;
    if (lib)
        lib->EnsureScanned();
    Progress progress = lib ? lib->GetProgress() : Progress();
    UpdateSearch(app);
    Rebuild(app);
    SettleSavedFocus(app, progress);
    FollowContent(app, progress);
    OpenFirstGame(app, progress);
    if (IsSortOpen)
    {
        DrawSortPage(app);
        return;
    }

    Place place = MakePlace(app);
    IsGameFocused = false;
    if (Visible.empty())
        DrawEmpty(app, place, progress);
    else if (place.IsList)
        DrawList(app, place);
    else
    {
        DrawArt(app, place);
        DrawStrip(app, place);
    }
    if (!IsGameFocused)
        LoggedRom = 0;
    DrawControls(app, place);
    // after the buttons, which lie over it and get the mouse first
    if (!place.IsList && !Visible.empty())
        PressArt(app, place);
    DrawProgress(app, place, progress);
    if (place.Sizes.IsWide)
    {
        DrawSide(app, place);
        DrawBar(app, place);
    }
    else if (!Visible.empty())
        DrawFoot(app, place);
    // after the presses, one of which can have started a game
    AskForCovers(app, progress);
}

LibraryScreen::Place LibraryScreen::MakePlace(App& app)
{
    Place place;
    ImVec2 size = ImGui::GetWindowSize();
    float unit = app.Px(1), width = size.x / unit, height = size.y / unit;
    place.Sizes = MakeLibrarySizes(width, height);
    place.IsLow = IsLowWindow(width, height);
    place.IsList = IsList(app);
    const LibrarySizes& sizes = place.Sizes;
    bool isArt = !place.IsList && !Visible.empty(), hasFoot = !Visible.empty();
    float games = Snap(app, app.Px(width - sizes.Side)) / unit;
    float play = !sizes.IsWide && place.IsList ? LIST_PLAY : sizes.Play;
    float foot = sizes.IsWide ? FooterHeight(app) / unit : !hasFoot ? 0 : place.IsList ? LIST_INFO + LIST_PLAY : sizes.Info + sizes.Play;
    float strip = isArt ? sizes.Strip : 0;
    float name = isArt ? NameColumnWidth(sizes.IsWide, games, height - strip - foot) : 0;
    float wanted = !sizes.IsWide ? 0 : place.IsLow ? LIBRARY_BUTTONS_WIDTH : WIDE_BUTTONS;
    ControlPlan plan = PlanControls(games - sizes.Margin, name, sizes.Margin, wanted, place.IsLow);

    ImVec2 min = ImGui::GetWindowPos();
    auto x = [&](float v) { return Snap(app, min.x + v * unit); };
    auto y = [&](float v) { return Snap(app, min.y + v * unit); };
    place.Min = min;
    place.Max = ImVec2(min.x + size.x, min.y + size.y);
    place.GamesRight = x(games);
    place.Margin = app.Px(sizes.Margin);
    place.ControlsTop = y(!sizes.IsWide ? TALL_TOP + TITLE_HEIGHT + TITLE_GAP : place.IsLow ? LOW_TOP : WIDE_TOP);
    place.ControlsLeft = x(games - sizes.Margin - plan.Row);
    place.NameWidth = plan.Name * unit;
    place.CoverLeft = x(std::max(plan.Name, sizes.Margin));
    place.GamesBottom = y(height - foot - strip);
    place.StripBottom = y(height - foot);
    place.PlayTop = place.Max.y - app.Px(play + (sizes.IsWide && isArt ? SETTINGS_ROW : 0));
    return place;
}

// a box on the theme's ground, also over a picture; returns whether it's pressed
bool LibraryScreen::DrawControl(App& app, const Place& place, int index, int count, ImVec2 min, ImVec2 max)
{
    const TerminalColors& c = app.Terminal();
    static const char* const IDS[] = {"##search", "##sort", "##view", "##menu"};
    // without a library there's only the last one
    int which = count == 1 ? 3 : index;
    ImGui::SetCursorScreenPos(min);
    bool isPressed = ImGui::InvisibleButton(IDS[which], ImVec2(max.x - min.x, max.y - min.y), ImGuiButtonFlags_EnableNav);
    app.TrackFocus(WantsControl && (which == LastControl || count == 1));
    bool isFocused = ImGui::IsItemFocused(), isHeld = ImGui::IsItemActive();
    if (isFocused)
        LastControl = which;
    bool isLit = isFocused || isHeld || ImGui::IsItemHovered();
    BoxAt(app, min, max, {isFocused ? c.RowFill : c.Ground, isFocused ? c.RowBar : c.SegmentLine, isFocused ? 2.f : 1.f});
    if (isHeld)
        FillAt(ImGui::GetWindowDrawList(), min, max, c.Pressed);
    const ControlIcon icons[] = {ControlIcon::Find, ControlIcon::Sort, place.IsList ? ControlIcon::Art : ControlIcon::List, ControlIcon::More};
    ControlIconAt(app, icons[which], ImVec2((min.x + max.x) / 2, (min.y + max.y) / 2), isLit ? c.Ink : c.SegmentText);
    if (which == 1 && Filter)
    {
        float side = Snap(app, app.Px(10)), edge = app.Px(5);
        ImVec2 mark = Snap(app, ImVec2(max.x - edge - side, min.y + edge));
        FillAt(ImGui::GetWindowDrawList(), mark, ImVec2(mark.x + side, mark.y + side), c.Selected);
    }
    if (TakeMove(isFocused, ImGuiDir_Down))
        RefocusGame();
    (void)TakeMove(isFocused, ImGuiDir_Up);
    if (index == 0)
        (void)TakeMove(isFocused, ImGuiDir_Left);
    if (index + 1 == count)
        (void)TakeMove(isFocused, ImGuiDir_Right);
    return isPressed;
}

void LibraryScreen::DrawControls(App& app, const Place& place)
{
    if (!place.Sizes.IsWide)
        AppTitleAt(app, ImVec2(place.CoverLeft, place.Min.y + app.Px(TALL_TOP)), place.GamesRight - place.Margin, BIG_HEADING, false);
    ButtonsEnd = ImVec2(place.GamesRight - place.Margin, Snap(app, place.ControlsTop + app.Px(LIBRARY_CONTROL)));
    if (IsSearching)
    {
        DrawSearch(app, place);
        return;
    }
    int count = HasLibrary(app) ? 4 : 1;
    float gap = app.Px(LIBRARY_CONTROL_GAP), right = place.GamesRight - place.Margin;
    float width = (right - place.ControlsLeft - 3 * gap) / 4;
    for (int i = 0; i < count; i++)
    {
        float left = Snap(app, right - (count - i) * width - (count - i - 1) * gap);
        ImVec2 min(left, place.ControlsTop), max(Snap(app, left + width), Snap(app, place.ControlsTop + app.Px(LIBRARY_CONTROL)));
        if (!DrawControl(app, place, i, count, min, max))
            continue;
        if (count == 1 || i == 3)
            OpenMenu(app);
        else if (i == 2)
            SetView(app, !place.IsList);
        else if (i == 1)
            OpenSort();
        else
            WantsSearch = true;
    }
}

// the search field and the button that closes it, in place of the buttons
void LibraryScreen::DrawSearch(App& app, const Place& place)
{
    const TerminalColors& c = app.Terminal();
    BoxButtonSpec close;
    close.Text = "Close";
    close.Compact = true;
    close.Width = Snap(app, LabelSize(app, MONO_13, close.Text).x + app.Px(28));
    float right = place.GamesRight - place.Margin, closeLeft = right - close.Width, height = app.Px(LIBRARY_CONTROL);
    ImVec2 min(place.CoverLeft, place.ControlsTop), max(closeLeft - app.Px(LIBRARY_CONTROL_GAP), place.ControlsTop + height);
    ImGui::SetCursorScreenPos(min);
    ImGui::BeginChild("##searchfield", ImVec2(max.x - min.x, height), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
    FillAt(ImGui::GetWindowDrawList(), min, max, c.Ground);
    TextFieldSpec field;
    field.Value = Query;
    field.Placeholder = "Search the library";
    if (TextField(app, "##search", field, WantsControl))
        WantsSearch = true;
    bool isField = ImGui::IsItemFocused();
    ImGui::EndChild();
    FillAt(ImGui::GetWindowDrawList(), ImVec2(closeLeft, min.y), ImVec2(right, max.y), c.Ground);
    ImGui::SetCursorScreenPos(ImVec2(closeLeft, min.y));
    bool isClosed = BoxButton(app, "##closesearch", close);
    bool isClose = ImGui::IsItemFocused();
    if (TakeMove(isField || isClose, ImGuiDir_Down))
        RefocusGame();
    (void)TakeMove(isField || isClose, ImGuiDir_Up);
    (void)(TakeMove(isField, ImGuiDir_Left) || TakeMove(isClose, ImGuiDir_Right));
    if (isClosed)
        CloseSearch();
}

std::string LibraryScreen::PositionText(App& app)
{
    if (Visible.empty())
        return "";
    char text[48];
    snprintf(text, sizeof(text), "%02d / %02d", ShownIndex(app) + 1, (int)Visible.size());
    return text;
}

// what the sync does, else the filter and the order
std::string LibraryScreen::OrderText(App& app)
{
    Host& host = app.GetHost();
    if (host.Metadata)
    {
        Frontend::MetadataSync::Status status = host.Metadata->GetStatus();
        if (status.Running && status.CoversOn)
            return "Getting details and covers";
    }
    return (Filter ? std::string(FILTERS[Filter]) + " \xc2\xb7 " : "") + SORTS[SortIndex(app)].Name;
}

// the line under the games of a wide window: where the shown game is, and the hints
void LibraryScreen::DrawBar(App& app, const Place& place)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 min(place.Min.x, place.StripBottom), size(place.GamesRight - place.Min.x, place.Max.y - place.StripBottom);
    ImGui::SetCursorScreenPos(min);
    ImGui::BeginChild("##bar", size, 0, ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoScrollbar);
    float room = size.x / app.GetScale() - 2 * SCREEN_MARGIN - 110;
    bool hasAll = room >= ALL_HINTS, hasSome = room >= SOME_HINTS;
    const char* choose = IsGameFocused ? "Play" : "Select";
    // the menu or a dialog is open
    if (app.Top() != this)
        FooterHints(app, {{"A|Enter", "Select"}, {"B|Esc", "Back"}}, c.Ground);
    else if (Visible.empty())
        FooterHints(app, {{"A|Enter", choose}, {"START|M", "More"}}, c.Ground);
    else if (hasAll)
        FooterHints(app, {{"A|Enter", choose}, {"Hold A|Hold Enter", "Settings", IsGameFocused}, {"X", "Search"}, {"Y", "Sort"}, {"L/R|Q/W", "View"},
            {"SELECT|I", "Details"}, {"START|M", "More"}}, c.Ground);
    else if (hasSome)
        FooterHints(app, {{"A|Enter", choose}, {"X", "Search"}, {"Y", "Sort"}, {"L/R|Q/W", "View"}, {"SELECT|I", "Details"}, {"START|M", "More"}}, c.Ground);
    else
        FooterHints(app, {{"A|Enter", choose}, {"SELECT|I", "Details"}, {"START|M", "More"}}, c.Ground);
    FillAt(ImGui::GetWindowDrawList(), min, ImVec2(min.x + size.x, min.y + LineWidth(app)), c.Line);
    std::string position = PositionText(app), status = position;
    if (HasLibrary(app))
        status += (position.empty() ? "" : " \xc2\xb7 ") + OrderText(app);
    float spare = app.Px(room + 100 - (hasAll ? ALL_HINTS : hasSome ? SOME_HINTS : 270));
    if (LabelSize(app, MONO_12, status, 0).x > spare)
        status = position;
    LabelAt(app, MONO_12, ImVec2(min.x + app.Px(SCREEN_MARGIN), min.y + app.Px(11)), c.Dim, status, 0);
    ImGui::EndChild();
}

// a box over the games while a scan runs
void LibraryScreen::DrawProgress(App& app, const Place& place, const Progress& progress)
{
    const TerminalColors& c = app.Terminal();
    if (!progress.Scanning || Visible.empty())
        return;
    std::string text = "Scanning";
    if (progress.Found > 0)
        text += " " + std::to_string(progress.Done) + " / " + std::to_string(progress.Found);
    float padding = app.Px(12), line = FontPx(app, app.Mono, MONO_13);
    ImVec2 label = LabelSize(app, MONO_13, text);
    float width = std::max(label.x + 2 * padding, app.Px(160)), middle = (place.CoverLeft + place.GamesRight - place.Margin) / 2;
    ImVec2 min = Snap(app, ImVec2(middle - width / 2, place.ControlsTop + app.Px(LIBRARY_CONTROL + 12)));
    ImVec2 max(min.x + width, min.y + 2 * padding + line + app.Px(8 + 6));
    BoxAt(app, min, max, {c.Ground, c.SegmentLine});
    LabelAt(app, MONO_13, ImVec2((min.x + max.x - label.x) / 2, min.y + padding), c.Ink, text);
    constexpr int CELLS = 8;
    int lit = progress.Found <= 0 ? CELLS : progress.Done * CELLS / progress.Found;
    CellBarAt(app, ImVec2(min.x + padding, min.y + padding + line + app.Px(8)), width - 2 * padding, lit, CELLS, c.Selected, c.CellOff, 6);
}

std::unique_ptr<Screen> MakeLibraryScreen(LibraryOpen open)
{
    return std::make_unique<LibraryScreen>(open);
}

}
