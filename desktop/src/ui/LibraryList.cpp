// The library's list: a row for each game with its cover, when it was played, its file, and a button for its settings.
#include <algorithm>

#include "LibraryScreen.h"
#include "LibraryText.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

constexpr float ROW_HEIGHT = 76;
constexpr float ART = 56;
constexpr float ACTION_WIDTH = 48; // FlatRow's
constexpr float LIST_GAP = 14;

// three sliders in the middle of [min, max]
void SlidersAt(App& app, ImVec2 min, ImVec2 max, ImU32 color)
{
    constexpr float KNOBS[] = {0.65f, 0.2f, 0.5f};
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float side = Snap(app, app.Px(18)), line = LineWidth(app, 2);
    ImVec2 at = Snap(app, ImVec2((min.x + max.x - side) / 2, (min.y + max.y - side) / 2));
    for (int i = 0; i < 3; i++)
    {
        float y = Snap(app, at.y + side * (2 * i + 1) / 6), x = Snap(app, at.x + side * KNOBS[i]);
        FillAt(draw, ImVec2(at.x, y), ImVec2(at.x + side, y + line), color);
        FillAt(draw, ImVec2(x, y - line), ImVec2(x + 2 * line, y + 2 * line), color);
    }
}

std::string RowSummary(const Frontend::LibraryEntry& e)
{
    std::string state = e.State == Frontend::LibraryEntry::kNotRead ? "Online only" : e.State == Frontend::LibraryEntry::kFailed
        ? "Couldn't be read" : LastPlayedText(e.LastPlayed);
    return UpperCase(state) + " \xc2\xb7 " + e.FileName;
}

}

void LibraryScreen::DrawRow(App& app, int index, int shown)
{
    const TerminalColors& c = app.Terminal();
    const LibraryEntry& e = *Visible[index];
    ImGui::PushID((int)(e.Id ^ (e.Id >> 32)));
    ImVec2 pos = ImGui::GetCursorScreenPos();
    // the shown game's row stays marked while the focus is on a control or its button
    if (index == shown)
        ActiveRowAt(app, pos, ImVec2(pos.x + ImGui::GetContentRegionAvail().x, pos.y + app.Px(ROW_HEIGHT)));
    FlatRowSpec spec;
    spec.Title = e.Name();
    spec.Summary = RowSummary(e);
    spec.End = RowEnd::Value;
    spec.Value = e.DsiWare ? "DSiWare" : "DS";
    spec.ValueColor = c.DsTag;
    spec.Height = ROW_HEIGHT;
    spec.LeadingWidth = ART;
    spec.Action = " ";
    spec.CanHold = true;
    int settling = RefocusFrames;
    RowResult row = FlatRow(app, "##rom", spec, !WantsControl && index == shown);
    ImGui::PopID();
    bool hasFocus = (row.Focused || row.ActionFocused) && !IsFocusSettling(settling);

    float art = app.Px(ART), top = (row.Min.y + row.Max.y - art) / 2;
    GameThumbnail(app, Crests, e, ImVec2(row.Leading.x, top), ImVec2(row.Leading.x + art, top + art), 2);
    bool isLit = row.Active || row.ActionFocused || index == shown;
    SlidersAt(app, ImVec2(row.Max.x - app.Px(ACTION_WIDTH), row.Min.y), row.Max, isLit ? c.Ink : c.Dim);

    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && row.Focused)
        IsClickOnShown = index == shown;
    if (hasFocus)
        Focused(app, e, row.ActionFocused ? Part::Settings : Part::Game);
    // a click on another game's row only shows it
    bool isPlay = row.Pressed && (IsClickOnShown || !ImGui::IsMouseReleased(ImGuiMouseButton_Left));
    PressGame(app, e, row.LongPressed ? PressKind::Long : isPlay ? PressKind::Short : PressKind::None);
    if (row.ActionPressed)
        OpenSettings(app, e);

    if (index == 0 && TakeMove(hasFocus, ImGuiDir_Up))
        FocusControls();
    if (index + 1 == (int)Visible.size())
        (void)TakeMove(hasFocus, ImGuiDir_Down);
    (void)TakeMove(row.Focused, ImGuiDir_Left);
    (void)TakeMove(row.ActionFocused, ImGuiDir_Right);
}

void LibraryScreen::DrawList(App& app, const Place& place)
{
    float top = Snap(app, place.ControlsTop + app.Px(LIBRARY_CONTROL + LIST_GAP)), left = place.Min.x + place.Margin;
    ImVec2 max(place.GamesRight - place.Margin, place.GamesBottom);
    FillAt(ImGui::GetWindowDrawList(), ImVec2(left, top), ImVec2(max.x, top + LineWidth(app)), app.Terminal().Line);
    ImVec2 min(left, top + LineWidth(app));
    ImGui::SetCursorScreenPos(min);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::BeginChild("##list", ImVec2(max.x - min.x, max.y - min.y), ImGuiChildFlags_NavFlattened);
    if (DragIn(app, min, max))
        ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);
    int shown = ShownIndex(app);
    ImGuiListClipper clipper;
    clipper.Begin((int)Visible.size(), app.Px(ROW_HEIGHT));
    if (WantFocus)
        clipper.IncludeItemByIndex(shown);
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
            DrawRow(app, i, shown);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

}
