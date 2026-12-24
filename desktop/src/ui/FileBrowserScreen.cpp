// The in-app file and folder browser, for where the system's file dialog can't be seen or opened.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "FileBrowser.h"
#include "Icons.h"
#include "Screens.h"
#include "Settings.h"
#include "Ui.h"
#include "Widgets.h"

namespace fs = std::filesystem;

namespace Ui
{

namespace
{

// a local folder is read within this, so the list changes in one step; a slower one shows "Reading" meanwhile
constexpr auto QUICK_READ = std::chrono::milliseconds(50);

// [path] cut from its start to fit [width], since its end says where it is
std::string FitPathEnd(App& app, const fs::path& path, float width)
{
    std::string text = Frontend::PathToUtf8(path);
    for (fs::path rest = path.relative_path(); TextSize(app, app.Regular, 15, text.c_str()).x > width; text = "\xe2\x80\xa6/" + Frontend::PathToUtf8(rest))
    {
        fs::path shorter = rest.lexically_relative(*rest.begin());
        if (shorter.empty() || shorter == ".")
            break;
        rest = shorter;
    }
    return Ellipsize(app, app.Regular, 15, text, width);
}

class FileBrowserScreen : public Screen
{
public:
    FileBrowserScreen(std::string title, std::vector<std::string> extensions, const std::string& start, std::function<void(const std::string&)> picked)
        : Title(std::move(title)), Extensions(std::move(extensions)), Picked(std::move(picked))
    {
        Open(Frontend::BrowserStart(start, Frontend::HomeFolder()), {}, Frontend::HomeFolder());
    }

    const char* Id() const override { return "file-browser"; }
    bool IsWaiting() const override { return IsReading; }

    // the folder shown before this one, and out of the browser from the first
    bool Back(App&) override
    {
        if (History.empty())
            return false;
        Visit last = std::move(History.back());
        History.pop_back();
        Open(last.Folder, last.Focused);
        return true;
    }

    void Tab(App&, int direction) override
    {
        int count = (int)Places.size(), selected = SelectedPlace();
        GoTo(Places[selected < 0 ? (direction > 0 ? 0 : count - 1) : (selected + direction + count) % count], {});
    }

    void Draw(App& app) override
    {
        TakeListing(std::chrono::milliseconds(0));
        const Palette& p = app.Colors();
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        float footer = FooterHeight(app), pad = app.Px(40);
        if (ScreenHeader(app, Title.c_str(), true))
            app.Pop();

        std::vector<std::string> names {"Home"};
        for (size_t i = 1; i < Places.size(); i++)
            names.push_back(Frontend::PathToUtf8(Places[i].filename()));
        std::vector<const char*> labels;
        for (const std::string& name : names)
            labels.push_back(name.c_str());
        int place = TabStrip(app, ImVec2(win.x + pad, win.y + app.Px(92)), size.x - pad, labels.data(), (int)labels.size(), SelectedPlace());

        float colW = std::min(size.x - 2 * pad, app.Px(760));
        float x = win.x + (size.x - colW) / 2;
        TextAt(app, app.Regular, 15, ImVec2(x + app.Px(20), win.y + app.Px(146)), p.OnSurfaceVariant,
            FitPathEnd(app, Folder, colW - app.Px(40)).c_str());
        float top = win.y + app.Px(180), ring = app.Px(12);
        ImGui::SetCursorScreenPos(ImVec2(x - ring, top - ring));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ring, ring));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, app.Px(4)));
        if (ResetScroll)
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
        ResetScroll = false;
        ImGui::BeginChild("##files", ImVec2(colW + 2 * ring, win.y + size.y - footer - top + ring),
            ImGuiChildFlags_NavFlattened | ImGuiChildFlags_AlwaysUseWindowPadding);
        ScrollByDrag(app);
        Choice choice = DrawRows(app);
        // the end of a drag isn't a press on the row under it
        if (IsDragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            choice = {};
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        FooterHints(app, {{"A|Enter", "Choose"}, {"L/R|Q/W", "Home and drives"}, {"B|Esc", "Back"}}, p.SurfaceContainerLowest);

        // after the rows, which a new folder replaces
        if (place >= 0)
            GoTo(Places[place], {});
        else if (choice.Kind == Choice::What::Up)
            GoTo(Folder.parent_path(), Folder);
        else if (choice.Kind == Choice::What::Folder)
            GoTo(choice.Path, {});
        else if (choice.Kind == Choice::What::Pick)
        {
            app.Pop();
            Picked(Frontend::PathToUtf8(choice.Path));
        }
    }

private:
    struct Visit
    {
        fs::path Folder, Focused;
    };
    struct Choice
    {
        enum class What { None, Up, Folder, Pick } Kind = What::None;
        fs::path Path;
    };

    bool PicksFolder() const { return Extensions.empty(); }

    // [focused]: the entry that gets the focus, or the first one; copies, since callers pass this screen's own paths
    void Open(fs::path folder, fs::path focused, fs::path fallback = {})
    {
        Folder = folder;
        FocusedPath = focused;
        Entries.clear();
        IsReadable = false;
        IsReading = true;
        ShowFromTop();
        // read again with each folder, so a drive plugged in meanwhile shows
        Places = Frontend::RemovableDrives();
        Places.insert(Places.begin(), Frontend::HomeFolder());
        Reader.Start([folder, extensions = Extensions, fallback] { return Frontend::ReadBrowserFolder(folder, extensions, fallback); });
        TakeListing(QUICK_READ);
        if (IsReading)
            printf("ui: file browser reading %s\n", Frontend::PathToUtf8(folder).c_str());
        fflush(stdout);
    }

    void ShowFromTop()
    {
        WantFocus = true;
        FocusId = 0;
        ResetScroll = true;
    }

    void TakeListing(std::chrono::milliseconds timeout)
    {
        Frontend::BrowserListing listing;
        if (!IsReading || !Reader.Take(listing, timeout))
            return;
        IsReading = false;
        Folder = std::move(listing.Folder);
        Entries = std::move(listing.Entries);
        IsReadable = listing.IsReadable;
        auto found = std::find_if(Entries.begin(), Entries.end(), [&](const Frontend::BrowserEntry& e) { return e.Path == FocusedPath; });
        DefaultEntry = found == Entries.end() ? 0 : (int)(found - Entries.begin());
        ShowFromTop();
        printf("ui: file browser at %s (%zu entries%s)\n", Frontend::PathToUtf8(Folder).c_str(), Entries.size(), IsReadable ? "" : ", can't be read");
        fflush(stdout);
    }

    void GoTo(fs::path folder, fs::path focused)
    {
        if (folder == Folder)
            return;
        History.push_back({Folder, FocusedPath});
        Open(folder, focused);
    }

    // the drive or home the folder is in, or -1
    int SelectedPlace() const
    {
        for (int i = (int)Places.size() - 1; i >= 0; i--)
        {
            if (Frontend::IsInFolder(Folder, Places[i]))
                return i;
        }
        return -1;
    }

    // a touch screen has no wheel: dragging the list scrolls it
    void ScrollByDrag(App& app)
    {
        const ImGuiIO& io = ImGui::GetIO();
        ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize(), press = io.MouseClickedPos[ImGuiMouseButton_Left];
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            IsDragging = false;
        // (right of the rows is the scroll bar, which has its own drag)
        bool onRows = press.x >= pos.x && press.x < ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x && press.y >= pos.y
            && press.y < pos.y + size.y;
        if (!onRows || !ImGui::IsMouseDragging(ImGuiMouseButton_Left, app.Px(12)))
            return;
        IsDragging = true;
        ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
    }

    Choice DrawRows(App& app)
    {
        Choice choice;
        if (PicksFolder() && MenuRow(app, "##use", Icon::Check, "Use this folder", nullptr, Entries.empty() && IsReadable, IsReadable))
            choice = {Choice::What::Pick, Folder};
        bool isRoot = Folder == Folder.root_path();
        if (MenuRow(app, "##up", Icon::FolderOpen, "Up one folder", nullptr, Entries.empty() && !(PicksFolder() && IsReadable), !isRoot))
            choice = {Choice::What::Up, {}};
        if (!IsReadable || Entries.empty())
            SectionLabel(app, IsReading ? "Reading\xe2\x80\xa6" : !IsReadable ? "Can't read this folder" : PicksFolder() ? "No folders in here" : "No folders or matching files in here");
        ImGuiListClipper clipper;
        clipper.Begin((int)Entries.size());
        if (WantFocus && !Entries.empty())
            clipper.IncludeItemByIndex(DefaultEntry);
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
            {
                const Frontend::BrowserEntry& entry = Entries[i];
                ImGui::PushID(i);
                if (MenuRow(app, "##entry", entry.IsFolder ? Icon::Folder : Icon::Description, entry.Name.c_str(), nullptr, i == DefaultEntry))
                    choice = {entry.IsFolder ? Choice::What::Folder : Choice::What::Pick, entry.Path};
                if (ImGui::IsItemFocused() && !WantFocus)
                    FocusedPath = entry.Path;
                ImGui::PopID();
            }
        }
        return choice;
    }

    std::string Title;
    std::vector<std::string> Extensions;
    std::function<void(const std::string&)> Picked;
    fs::path Folder, FocusedPath;
    std::vector<Frontend::BrowserEntry> Entries;
    std::vector<fs::path> Places; // home, then the drives
    std::vector<Visit> History;
    int DefaultEntry = 0;
    Frontend::FolderReader Reader;
    bool IsReading = false; // the folder's contents aren't here yet
    bool IsReadable = false;
    bool ResetScroll = false;
    bool IsDragging = false;
};

}

std::unique_ptr<Screen> MakeFileBrowserScreen(const std::string& title, const std::vector<std::string>& extensions, const std::string& start,
    std::function<void(const std::string& path)> picked)
{
    return std::make_unique<FileBrowserScreen>(title, extensions, start, std::move(picked));
}

}
