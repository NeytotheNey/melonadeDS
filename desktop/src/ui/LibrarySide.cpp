// What the library says about the shown game, beside the games in a wide window and below them in a tall one: its title, facts and PLAY.
#include <algorithm>

#include "imgui_internal.h"
#include "LibraryScreen.h"
#include "LibraryText.h"
#include "Ui.h"
#include "version.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

constexpr float SMALL_TITLE = 20;
// the letters' size for a button's height
constexpr float PLAY_LETTERS = 1.08f;
constexpr float LIST_PLAY_HEIGHT = 76;
constexpr float FACT_GAP = 12;

struct Fact
{
    std::string Label, Value;
};

std::vector<Fact> FactsOf(const Frontend::LibraryEntry& e, bool isFull)
{
    std::vector<Fact> facts;
    if (isFull)
        facts.push_back({"System", UpperCase(e.System == Frontend::RomSystem::Gba ? "Game Boy Advance" : e.DsiWare ? "DSiWare" : "Nintendo DS")});
    facts.push_back({"Last played", UpperCase(LastPlayedText(e.LastPlayed))});
    if (e.PlayTime > 0)
        facts.push_back({"Play time", UpperCase(PlayTimeText(e.PlayTime))});
    if (isFull)
        facts.push_back({"File", e.FileName});
    return facts;
}

// a dim label and its value at the end, or under it where they don't fit on one line
bool IsOneLine(App& app, const Fact& fact, float width)
{
    return LabelSize(app, MONO_13, fact.Label, 0).x + app.Px(FACT_GAP) + TextSize(app, app.Mono, MONO_13, fact.Value.c_str()).x <= width;
}

// The facts at the bottom of [min, max], under a dashed line; the last ones go when it's too low for all.
void FactsAt(App& app, const std::vector<Fact>& facts, bool isFull, ImVec2 min, ImVec2 max)
{
    const TerminalColors& c = app.Terminal();
    float gap = app.Px(isFull ? 12 : 7), line = FontPx(app, app.Mono, MONO_13), width = max.x - min.x;
    std::vector<float> heights {app.Px(isFull ? 8 : 6)};
    for (const Fact& fact : facts)
        heights.push_back(IsOneLine(app, fact, width) ? line : 2 * line);
    int shown = FittingCount(heights, gap, max.y - min.y);
    float y = max.y + gap;
    for (int i = 0; i < shown; i++)
        y -= heights[i] + gap;
    for (int i = 0; i < shown; i++)
    {
        if (i == 0)
            DashedLineAt(app, min.x, max.x, y + heights[0], c.Line);
        else
        {
            const Fact& fact = facts[i - 1];
            LabelAt(app, MONO_13, ImVec2(min.x, y), c.Dim, fact.Label, 0);
            std::string value = Ellipsize(app, app.Mono, MONO_13, fact.Value, width);
            bool isOneLine = heights[i] <= line;
            float x = isOneLine ? max.x - TextSize(app, app.Mono, MONO_13, value.c_str()).x : min.x;
            TextAt(app, app.Mono, MONO_13, ImVec2(x, isOneLine ? y : y + line), c.Ink, value.c_str());
        }
        y += heights[i] + gap;
    }
}

void DetailsLabelAt(App& app, ImVec2 pos, bool isHovered)
{
    ImU32 color = isHovered ? app.Terminal().Ink : app.Terminal().Dim;
    LabelAt(app, MONO_12, pos, color, std::string("Details ") + ARROW_NEXT, 0);
}

}

float AppTitleAt(App& app, ImVec2 pos, float right, float size, bool hasVersion)
{
    const TerminalColors& c = app.Terminal();
    BigLine name = FitBig(app, "melonade", size), accent = FitBig(app, "DS", size);
    float y = pos.y + BigLineTop(name), end = pos.x + name.Size.x + name.Pixel;
    BigAt(app, name, ImVec2(pos.x, y), c.Ink);
    BigAt(app, accent, ImVec2(end, y), c.Dark ? c.Accent : c.Ink);
    end += accent.Size.x;
    const char* version = "v" MELONADE_VERSION_NAME;
    ImVec2 number = TextSize(app, app.Mono, MONO_12, version);
    if (hasVersion && end + app.Px(8) + number.x <= right)
        TextAt(app, app.Mono, MONO_12, ImVec2(right - number.x, pos.y + (BigLineHeight(name) - number.y) / 2), c.Dim, version);
    return pos.y + BigLineHeight(name);
}

float LibraryScreen::DrawTitle(App& app, const std::string& title, const std::vector<TitleSize>& sizes, ImVec2 pos, float width)
{
    if (title != TitleText || width != TitleWidth || app.GetScale() != TitleScale || sizes != TitleSizes)
    {
        TitleLines = FitTitle(app, title, sizes, width);
        TitleText = title;
        TitleWidth = width;
        TitleScale = app.GetScale();
        TitleSizes = sizes;
    }
    for (const BigLine& line : TitleLines)
    {
        BigAt(app, line, ImVec2(pos.x, pos.y + BigLineTop(line)), app.Terminal().Ink);
        pos.y += BigLineHeight(line);
    }
    return pos.y;
}

// the game's details for the mouse and touch, since a controller has Select; true under the mouse
bool LibraryScreen::DetailsLink(App& app, ImVec2 min, ImVec2 max)
{
    if (max.x <= min.x || max.y <= min.y)
        return false;
    ImGui::SetCursorScreenPos(min);
    if (ImGui::InvisibleButton("##details", ImVec2(max.x - min.x, max.y - min.y), ImGuiButtonFlags_NoNavFocus))
        Details(app);
    return ImGui::IsItemHovered();
}

void LibraryScreen::DrawPlay(App& app, ImVec2 min, float width, float height)
{
    ImGui::SetCursorScreenPos(min);
    // for the mouse and touch, as a controller starts the game with A
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    // a press belongs to the game that was shown when it began
    const LibraryEntry& game = *Shown(app);
    ImGui::PushID((int)(game.Id ^ (game.Id >> 32)));
    bool isPressed = PlayButton(app, "##play", "Play", width, height, height * PLAY_LETTERS);
    ImGui::PopID();
    ImGui::PopItemFlag();
    if (ImGui::IsItemDeactivated())
        RefocusGame();
    if (isPressed)
        Play(app, game);
}

void LibraryScreen::DrawSide(App& app, const Place& place)
{
    const TerminalColors& c = app.Terminal();
    const LibrarySizes& sizes = place.Sizes;
    ImVec2 min(place.GamesRight, place.Min.y), max = place.Max;
    if (!place.IsList && !Visible.empty())
        DrawSideBackdrop(app, place);
    FillAt(ImGui::GetWindowDrawList(), min, ImVec2(min.x + LineWidth(app), max.y), c.Line);
    bool isNarrow = sizes.Side < 320, isLow = sizes.Play < 130;
    float margin = app.Px(isNarrow ? 16 : 26), left = min.x + margin, right = max.x - margin;
    float y = AppTitleAt(app, ImVec2(left, min.y + app.Px(isLow ? 10 : 18)), right, isNarrow || isLow ? BIG_TITLE : BIG_HEADING, true);
    const LibraryEntry* game = Shown(app);
    if (!game)
        return;
    bool isHovered = DetailsLink(app, ImVec2(min.x + LineWidth(app), y), ImVec2(max.x, place.PlayTop));
    std::vector<TitleSize> titles {{BIG_HEADLINE, 3}, {BIG_HEADING, 4}, {BIG_TITLE, 4}, {SMALL_TITLE, 6}};
    titles.erase(titles.begin(), titles.begin() + (isLow ? 2 : isNarrow ? 1 : 0));
    y = DrawTitle(app, game->Name(), titles, ImVec2(left, y + app.Px(isLow ? 10 : 40)), right - left) + app.Px(8);
    DetailsLabelAt(app, ImVec2(left, y), isHovered);
    y += FontPx(app, app.Mono, MONO_12);
    float bottom = place.PlayTop - app.Px(isLow ? 10 : 26), warningTop = y + app.Px(isLow ? 4 : 12);
    if (float warning = SaveClashAt(app, *game, ImVec2(left, warningTop), right - left, bottom - warningTop); warning > 0)
        y = warningTop + warning;
    FactsAt(app, FactsOf(*game, !isLow), !isLow, ImVec2(left, y), ImVec2(right, bottom));
    DrawPlay(app, ImVec2(min.x, place.PlayTop), max.x - min.x, sizes.Play);
}

void LibraryScreen::DrawFoot(App& app, const Place& place)
{
    const TerminalColors& c = app.Terminal();
    const LibrarySizes& sizes = place.Sizes;
    ImVec2 min(place.Min.x, place.StripBottom), max(place.Max.x, place.PlayTop);
    FillAt(ImGui::GetWindowDrawList(), min, place.Max, c.Ground);
    if (place.IsList)
        FillAt(ImGui::GetWindowDrawList(), min, ImVec2(max.x, min.y + LineWidth(app)), c.Line);
    bool isHovered = DetailsLink(app, min, max);
    float left = min.x + app.Px(18), right = max.x - app.Px(18), y = min.y + app.Px(10);
    float link = LabelSize(app, MONO_12, std::string("Details ") + ARROW_NEXT, 0).x;
    std::string status = PositionText(app) + " \xc2\xb7 " + OrderText(app);
    LabelAt(app, MONO_12, ImVec2(left, y), c.Dim, FitLabel(app, MONO_12, status, right - left - link - app.Px(12), 0), 0);
    DetailsLabelAt(app, ImVec2(right - link, y), isHovered);
    y += FontPx(app, app.Mono, MONO_12) + app.Px(6);
    int lines = !place.IsList && sizes.Info >= 200 ? 2 : 1;
    std::vector<TitleSize> titles {{40, lines}, {BIG_TITLE, lines}, {SMALL_TITLE, 2}};
    if (place.IsList)
        titles = {{BIG_TITLE, 1}, {SMALL_TITLE, 1}};
    const LibraryEntry& game = *Shown(app);
    y = DrawTitle(app, game.Name(), titles, ImVec2(left, y), right - left);
    if (!place.IsList)
    {
        float bottom = max.y - app.Px(14);
        y += SaveClashAt(app, game, ImVec2(left, y), right - left, bottom - y);
        FactsAt(app, FactsOf(game, false), false, ImVec2(left, y), ImVec2(right, bottom));
    }
    DrawPlay(app, ImVec2(place.Min.x, place.PlayTop), max.x - min.x, place.IsList ? LIST_PLAY_HEIGHT : sizes.Play);
}

}
