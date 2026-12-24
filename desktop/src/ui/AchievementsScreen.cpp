// Pause menu Achievements: the game's achievements by set and bucket, copied out of rc_client's list, as the app's AchievementList.
#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

#include "imgui_internal.h"
#include "RaOverlay.h"
#include "Screens.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "achievements/Achievements.h"

namespace Ui
{

namespace
{

// what a list from the server can hold at most here, so a broken one can't grow the screen without end
constexpr uint32_t MAX_SETS = 64;
constexpr uint32_t MAX_ACHIEVEMENTS = 10000;

// the sections, in this order (rc_client's progress buckets; unofficial ones aren't listed)
const struct { uint8_t Bucket; const char* Label; } SECTIONS[] = {
    {RC_CLIENT_ACHIEVEMENT_BUCKET_UNSYNCED, "Not sent yet"},
    {RC_CLIENT_ACHIEVEMENT_BUCKET_ACTIVE_CHALLENGE, "Active challenges"},
    {RC_CLIENT_ACHIEVEMENT_BUCKET_RECENTLY_UNLOCKED, "Recently unlocked"},
    {RC_CLIENT_ACHIEVEMENT_BUCKET_ALMOST_THERE, "Almost there"},
    {RC_CLIENT_ACHIEVEMENT_BUCKET_LOCKED, "Locked"},
    {RC_CLIENT_ACHIEVEMENT_BUCKET_UNLOCKED, "Unlocked"},
    {RC_CLIENT_ACHIEVEMENT_BUCKET_UNSUPPORTED, "Unsupported"},
};

std::string Text(const char* text)
{
    return text ? text : "";
}

// the row's sizes, in reference pixels
constexpr float BADGE = 52;
constexpr float BADGE_GAP = 14;
constexpr float ROW_PADDING = 16;
constexpr float ROW_PADDING_Y = 10;
constexpr float ROW_HEIGHT = 76;
constexpr float LINE_GAP = 3;
constexpr float WARNING = 14;
constexpr float SET_TAB_WIDTH = 320;
constexpr float TITLE_SPACING = 0.04f;
constexpr int MAX_LINES = 40; // of an expanded row's text
constexpr const char* VIEW = "View achievement";
constexpr const char* MISSABLE = "This achievement can be missed during a playthrough";

// the app's ic_status_warn: a triangle with a hole like a "!", in a square [size] reference pixels wide
void WarningAt(App& app, ImVec2 pos, float size, ImU32 color, ImU32 hole)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float unit = app.Px(size) / 24;
    auto at = [&](float x, float y) { return ImVec2(pos.x + x * unit, pos.y + y * unit); };
    draw->AddTriangleFilled(at(1, 21), at(12, 2), at(23, 21), color);
    draw->AddRectFilled(at(11, 10), at(13, 14), hole);
    draw->AddRectFilled(at(11, 16), at(13, 18), hole);
}

class AchievementsScreen : public Screen
{
public:
    const char* Id() const override { return "pause/achievements"; }
    // as the app's, which is over the game
    bool IsAlwaysDark() const override { return true; }

    void Tab(App& app, int direction) override
    {
        if (Sets.size() > 1)
            SetTab((TabIndex + direction + (int)Sets.size()) % (int)Sets.size());
    }

    void Draw(App& app) override
    {
        // the game unloaded meanwhile (a logout, the session's end): back to the pause menu, also with the rows copied before
        if (!HasAchievementList(app.GetHost()))
        {
            app.Pop();
            return;
        }
        if (!Built || Seen != app.AchievementChanges())
            Rebuild(app);
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        if (ScreenHeader(app, "Achievements", true))
        {
            app.Pop();
            return;
        }
        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(640));
        float x = Snap(app, win.x + (size.x - width) / 2);
        float top = DrawSummary(app, ImVec2(x, win.y + app.Px(HEADER_HEIGHT)), width) + app.Px(12);
        if (Sets.size() > 1)
        {
            FitTabs(app);
            // (the strip keeps 16 of its width free at the end)
            int clicked = TabStrip(app, ImVec2(x, top), width + app.Px(16), TabLabels.data(), (int)TabLabels.size(), TabIndex);
            if (clicked >= 0 && clicked != TabIndex)
                SetTab(clicked);
            top += app.Px(40 + 8);
        }

        ImGui::SetCursorScreenPos(ImVec2(x, top));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        if (ResetScroll)
        {
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
            ResetScroll = false;
        }
        ImGui::BeginChild("##achievements", ImVec2(width, win.y + size.y - FooterHeight(app) - top), ImGuiChildFlags_NavFlattened);
        if (TabIndex < (int)Sets.size())
            DrawSections(app, Sets[TabIndex]);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        FooterHints(app, {{"A|Enter", "Details"}, {"L/R|Q/W", "Sets", Sets.size() > 1}, {"B|Esc", "Back"}}, app.Terminal().Ground);
    }

private:
    struct Row
    {
        uint32_t Id = 0, Points = 0;
        std::string Title, Description, BadgeUrl, Progress;
        Frontend::MeasuredProgress Measured;
        bool Missable = false, Locked = true;
        const char* State = ""; // empty for one that's being tried or isn't sent yet
        // the text fitted to the row, made again when its width or the row's state changes
        float FittedWidth = -1;
        bool FittedExpanded = false;
        std::vector<std::string> TitleFit, DescriptionFit;
    };
    struct Section
    {
        const char* Label = "";
        std::vector<size_t> Rows;
    };
    struct Set
    {
        uint32_t Id = 0;
        std::string Title;
        std::vector<Section> Sections;
    };
    struct Placed
    {
        size_t Row;
        uint8_t Bucket;
        uint32_t Subset;
    };

    void SetTab(int tab)
    {
        TabIndex = tab;
        WantFocus = true;
        FocusId = 0;
        FocusRow = 0;
        FocusIndex = 0;
        ResetScroll = true;
    }

    // the sets (core first), by rc_client_create_subset_list
    static std::vector<std::pair<uint32_t, std::string>> ListSets(rc_client_t* client, uint32_t gameId)
    {
        std::vector<std::pair<uint32_t, std::string>> sets;
        if (rc_client_subset_list_t* list = rc_client_create_subset_list(client))
        {
            for (uint32_t i = 0; i < list->num_subsets && i < MAX_SETS; i++)
            {
                if (const rc_client_subset_t* subset = list->subsets[i])
                    sets.emplace_back(subset->id, Text(subset->title));
            }
            rc_client_destroy_subset_list(list);
        }
        std::stable_partition(sets.begin(), sets.end(), [&](const auto& set) { return set.first == gameId; });
        return sets;
    }

    // Progress grouping mixes sets in shared buckets; lock-state grouping splits by set.
    static std::unordered_map<uint32_t, uint32_t> SetOfEach(rc_client_t* client)
    {
        std::unordered_map<uint32_t, uint32_t> sets;
        rc_client_achievement_list_t* list = rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE,
            RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
        if (!list)
            return sets;
        for (uint32_t b = 0; b < list->num_buckets; b++)
        {
            const rc_client_achievement_bucket_t& bucket = list->buckets[b];
            for (uint32_t i = 0; i < bucket.num_achievements && sets.size() < MAX_ACHIEVEMENTS; i++)
            {
                if (const rc_client_achievement_t* a = bucket.achievements[i])
                    sets[a->id] = bucket.subset_id;
            }
        }
        rc_client_destroy_achievement_list(list);
        return sets;
    }

    void Rebuild(App& app)
    {
        Built = true;
        Seen = app.AchievementChanges();
        Rows.clear();
        Sets.clear();
        TabScale = 0;
        Unlocked = Total = Points = TotalPoints = 0;
        Frontend::Achievements* ra = app.GetHost().Achievements;
        rc_client_t* client = ra ? ra->Client() : nullptr;
        if (!client)
            return;
        Session = ra->GetSession();
        Hardcore = ra->IsHardcoreSession();
        // the lists point into the game, which a logout mid-game frees on the emulator thread: it stays until they're copied and destroyed
        std::unique_lock game = ra->HoldGame();
        std::vector<std::pair<uint32_t, std::string>> sets = ListSets(client, Session.GameId);
        bool split = sets.size() > 1;
        std::unordered_map<uint32_t, uint32_t> setOf;
        if (split)
            setOf = SetOfEach(client);

        std::vector<Placed> placed;
        rc_client_achievement_list_t* list = rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE,
            RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_PROGRESS);
        if (!list)
            return;
        for (uint32_t b = 0; b < list->num_buckets; b++)
        {
            const rc_client_achievement_bucket_t& bucket = list->buckets[b];
            for (uint32_t i = 0; i < bucket.num_achievements && Rows.size() < MAX_ACHIEVEMENTS; i++)
            {
                const rc_client_achievement_t* a = bucket.achievements[i];
                if (!a)
                    continue;
                Row row;
                row.Id = a->id;
                row.Points = a->points;
                row.Title = Frontend::TitleWithoutTag(Text(a->title));
                row.Description = Text(a->description);
                row.Locked = bucket.bucket_type != RC_CLIENT_ACHIEVEMENT_BUCKET_UNLOCKED
                    && bucket.bucket_type != RC_CLIENT_ACHIEVEMENT_BUCKET_RECENTLY_UNLOCKED
                    && bucket.bucket_type != RC_CLIENT_ACHIEVEMENT_BUCKET_UNSYNCED;
                // the app shows the ones being tried in color too
                bool isTried = bucket.bucket_type == RC_CLIENT_ACHIEVEMENT_BUCKET_ACTIVE_CHALLENGE;
                row.State = isTried || bucket.bucket_type == RC_CLIENT_ACHIEVEMENT_BUCKET_UNSYNCED ? "" : row.Locked ? "Locked" : "Unlocked";
                row.BadgeUrl = Text(row.Locked && !isTried && a->badge_locked_url ? a->badge_locked_url : a->badge_url);
                row.Progress = std::string(a->measured_progress, strnlen(a->measured_progress, sizeof(a->measured_progress)));
                row.Measured = Frontend::ReadMeasuredProgress(row.Progress, a->measured_percent);
                row.Missable = a->type == RC_CLIENT_ACHIEVEMENT_TYPE_MISSABLE;
                Total++;
                TotalPoints += row.Points;
                if (!row.Locked)
                {
                    Unlocked++;
                    Points += row.Points;
                }
                uint32_t subset = 0;
                if (split)
                {
                    auto found = setOf.find(row.Id);
                    subset = bucket.subset_id ? bucket.subset_id : found != setOf.end() ? found->second : 0;
                }
                placed.push_back({Rows.size(), bucket.bucket_type, subset});
                Rows.push_back(std::move(row));
            }
        }
        rc_client_destroy_achievement_list(list);
        game.unlock();

        if (!split)
            sets.assign(1, {0, ""});
        for (const auto& [id, title] : sets)
        {
            Set set;
            set.Id = id;
            set.Title = title.empty() ? Session.Title : title;
            for (const auto& kind : SECTIONS)
            {
                Section section;
                section.Label = kind.Label;
                for (const Placed& at : placed)
                {
                    if (at.Bucket == kind.Bucket && (!split || at.Subset == id))
                        section.Rows.push_back(at.Row);
                }
                if (!section.Rows.empty())
                    set.Sections.push_back(std::move(section));
            }
            Sets.push_back(std::move(set));
        }
        TabIndex = std::clamp(TabIndex, 0, std::max(0, (int)Sets.size() - 1));
        Counts = std::to_string(Unlocked) + " of " + std::to_string(Total) + " unlocked \xc2\xb7 " + std::to_string(Points) + " of "
            + std::to_string(TotalPoints) + " points";
        printf("ui: achievements: %u of %u unlocked, %zu set%s\n", Unlocked, Total, Sets.size(), Sets.size() == 1 ? "" : "s");
        fflush(stdout);
    }

    // the sets' names for their tabs, cut like the app's
    void FitTabs(App& app)
    {
        if (TabScale == app.GetScale())
            return;
        TabScale = app.GetScale();
        TabTexts.clear();
        TabLabels.clear();
        for (const Set& set : Sets)
            TabTexts.push_back(FitLabel(app, MONO_13, set.Title, app.Px(SET_TAB_WIDTH - 36)));
        for (const std::string& text : TabTexts)
            TabLabels.push_back(text.c_str());
    }

    // the game with its icon, the counts, the mode and a bar; returns where it ends
    float DrawSummary(App& app, ImVec2 pos, float width)
    {
        const TerminalColors& c = app.Terminal();
        pos.x += app.Px(ROW_PADDING);
        float badge = app.Px(BADGE), x = pos.x + badge + app.Px(BADGE_GAP), right = pos.x + width - app.Px(2 * ROW_PADDING);
        DrawBadge(app, ImGui::GetWindowDrawList(), Snap(app, pos), Snap(app, badge), 0, Session.IconUrl, Session.GameId);
        const char* mode = Hardcore ? "Hardcore" : "Softcore";
        float modeWidth = LabelSize(app, MONO_12, mode).x, titleHeight = FontPx(app, app.Mono, MONO_14);
        LabelAt(app, MONO_14, ImVec2(x, pos.y), c.Ink,
            FitLabel(app, MONO_14, Session.Title, right - x - modeWidth - app.Px(12), TITLE_SPACING), TITLE_SPACING);
        LabelAt(app, MONO_12, ImVec2(right - modeWidth, pos.y + app.Px(1)), Hardcore ? c.Selected : c.Dim, mode);
        TextAt(app, app.Mono, MONO_12, ImVec2(x, pos.y + titleHeight + app.Px(LINE_GAP)), c.Dim,
            Ellipsize(app, app.Mono, MONO_12, Counts, right - x).c_str());
        CellBarAt(app, ImVec2(x, pos.y + badge - app.Px(8)), right - x, (int)Unlocked, (int)Total, c.Selected, c.CellOff, 8);
        return pos.y + badge;
    }

    void DrawSections(App& app, Set& set)
    {
        // rows far out of sight aren't drawn, except beside the one with the focus, which the keys go to from it
        float view = ImGui::GetWindowHeight(), viewTop = ImGui::GetWindowPos().y;
        int index = 0;
        for (Section& section : set.Sections)
        {
            SectionLabel(app, section.Label);
            for (size_t i : section.Rows)
            {
                Row& row = Rows[i];
                ImVec2 at = ImGui::GetCursorScreenPos();
                float height = RowHeight(app, row);
                bool isNear = at.y + height > viewTop - view && at.y < viewTop + 2 * view;
                if (isNear || std::abs(index - FocusIndex) <= 1 || row.Id == FocusRow)
                    DrawRow(app, row, height, index);
                ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
                index++;
            }
        }
        ImGui::Dummy(ImVec2(1, app.Px(24)));
    }

    bool IsExpanded(const Row& row) const { return Expanded.count(row.Id) > 0; }

    // the room at a row's end for the points and the state, the same for all of them
    static float EndWidth(App& app)
    {
        return std::max(LabelSize(app, MONO_12, "Unlocked").x, TextSize(app, app.Mono, MONO_14, "100 PTS").x);
    }

    void Fit(App& app, Row& row, float width)
    {
        bool isExpanded = IsExpanded(row);
        if (row.FittedWidth == width && row.FittedExpanded == isExpanded)
            return;
        row.FittedWidth = width;
        row.FittedExpanded = isExpanded;
        float titleWidth = std::max(width - (row.Missable ? app.Px(WARNING + 8) : 0), 1.f);
        if (isExpanded)
            // wrapped without the letters' spacing, which takes this share of the width
            row.TitleFit = WrapLines(app, app.Mono, MONO_14, UpperCase(row.Title), titleWidth * 0.6f / (0.6f + TITLE_SPACING) - app.Px(2), MAX_LINES);
        else
            row.TitleFit.assign(1, FitLabel(app, MONO_14, row.Title, titleWidth, TITLE_SPACING));
        row.DescriptionFit = WrapLines(app, app.Mono, MONO_12, row.Description, std::max(width, 1.f), isExpanded ? MAX_LINES : 2);
    }

    float TextWidth(App& app) const
    {
        return ImGui::GetContentRegionAvail().x - app.Px(2 * ROW_PADDING + BADGE + 2 * BADGE_GAP) - EndWidth(app);
    }

    static bool HasProgress(const Row& row) { return row.Locked && !row.Progress.empty(); }

    float TextHeight(App& app, const Row& row) const
    {
        float line = FontPx(app, app.Mono, MONO_12);
        return row.TitleFit.size() * FontPx(app, app.Mono, MONO_14) + app.Px(LINE_GAP) + row.DescriptionFit.size() * line
            + (HasProgress(row) ? app.Px(2 * LINE_GAP) + line : 0);
    }

    // the part under an expanded row's texts: that it can be missed, and the way to its page
    float MoreHeight(App& app, const Row& row) const
    {
        return app.Px(ROW_PADDING_Y + 44 + ROW_PADDING_Y) + (row.Missable ? FontPx(app, app.Mono, MONO_12) + app.Px(ROW_PADDING_Y) : 0);
    }

    // the part with the badge and the texts, which is what's pressed
    float BodyHeight(App& app, const Row& row) const
    {
        float content = std::max(app.Px(BADGE), TextHeight(app, row));
        return IsExpanded(row) ? app.Px(ROW_PADDING_Y) + content : std::max(content + app.Px(2 * ROW_PADDING_Y), app.Px(ROW_HEIGHT));
    }

    float RowHeight(App& app, Row& row)
    {
        // two lines of text fit the least height, so most rows needn't be fitted before they're in sight
        if (!IsExpanded(row) && !HasProgress(row))
            return Snap(app, app.Px(ROW_HEIGHT));
        Fit(app, row, TextWidth(app));
        return Snap(app, BodyHeight(app, row) + (IsExpanded(row) ? MoreHeight(app, row) : 0));
    }

    void DrawRow(App& app, Row& row, float height, int index)
    {
        const TerminalColors& c = app.Terminal();
        Fit(app, row, TextWidth(app));
        bool isExpanded = IsExpanded(row);
        ImVec2 at = ImGui::GetCursorScreenPos(), max(at.x + ImGui::GetContentRegionAvail().x, at.y + height);
        float body = isExpanded ? BodyHeight(app, row) : height;
        ImGui::PushID((int)row.Id);
        bool isPressed = ImGui::InvisibleButton("##achievement", ImVec2(max.x - at.x, body), ImGuiButtonFlags_EnableNav);
        app.TrackFocus(index == 0);
        KeepFocus(row, index);
        bool isActive = ImGui::IsItemFocused() || ImGui::IsItemActive();
        if (isActive)
            ActiveRowAt(app, at, max);
        else if (ImGui::IsItemHovered())
            FillAt(ImGui::GetWindowDrawList(), at, max, WithAlpha(c.RowFill, 0.5f));
        float left = at.x + app.Px(ROW_PADDING), top = at.y + app.Px(ROW_PADDING_Y), textLeft = left + app.Px(BADGE + BADGE_GAP);
        DashedLineAt(app, textLeft, max.x, max.y - LineWidth(app), c.Line);
        DrawBadge(app, ImGui::GetWindowDrawList(), Snap(app, ImVec2(left, top)), Snap(app, app.Px(BADGE)), 0, row.BadgeUrl);
        DrawEnd(app, row, ImVec2(max.x - app.Px(ROW_PADDING), top), isActive);
        DrawTexts(app, row, ImVec2(textLeft, top), isActive);
        if (isExpanded)
            DrawMore(app, row, ImVec2(left, at.y + body + app.Px(ROW_PADDING_Y)), max.x - app.Px(ROW_PADDING), isActive, index);
        ImGui::PopID();

        if (Reveal == row.Id && isExpanded)
        {
            Reveal = 0;
            ImGui::ScrollToRect(ImGui::GetCurrentWindow(), ImRect(at, max), ImGuiScrollFlags_KeepVisibleEdgeY);
            app.KeepMoving();
        }
        if (isPressed)
            Toggle(app, row);
    }

    void Toggle(App& app, const Row& row)
    {
        if (Expanded.erase(row.Id) == 0)
        {
            Expanded.insert(row.Id);
            Reveal = row.Id;
        }
        // its new height shows in the next pass
        app.KeepMoving();
    }

    // which row has the focus, on itself or on its button
    void KeepFocus(const Row& row, int index)
    {
        if (!ImGui::IsItemFocused())
            return;
        // not under a press, whose row would move away from it
        if (FocusRow != row.Id && index == 0 && !ImGui::IsItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            ImGui::SetScrollY(0);
        FocusRow = row.Id;
        FocusIndex = index;
    }

    static void DrawEnd(App& app, const Row& row, ImVec2 topRight, bool isActive)
    {
        const TerminalColors& c = app.Terminal();
        std::string points = std::to_string(row.Points) + " PTS";
        ImVec2 size = TextSize(app, app.Mono, MONO_14, points.c_str());
        TextAt(app, app.Mono, MONO_14, ImVec2(topRight.x - size.x, topRight.y), c.Ink, points.c_str());
        if (*row.State)
            LabelAt(app, MONO_12, ImVec2(topRight.x - LabelSize(app, MONO_12, row.State).x, topRight.y + size.y + app.Px(LINE_GAP)),
                !row.Locked ? c.Ink : isActive ? c.RowDetail : c.Dim, row.State);
    }

    void DrawTexts(App& app, const Row& row, ImVec2 pos, bool isActive) const
    {
        const TerminalColors& c = app.Terminal();
        ImU32 title = isActive ? c.RowTitle : c.Ink, detail = isActive ? c.RowDetail : c.Dim;
        float titleLine = FontPx(app, app.Mono, MONO_14), line = FontPx(app, app.Mono, MONO_12), y = pos.y;
        for (const std::string& text : row.TitleFit)
        {
            ImVec2 size = LabelAt(app, MONO_14, ImVec2(pos.x, y), title, text, TITLE_SPACING);
            if (row.Missable && &text == &row.TitleFit.back())
                WarningAt(app, ImVec2(pos.x + size.x + app.Px(8), y + (titleLine - app.Px(WARNING)) / 2), WARNING, title,
                    isActive ? c.RowFill : c.Ground);
            y += titleLine;
        }
        y += app.Px(LINE_GAP);
        for (const std::string& text : row.DescriptionFit)
        {
            TextAt(app, app.Mono, MONO_12, ImVec2(pos.x, y), detail, text.c_str());
            y += line;
        }
        if (!HasProgress(row))
            return;
        y += app.Px(2 * LINE_GAP);
        float textWidth = TextSize(app, app.Mono, MONO_12, row.Progress.c_str()).x;
        float barWidth = std::max(row.FittedWidth - textWidth - app.Px(10), 0.f);
        CellBarAt(app, ImVec2(pos.x, y + (line - app.Px(8)) / 2), barWidth, row.Measured.Value, row.Measured.Target, c.Selected, c.CellOff, 8);
        TextAt(app, app.Mono, MONO_12, ImVec2(pos.x + barWidth + app.Px(10), y), detail, row.Progress.c_str());
    }

    void DrawMore(App& app, const Row& row, ImVec2 pos, float right, bool isActive, int index)
    {
        const TerminalColors& c = app.Terminal();
        if (row.Missable)
        {
            ImU32 color = isActive ? c.RowDetail : c.Dim;
            float line = FontPx(app, app.Mono, MONO_12), x = pos.x + app.Px(WARNING + 8);
            WarningAt(app, ImVec2(pos.x, pos.y + (line - app.Px(WARNING)) / 2), WARNING, color, isActive ? c.RowFill : c.Ground);
            TextAt(app, app.Mono, MONO_12, ImVec2(x, pos.y), color, Ellipsize(app, app.Mono, MONO_12, MISSABLE, right - x).c_str());
            pos.y += line + app.Px(ROW_PADDING_Y);
        }
        BoxButtonSpec spec;
        spec.Text = VIEW;
        spec.Compact = true;
        spec.Width = LabelSize(app, MONO_13, VIEW).x + app.Px(28);
        ImGui::SetCursorScreenPos(ImVec2(right - spec.Width, pos.y));
        if (BoxButton(app, "##view", spec))
            app.OpenUrl("https://retroachievements.org/achievement/" + std::to_string(row.Id));
        KeepFocus(row, index);
    }

    bool Built = false;
    uint32_t Seen = 0;
    Frontend::Achievements::Session Session;
    bool Hardcore = false;
    std::vector<Row> Rows;
    std::vector<Set> Sets;
    std::vector<std::string> TabTexts;
    std::vector<const char*> TabLabels;
    float TabScale = 0; // the scale they're cut for, 0 for new sets
    int TabIndex = 0;
    bool ResetScroll = false;
    std::unordered_set<uint32_t> Expanded;
    uint32_t FocusRow = 0; // the achievement with the focus, and its place in the set's list
    int FocusIndex = 0;
    uint32_t Reveal = 0; // the one just expanded, to scroll into sight
    uint32_t Unlocked = 0, Total = 0, Points = 0, TotalPoints = 0;
    std::string Counts;
};

}

bool HasAchievementList(Host& host)
{
    Frontend::Achievements* ra = host.Achievements;
    rc_client_t* client = ra ? ra->Client() : nullptr;
    if (!client)
        return false;
    Frontend::Achievements::Session session = ra->GetSession();
    return session.Active && session.Loaded && rc_client_has_achievements(client);
}

std::unique_ptr<Screen> MakeAchievementsScreen()
{
    return std::make_unique<AchievementsScreen>();
}

}
