// A game's details with Play and Game settings; Play only takes a press that started on this screen.
#include <algorithm>
#include <cmath>

#include "imgui_internal.h"
#include "LibraryCards.h"
#include "LibraryText.h"
#include "MetadataSync.h"
#include "Screens.h"
#include "Settings.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

using Frontend::LibraryEntry;

constexpr float PAGE_WIDTH = 860;
constexpr float TWO_PANES_WIDTH = 560, WIDE_MARGIN_WIDTH = 480;
constexpr float ART_WIDTH = 96, ART_HEIGHT = 107;
constexpr float PLAY_HEIGHT = 84;
constexpr float SECTION_GAP = 16;
constexpr float SCROLL_STEP = 96;

struct Fact
{
    std::string Label, Value;
    bool IsLong = false; // all of it on as many lines as it takes
};

std::string FileText(const LibraryEntry& e)
{
    return e.Entry.empty() ? e.FileName
        : e.FileName + "  \xe2\x80\xba  " + Frontend::PathToUtf8(Frontend::PathFromUtf8(e.Entry).filename());
}

// the game's own settings, the ones that aren't the default
std::string OwnSettings(const LibraryEntry& e)
{
    const Frontend::RomConfig& c = e.Config;
    std::string own;
    auto add = [&](const std::string& part) { own += (own.empty() ? "" : ", ") + part; };
    if (e.DsiWare)
        add("Boots as DSi (DSiWare)");
    else if (c.ConsoleType != Frontend::RomConfig::Console::Default)
        add(std::string("Boots as ") + Frontend::RomConfig::ConsoleName(c.ConsoleType));
    if (c.Gba != Frontend::RomConfig::GbaSlot::None)
    {
        std::string slot = std::string("GBA slot: ") + Frontend::RomConfig::GbaSlotName(c.Gba);
        if (c.Gba == Frontend::RomConfig::GbaSlot::GbaRom)
            slot += c.GbaRomPath.empty() ? " (not set)" : " (" + Frontend::PathToUtf8(Frontend::PathFromUtf8(c.GbaRomPath).filename()) + ")";
        add(slot);
    }
    if (!c.CustomName.empty())
    {
        LibraryEntry banner = e;
        banner.Config = Frontend::RomConfig();
        add("Renamed from " + banner.Name());
    }
    return own;
}

std::vector<Fact> FactsOf(const LibraryEntry& e)
{
    std::vector<Fact> facts;
    // what RetroAchievements says about it, first (as the app's details)
    if (const Frontend::RaGameRow* g = e.RaGame.get(); g && g->HasData())
    {
        for (const auto& [label, value] : {std::pair("Publisher", g->Publisher), std::pair("Developer", g->Developer), std::pair("Genre", g->Genre),
                 std::pair("Released", Frontend::FormatReleaseDate(g->Released, g->ReleasedGranularity))})
        {
            if (!value.empty())
                facts.push_back({label, value});
        }
    }
    facts.push_back({"Last played", PlayedDate(e.LastPlayed)});
    if (e.PlayTime > 0)
        facts.push_back({"Play time", PlayTimeText(e.PlayTime)});
    if (e.State == LibraryEntry::kRead)
    {
        facts.push_back({"Game code", e.GameCode.empty() ? "None" : e.GameCode + (e.DsiWare ? " (DSiWare)" : "")});
        facts.push_back({"Region", e.Region.empty() ? "Unknown" : e.Region});
        facts.push_back({"Size", SizeText(e.RomSize) + (e.IsArchive() ? " (" + SizeText(e.FileSize) + " packed)" : "")});
    }
    else
        facts.push_back({"Size", SizeText(e.FileSize)});
    facts.push_back({"File", FileText(e), true});
    facts.push_back({"Folder", Frontend::PathToUtf8(Frontend::PathFromUtf8(e.Path).parent_path()), true});
    if (e.State == LibraryEntry::kRead)
        facts.push_back({"RetroAchievements hash", e.RaHash.empty() ? "None (rc_hash refused the ROM)" : e.RaHash});
    std::string own = OwnSettings(e);
    if (!own.empty())
        facts.push_back({"Game settings", own, true});
    if (e.State == LibraryEntry::kFailed)
        facts.push_back({"Not read", "The library couldn't read this file (a damaged archive, not enough memory, or it was in use). The next "
            "rescan tries again.", true});
    if (e.State == LibraryEntry::kNotRead)
        facts.push_back({"Online only", "This file is in OneDrive or another cloud folder, so the library hasn't read it. Play downloads it; "
            "the next rescan reads its details.", true});
    return facts;
}

class GameDetailsScreen : public Screen
{
public:
    explicit GameDetailsScreen(const LibraryEntry& entry) : Entry(entry) {}

    const char* Id() const override { return "library/details"; }
    bool ShowsCovered() const override { return true; }

    bool Back(App&) override
    {
        // not while it's starting
        return Starting;
    }

    void Draw(App& app) override
    {
        Refresh(app);
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        // a confirm still held from the library, or a mouse button: Play waits for it to be let go
        bool held = ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown) || ImGui::IsKeyDown(ImGuiKey_Enter) || ImGui::IsKeyDown(ImGuiKey_KeypadEnter)
            || ImGui::IsKeyDown(ImGuiKey_Space) || ImGui::IsMouseDown(ImGuiMouseButton_Left);
        bool armedBefore = Armed;
        if (!held)
            Armed = true;

        bool isWide = size.x > size.y;
        float width = std::min(size.x - 2 * app.Px(size.x >= app.Px(WIDE_MARGIN_WIDTH) ? 20 : 12), app.Px(PAGE_WIDTH));
        ImVec2 min = Snap(app, ImVec2(win.x + (size.x - width) / 2, win.y + app.Px(12)));
        float top = DrawHeader(app, min, width) + app.Px(SECTION_GAP);
        float bottom = win.y + size.y - (isWide ? FooterHeight(app) : app.Px(12));
        if (float warning = SaveClashAt(app, Entry, ImVec2(min.x, top), width, bottom - top); warning > 0)
            top += warning + app.Px(SECTION_GAP);

        ImGui::SetCursorScreenPos(ImVec2(min.x, top));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##page", ImVec2(width, std::max(bottom - top, 1.f)), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
        // side by side, most of it fits into a low window
        bool hasPanes = isWide && size.x >= app.Px(TWO_PANES_WIDTH);
        float gap = app.Px(2 * SECTION_GAP), pane = hasPanes ? (width - gap) / 2 : width;
        ImVec2 at = ImGui::GetCursorScreenPos();
        float below = DrawActions(app, at, pane, armedBefore);
        if (hasPanes)
            DrawFacts(app, ImVec2(at.x + pane + gap, at.y), pane);
        else
            DrawFacts(app, ImVec2(at.x, below + app.Px(SECTION_GAP)), width);
        ScrollFacts(app);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        if (isWide)
            FooterHints(app, {{"A|Enter", "Select"}, {"B|Esc", "Back"}}, app.Terminal().Ground);
    }

private:
    // Reads the game and its settings now, since the sync and settings screen change them meanwhile.
    void Refresh(App& app)
    {
        Frontend::Library* lib = app.GetHost().Library;
        if (lib && lib->Generation() != SeenGen)
        {
            SeenGen = lib->Generation();
            // held, as a scan can put another list in its place meanwhile
            std::shared_ptr<const std::vector<LibraryEntry>> entries = lib->Entries();
            for (const LibraryEntry& e : *entries)
            {
                if (e.Id == Entry.Id)
                {
                    Entry = e;
                    break;
                }
            }
        }
        if (lib)
            Entry.Config = lib->GetConfig(Frontend::Library::ConfigKey(Entry));
    }

    // the art, the title over the file, and Close; returns its end
    float DrawHeader(App& app, ImVec2 min, float width)
    {
        const TerminalColors& c = app.Terminal();
        BoxButtonSpec close;
        close.Text = "Close";
        close.Compact = true;
        close.Width = LabelSize(app, MONO_13, close.Text).x + app.Px(28);
        ImGui::SetCursorScreenPos(ImVec2(min.x + width - close.Width, min.y));
        // for the mouse and touch, as a controller has B
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        if (BoxButton(app, "##close", close) && !Starting)
            app.Pop();
        ImGui::PopItemFlag();

        ImVec2 art(min.x + app.Px(ART_WIDTH), min.y + app.Px(ART_HEIGHT));
        GameThumbnail(app, Crests, Entry, min, art, 6);
        float x = art.x + app.Px(SECTION_GAP), room = min.x + width - close.Width - app.Px(12) - x;
        std::vector<BigLine> title = FitTitle(app, Entry.Name(), {{BIG_TITLE, 3}}, room);
        std::string about = Entry.HasMetadata() && !Entry.Developer.empty() ? Entry.Developer : Entry.FileName;
        float line = FontPx(app, app.Mono, MONO_13), height = title.size() * BigLineHeight(title[0]) + app.Px(6) + line;
        float y = min.y + std::max((art.y - min.y - height) / 2, 0.f);
        for (const BigLine& l : title)
        {
            BigAt(app, l, ImVec2(x, y + BigLineTop(l)), c.Ink);
            y += BigLineHeight(l);
        }
        TextAt(app, app.Mono, MONO_13, ImVec2(x, y + app.Px(6)), c.Dim, Ellipsize(app, app.Mono, MONO_13, about, room).c_str());
        return std::max(art.y, y + app.Px(6) + line);
    }

    // Play over the row for the game's settings; returns their end
    float DrawActions(App& app, ImVec2 pos, float width, bool armedBefore)
    {
        Host& host = app.GetHost();
        // cancelled in the box over it
        Starting = Starting && host.IsBooting();
        bool unpacking = Starting && host.Library && host.Library->GetProgress().Preparing;
        ImGui::SetCursorScreenPos(pos);
        bool pressed = PlayButton(app, "##play", unpacking ? "Unpacking" : Starting ? "Starting" : "Play", width, PLAY_HEIGHT, PLAY_HEIGHT, true);
        // a press counts once nothing was held when the screen opened
        if (pressed && armedBefore && !Starting && host.BootRom)
        {
            printf("ui: play %s\n", Entry.Path.c_str());
            fflush(stdout);
            // (refused while another game is starting)
            Starting = host.BootRom(Entry.Path);
        }
        else if (pressed && !armedBefore)
            printf("ui: play ignored (the press began on the library)\n");

        FlatRowSpec spec;
        spec.Title = "Game settings";
        spec.Summary = Entry.System == Frontend::RomSystem::Gba ? "Name, save backups and mods for this game" : "Layout and mods for this game";
        spec.Height = 68;
        spec.Divider = false;
        ImVec2 at(pos.x, pos.y + app.Px(PLAY_HEIGHT + SECTION_GAP));
        ImGui::SetCursorScreenPos(at);
        ImGui::BeginChild("##actions", ImVec2(width, app.Px(spec.Height)), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
        RowResult settings = FlatRow(app, "##gamesettings", spec);
        ImGui::EndChild();
        IsLastFocused = settings.Focused;
        // (a held confirm from the library doesn't press it either)
        if (settings.Pressed && armedBefore && !Starting)
        {
            printf("ui: game settings of %s\n", Entry.Name().c_str());
            fflush(stdout);
            app.Push(MakeGameSettingsScreen(Entry));
        }
        return at.y + app.Px(spec.Height);
    }

    // two short facts to a row, then where the details and the art came from
    void DrawFacts(App& app, ImVec2 pos, float width)
    {
        const TerminalColors& c = app.Terminal();
        std::vector<Fact> facts = FactsOf(Entry);
        float label = FontPx(app, app.Mono, MONO_12), line = FontPx(app, app.Mono, MONO_14), gap = app.Px(SECTION_GAP), half = (width - gap) / 2;
        auto isShort = [&](const Fact& fact) { return !fact.IsLong && TextSize(app, app.Mono, MONO_14, fact.Value.c_str()).x <= half; };
        auto draw = [&](const Fact& fact, float x)
        {
            LabelAt(app, MONO_12, ImVec2(x, pos.y), c.Dim, fact.Label);
            std::vector<std::string> lines {Ellipsize(app, app.Mono, MONO_14, fact.Value, width)};
            if (fact.IsLong)
                lines = WrapLines(app, app.Mono, MONO_14, fact.Value, width, 6);
            for (size_t i = 0; i < lines.size(); i++)
                TextAt(app, app.Mono, MONO_14, ImVec2(x, pos.y + label + app.Px(3) + i * line), c.Ink, lines[i].c_str());
            return label + app.Px(3) + lines.size() * line;
        };
        for (size_t i = 0; i < facts.size(); i++)
        {
            float height = draw(facts[i], pos.x);
            if (i + 1 < facts.size() && isShort(facts[i]) && isShort(facts[i + 1]))
                draw(facts[++i], pos.x + half + gap);
            pos.y += height + app.Px(12);
        }
        Host& host = app.GetHost();
        bool libretro = !host.Settings || host.Settings->GetBool("desktop_libretro_thumbnails", true);
        for (const std::string& credit : {MetadataCredit(Entry, host.Metadata && host.Metadata->HasApiKey()), ArtCredit(Entry, libretro),
                 std::string("Game data: RetroAchievements.org; art belongs to its publishers")})
        {
            if (MetadataCredit(Entry, false).empty())
                break;
            for (const std::string& text : WrapLines(app, app.Mono, MONO_12, credit, width, 3))
            {
                TextAt(app, app.Mono, MONO_12, pos, c.Dim, text.c_str());
                pos.y += label;
            }
            pos.y += app.Px(4);
        }
        // what the page can scroll to
        ImGui::SetCursorScreenPos(pos);
        ImGui::Dummy(ImVec2(1, 1));
    }

    // Down from the last action goes on through the facts, which have nothing to focus, and Up comes back
    void ScrollFacts(App& app)
    {
        ImGuiContext& g = *GImGui;
        if (!IsLastFocused || !g.NavMoveSubmitted || (g.NavMoveDir != ImGuiDir_Down && g.NavMoveDir != ImGuiDir_Up))
            return;
        bool isDown = g.NavMoveDir == ImGuiDir_Down;
        if (!isDown && ImGui::GetScrollY() <= 0)
            return;
        ImGui::NavMoveRequestCancel();
        ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + app.Px(isDown ? SCROLL_STEP : -SCROLL_STEP), 0.f, ImGui::GetScrollMaxY()));
    }

    LibraryEntry Entry;
    CrestCache Crests;
    uint64_t SeenGen = 0;
    bool Armed = false;
    bool Starting = false;
    bool IsLastFocused = false;
};

}

std::unique_ptr<Screen> MakeGameDetailsScreen(const LibraryEntry& entry)
{
    return std::make_unique<GameDetailsScreen>(entry);
}

}
