// The library's page over the games (Sort and filter) and its menu (More), and what stands in place of the games when there are none.
#include <algorithm>

#include "LibraryScreen.h"
#include "Settings.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

// longer rows would leave a value far from its title
constexpr float PAGE_WIDTH = 860;
constexpr float WIDE_MARGIN_WIDTH = 480;
// a sort's name and its order need this much in half the page
constexpr float TWO_COLUMNS_WIDTH = 640;
constexpr float SECTION_GAP = 16;
constexpr float ROW = 56, MENU_ROW = 48;
constexpr float MARK = 10;

// a row whose end has [value] and a filled square while it's the one in use
bool PickRow(App& app, const char* id, const char* title, const char* value, bool isPicked, bool hasDivider, bool isDefault)
{
    const TerminalColors& c = app.Terminal();
    FlatRowSpec spec;
    spec.Title = title;
    spec.Height = ROW;
    spec.Divider = hasDivider;
    spec.End = RowEnd::Space;
    float width = *value ? LabelSize(app, MONO_13, value, 0).x + app.Px(10) : 0;
    spec.EndWidth = isPicked ? width / app.GetScale() + MARK : 0;
    RowResult row = FlatRow(app, id, spec, isDefault);
    if (!isPicked)
        return row.Pressed;
    float middle = (row.Min.y + row.Max.y) / 2, mark = Snap(app, app.Px(MARK));
    if (*value)
        LabelAt(app, MONO_13, ImVec2(row.End.x, middle - FontPx(app, app.Mono, MONO_13) / 2), row.TitleColor, value, 0);
    ImVec2 at = Snap(app, ImVec2(row.End.x + width, middle - mark / 2));
    FillAt(ImGui::GetWindowDrawList(), at, ImVec2(at.x + mark, at.y + mark), c.Selected);
    return row.Pressed;
}

// everything that isn't about one game, in a box under the library's last button
class LibraryMenuScreen : public Screen
{
public:
    explicit LibraryMenuScreen(const LibraryScreen& library) : Library(library) {}

    const char* Id() const override { return "library-menu"; }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }
    bool Dims() const override { return false; }
    void MenuButton(App& app) override { app.Pop(); }

    void Draw(App& app) override
    {
        const TerminalColors& c = app.Terminal();
        enum class Item { Settings, Folders, Rescan, OpenRom, BootDs, BootDsi, Quit };
        struct Row { Item Which; const char* Id; const char* Title; };
        const Row rows[] = {
            {Item::Settings, "##m_settings", "Settings"},
            {Item::Folders, "##m_folders", "ROM folders"},
            {Item::Rescan, "##m_rescan", "Rescan the library"},
            {Item::OpenRom, "##m_open", "Open ROM"},
            {Item::BootDs, "##m_bootds", "Boot DS firmware"},
            {Item::BootDsi, "##m_bootdsi", "Boot DSi firmware"},
            {Item::Quit, "##m_quit", "Quit"},
        };
        float label = 0, line = LineWidth(app), padding = app.Px(8);
        for (const Row& row : rows)
            label = std::max(label, LabelSize(app, MONO_16, row.Title).x);
        ImVec2 corner = Library.MenuCorner(), win = ImGui::GetWindowPos();
        float width = label + app.Px(48), height = std::size(rows) * app.Px(MENU_ROW) + 2 * padding;
        height = std::min(height, win.y + ImGui::GetWindowSize().y - corner.y);
        ImVec2 min = Snap(app, ImVec2(std::max(corner.x - width, win.x), corner.y)), max = Snap(app, ImVec2(min.x + width, min.y + height));
        BoxAt(app, min, max, {c.Ground, c.SegmentLine});

        // the line around the box stays clear of the rows' focus fill; the pixel more is for ImGui, which cuts a fraction off the height, and the rows would scroll
        ImGui::SetCursorScreenPos(ImVec2(min.x + line, min.y + padding));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##rows", ImVec2(max.x - min.x - 2 * line, std::max(max.y - min.y - 2 * padding, 0.f) + 1), ImGuiChildFlags_NavFlattened);
        const Row* pressed = nullptr;
        for (const Row& row : rows)
        {
            FlatRowSpec spec;
            spec.Title = row.Title;
            spec.Height = MENU_ROW;
            spec.Divider = false;
            spec.End = RowEnd::None;
            if (FlatRow(app, row.Id, spec, row.Which == Item::Settings).Pressed)
                pressed = &row;
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        if (!pressed)
        {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseHoveringRect(min, max))
                app.Pop();
            return;
        }
        // (closed screens are kept until the frame ends)
        app.Pop();
        Host& host = app.GetHost();
        switch (pressed->Which)
        {
        case Item::Settings: app.Push(MakeSettingsScreen()); break;
        case Item::Folders: app.Push(MakeSettingsScreen("library")); break;
        case Item::Rescan:
            if (host.Library)
                host.Library->Rescan();
            app.Toast("Scanning the ROM folders again");
            break;
        case Item::OpenRom: host.OpenRom(); break;
        case Item::BootDs: host.BootFirmware(false); break;
        case Item::BootDsi: host.BootFirmware(true); break;
        case Item::Quit: host.Quit(); break;
        }
    }

private:
    const LibraryScreen& Library;
};

}

void LibraryScreen::OpenMenu(App& app)
{
    // where the focus goes once the menu closes
    RefocusGame();
    app.Push(std::make_unique<LibraryMenuScreen>(*this));
    printf("ui: library menu\n");
    fflush(stdout);
}

void LibraryScreen::OpenSort()
{
    IsSortOpen = true;
    WantFocus = true;
    FocusId = 0;
    printf("ui: library sort\n");
    fflush(stdout);
}

void LibraryScreen::CloseSort()
{
    IsSortOpen = false;
    RefocusGame();
}

void LibraryScreen::DrawSortRows(App& app)
{
    SectionLabel(app, "Sort");
    int sort = SortIndex(app);
    const char* names[] = {"Alphabetically", "Recently played"};
    for (int mode = 0; mode < 2; mode++)
    {
        // two orders each in LibraryScreen.cpp's SORTS, of which the first is where a mode starts
        bool isPicked = sort / 2 == mode, isAscending = sort == 0 || sort == 3;
        if (PickRow(app, names[mode], names[mode], isPicked ? isAscending ? "Ascending" : "Descending" : "", isPicked, mode == 0, isPicked))
        {
            SetSort(app, isPicked ? sort ^ 1 : mode * 2);
            WantsFirst = true;
            CloseSort();
        }
    }
}

void LibraryScreen::DrawFilterRows(App& app)
{
    SectionLabel(app, "Filter");
    const char* names[] = {"All", "Played", "Not played"};
    for (int i = 0; i < 3; i++)
    {
        if (!PickRow(app, names[i], names[i], "", Filter == i, i < 2, false))
            continue;
        WantsFirst = Filter != i;
        Filter = i;
        CloseSort();
    }
}

void LibraryScreen::DrawSortPage(App& app)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    bool hasColumns = size.x >= app.Px(TWO_COLUMNS_WIDTH), isWide = size.x > size.y;
    float width = std::min(size.x - 2 * app.Px(size.x >= app.Px(WIDE_MARGIN_WIDTH) ? 20 : 12), app.Px(PAGE_WIDTH));
    ImVec2 min = Snap(app, ImVec2(win.x + (size.x - width) / 2, win.y + app.Px(12)));

    BoxButtonSpec close;
    close.Text = "Close";
    close.Compact = true;
    close.Width = LabelSize(app, MONO_13, close.Text).x + app.Px(28);
    BigLine title = FitBig(app, "Sort and filter", BIG_HEADING, width - close.Width - app.Px(12));
    float head = std::max(BigLineHeight(title), app.Px(LIBRARY_CONTROL));
    BigAt(app, title, ImVec2(min.x, min.y + (head - BigLineHeight(title)) / 2 + BigLineTop(title)), c.Ink);
    ImGui::SetCursorScreenPos(ImVec2(min.x + width - close.Width, min.y));
    // for the mouse and touch, as a controller has B
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    bool isClosed = BoxButton(app, "##close", close);
    ImGui::PopItemFlag();

    float top = min.y + head + app.Px(SECTION_GAP), bottom = win.y + size.y - (isWide ? FooterHeight(app) : app.Px(12));
    ImGui::SetCursorScreenPos(ImVec2(min.x, top));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::BeginChild("##page", ImVec2(width, bottom - top), ImGuiChildFlags_NavFlattened);
    float gap = hasColumns ? app.Px(SECTION_GAP) : 0, column = hasColumns ? (width - gap) / 2 : width;
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::BeginChild("##sort", ImVec2(column, app.Px(30 + 2 * ROW + SECTION_GAP) + FontPx(app, app.Mono, MONO_12)), ImGuiChildFlags_NavFlattened);
    DrawSortRows(app);
    ImGui::EndChild();
    if (hasColumns)
        ImGui::SetCursorScreenPos(ImVec2(at.x + column + gap, at.y));
    ImGui::BeginChild("##filter", ImVec2(column, app.Px(30 + 3 * ROW) + FontPx(app, app.Mono, MONO_12)), ImGuiChildFlags_NavFlattened);
    DrawFilterRows(app);
    ImGui::EndChild();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (isWide)
        FooterHints(app, {{"A|Enter", "Select"}, {"B|Esc", "Back"}}, c.Ground);
    if (isClosed)
        CloseSort();
}

void LibraryScreen::DrawEmpty(App& app, const Place& place, const Progress& progress)
{
    enum class Action { AddFolder, Rescan, ShowAll, OpenRom };
    struct Button { Action Which; const char* Id; const char* Text; };
    std::vector<Button> buttons;
    std::string word = "No games", reason;
    if (Source && !Source->empty())
    {
        reason = !Query.empty() && Filter ? "No games match your search and filter" : !Query.empty() ? "No games match your search"
            : Filter == 1 ? "You haven't played any of these games yet" : "You've played all of these games";
        buttons = {{Action::ShowAll, "##showall", "Show all"}};
    }
    else if (progress.Scanning)
    {
        word = "Scanning";
        reason = progress.Found > 0 ? "Reading " + progress.Current : "Going through your ROM folders";
    }
    else if (Folders(app).empty())
    {
        word = "No folder";
        reason = "The library shows the games in the folders you add and their subfolders: .nds, .dsi and .gba files, and .zip and .7z "
                 "archives with one in them.";
        buttons = {{Action::AddFolder, "##addfolder", "Add a ROM folder"}, {Action::OpenRom, "##openrom", "Open ROM"}};
    }
    else
    {
        reason = "No .nds, .dsi or .gba files, or .zip or .7z archives with one in them, are in your ROM folders.";
        buttons = {{Action::AddFolder, "##addfolder", "Add a ROM folder"}, {Action::Rescan, "##rescan", "Rescan the library"},
            {Action::OpenRom, "##openrom", "Open ROM"}};
    }
    ImVec2 min(place.Min.x + place.Margin, place.ControlsTop + app.Px(LIBRARY_CONTROL + 12));
    ImVec2 max(place.GamesRight - place.Margin, place.GamesBottom - app.Px(12));
    float gap = app.Px(8), width = std::min(app.Px(340), max.x - min.x), height = buttons.size() * (app.Px(60) + gap) - gap;
    ImVec2 at = Message(app, min, max, word.c_str(), reason.c_str(), buttons.empty() ? 0 : height);
    Host& host = app.GetHost();
    for (size_t i = 0; i < buttons.size(); i++)
    {
        BoxButtonSpec spec;
        spec.Text = buttons[i].Text;
        spec.Trailing = ARROW_NEXT;
        spec.Width = width;
        ImGui::SetCursorScreenPos(Snap(app, ImVec2(at.x - width / 2, at.y)));
        at.y += app.Px(60) + gap;
        bool isPressed = BoxButton(app, buttons[i].Id, spec, i == 0 && !WantsControl);
        bool isFocused = ImGui::IsItemFocused();
        if (i == 0 && TakeMove(isFocused, ImGuiDir_Up))
            FocusControls();
        if (i + 1 == buttons.size())
            (void)TakeMove(isFocused, ImGuiDir_Down);
        (void)(TakeMove(isFocused, ImGuiDir_Left) || TakeMove(isFocused, ImGuiDir_Right));
        if (!isPressed)
            continue;
        switch (buttons[i].Which)
        {
        case Action::AddFolder: AddFolder(app); break;
        case Action::Rescan:
            if (host.Library)
                host.Library->Rescan();
            break;
        case Action::ShowAll:
            Filter = 0;
            CloseSearch();
            break;
        case Action::OpenRom: host.OpenRom(); break;
        }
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
    std::vector<std::string> folders = Folders(app);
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

}
