// The Terminal look's rows, buttons, tabs, fields and dialogs; each is an ImGui item the focus can be on.
#include "Terminal.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "imgui_internal.h"
#include "ControlsInternal.h"
#include "Screens.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

constexpr float CONTROL_HEIGHT = 44;
constexpr float BAR = 3;
constexpr float DISABLED = 0.4f;
constexpr float DISABLED_SUMMARY = 0.65f; // a disabled row's summary often says why, so it stays readable
constexpr int SUMMARY_LINES = 3;
constexpr int TITLE_LINES = 2;
constexpr float ROW_PADDING = 16, ROW_CONTROL_GAP = 12;
constexpr float ROW_ICON = 28, ROW_ICON_GAP = 16;

ImU32 Faded(ImU32 color, bool enabled, float alpha = DISABLED)
{
    return enabled ? color : WithAlpha(color, alpha);
}

// a frame inside the item while it has the focus: at the edge of a clear box, a little inside a filled one
void FocusFrameAt(App& app, ImVec2 min, ImVec2 max, bool isSolid, ImU32 onSolid)
{
    BoxAt(app, min, max, {0, isSolid ? onSolid : app.Terminal().Ink, 2, isSolid ? 4.f : 0.f});
}

// one box of tabs or choices
void SegmentAt(App& app, ImVec2 min, ImVec2 max, const std::string& text, const std::string& count, bool isSelected, bool isHovered)
{
    const TerminalColors& c = app.Terminal();
    ImU32 ink = isSelected ? c.OnSelected : isHovered ? c.Ink : c.SegmentText;
    BoxAt(app, min, max, {isSelected ? c.Selected : 0, isSelected ? c.Selected : c.SegmentLine});
    float gap = count.empty() ? 0 : app.Px(8), countWidth = count.empty() ? 0 : LabelSize(app, MONO_13, count).x;
    float room = max.x - min.x - app.Px(8) - countWidth - gap;
    float spacing = LabelSize(app, MONO_13, text).x <= room ? LABEL_SPACING : 0;
    std::string fitted = FitLabel(app, MONO_13, text, room, spacing);
    ImVec2 size = LabelSize(app, MONO_13, fitted, spacing);
    float x = (min.x + max.x - size.x - gap - countWidth) / 2, y = (min.y + max.y - size.y) / 2;
    LabelAt(app, MONO_13, ImVec2(x, y), ink, fitted, spacing);
    if (!count.empty())
        LabelAt(app, MONO_13, ImVec2(x + size.x + gap, y), ink, count);
}

// a mouse-only box, such as L and R beside the tabs
bool StepBox(App& app, const char* id, ImVec2 pos, const char* text)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 size(app.Px(CONTROL_HEIGHT), app.Px(CONTROL_HEIGHT));
    ImGui::SetCursorScreenPos(pos);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    bool pressed = ImGui::InvisibleButton(id, size);
    ImGui::PopItemFlag();
    ImVec2 max(pos.x + size.x, pos.y + size.y);
    BoxAt(app, pos, max, {ImGui::IsItemHovered() ? c.Pressed : 0, c.SegmentLine});
    ImVec2 t = LabelSize(app, MONO_13, text);
    LabelAt(app, MONO_13, ImVec2((pos.x + max.x - t.x) / 2, (pos.y + max.y - t.y) / 2), c.Ink, text);
    return pressed;
}

// PLAY's letters stay off its cut corner and the focus frame along it
float PlayEndRoom(App& app, float cut, float boxHeight, int pixels)
{
    float pixel = pixels / app.PixelsPerPoint();
    float lettersTop = (boxHeight - (BIG_CAPITAL_PIXELS + 2) * pixel) / 2 + pixel;
    float frame = app.Px(4 + 3) * 1.4142f;
    return std::max(cut - lettersTop + frame - app.Px(24) - pixel, 0.f);
}

// 45 degree lines over the last third of the box, inside its cut top right corner
void HatchAt(App& app, ImVec2 min, ImVec2 max, float cut, ImU32 color)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float left = max.x - (max.x - min.x) * 0.34f, height = max.y - min.y, width = app.Px(5), step = app.Px(18) * 1.4142f;
    draw->PushClipRect(ImVec2(left, min.y), max, true);
    for (float x = left; x < max.x + height; x += step)
    {
        // the cut runs across the lines, so it only shortens them
        float start = std::max((x - (max.x - cut)) / 2, -width);
        if (start < height)
            draw->AddLine(ImVec2(x - start, min.y + start), ImVec2(x - height - width, max.y + width), color, width);
    }
    draw->PopClipRect();
}

}

// ---- shared with Widgets.cpp

bool RowItem(const char* id, ImVec2 size, bool enabled, bool focusesOnClick)
{
    if (!enabled)
        ImGui::BeginDisabled();
    int flags = ImGuiButtonFlags_EnableNav | (focusesOnClick ? 0 : (int)ImGuiButtonFlags_NoNavFocus);
    bool pressed = ImGui::InvisibleButton(id, size, flags);
    if (!enabled)
        ImGui::EndDisabled();
    return pressed && enabled;
}

bool PressedLeft()
{
    return ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft)
        || ImGui::IsKeyPressed(ImGuiKey_GamepadLStickLeft);
}

bool PressedRight()
{
    return ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight)
        || ImGui::IsKeyPressed(ImGuiKey_GamepadLStickRight);
}

void RowBackAt(App& app, ImVec2 min, ImVec2 max, bool active)
{
    if (active)
        ActiveRowAt(app, min, max);
    else if (ImGui::IsItemHovered())
        FillAt(ImGui::GetWindowDrawList(), min, max, WithAlpha(app.Terminal().RowFill, 0.5f));
}

// ---- rows

PressKind HoldPress(App& app)
{
    auto isDown = [](ImGuiKey key) { return ImGui::IsKeyDown(key); };
    auto isNew = [](ImGuiKey key) { return ImGui::GetKeyData(key)->DownDuration == 0; };
    PressInput input;
    input.Item = ImGui::GetItemID();
    input.IsActive = ImGui::IsItemActive();
    input.IsHovered = ImGui::IsItemHovered();
    input.IsFocused = ImGui::IsItemFocused();
    input.IsEnterDown = isDown(ImGuiKey_Enter) || isDown(ImGuiKey_KeypadEnter);
    input.IsActivated = ImGui::IsItemActivated();
    input.IsByMouse = GImGui->ActiveIdSource == ImGuiInputSource_Mouse;
    // not by that source, which is the keyboard for A too while a key such as Enter is held
    input.IsConfirmNew = isNew(ImGuiKey_GamepadFaceDown) || isNew(ImGuiKey_Space);
    input.IsEnterNew = isNew(ImGuiKey_Enter) || isNew(ImGuiKey_KeypadEnter);
    input.Now = app.Now();
    input.Frame = ImGui::GetFrameCount();
    PressKind kind = app.Press.Update(input);
    if (app.Press.IsHeld(input.Item))
        app.KeepMoving();
    return kind;
}

// what [row] shows at its end, before [right]; returns where the texts have to stop
static float RowEndAt(App& app, const FlatRowSpec& spec, RowResult& row, float left, float right, float middle)
{
    const TerminalColors& c = app.Terminal();
    // only the light theme fills the row with the accent, where no other color stays readable
    bool onFill = row.Active && !c.Dark;
    switch (spec.End)
    {
    case RowEnd::None:
        break;
    case RowEnd::Arrow:
    case RowEnd::Check:
    {
        const char* text = spec.End == RowEnd::Arrow ? ARROW_NEXT : TICK;
        ImVec2 size = TextSize(app, app.Mono, MONO_16, text);
        right -= size.x;
        if (spec.End == RowEnd::Arrow || spec.On)
            TextAt(app, app.Mono, MONO_16, ImVec2(right, middle - size.y / 2), spec.End == RowEnd::Arrow ? row.DetailColor : row.TitleColor, text);
        right -= app.Px(16);
        break;
    }
    case RowEnd::Value:
    {
        std::string value = Ellipsize(app, app.Mono, MONO_13, spec.Value, (right - left) * 0.6f);
        ImVec2 size = TextSize(app, app.Mono, MONO_13, value.c_str());
        right -= size.x;
        TextAt(app, app.Mono, MONO_13, ImVec2(right, middle - size.y / 2), Faded(onFill || !spec.ValueColor ? c.Ink : spec.ValueColor, spec.Enabled),
            value.c_str());
        right -= app.Px(16);
        break;
    }
    case RowEnd::Toggle:
    {
        RowInk ink(c, row.Active);
        ink.Box = Faded(ink.Box, spec.Enabled);
        ink.BoxText = Faded(ink.BoxText, spec.Enabled);
        ink.Selected = Faded(ink.Selected, spec.Enabled);
        right -= ToggleBoxAt(app, ImVec2(right, middle), spec.On, ink) + app.Px(16);
        break;
    }
    case RowEnd::Space:
        right -= app.Px(spec.EndWidth);
        row.End = ImVec2(right, row.Min.y + app.Px(8));
        right -= app.Px(16);
        break;
    }
    return right;
}

RowResult FlatRow(App& app, const char* id, const FlatRowSpec& spec, bool isDefault)
{
    const TerminalColors& c = app.Terminal();
    RowResult row;
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x, height = app.Px(spec.Height);
    float action = spec.Action ? app.Px(48) : 0;
    row.Min = pos;
    row.Max = ImVec2(pos.x + width, pos.y + height);
    ImGui::PushID(id);
    row.Pressed = RowItem("##row", ImVec2(width - action, height), spec.Enabled, !spec.CanHold);
    app.TrackFocus(isDefault);
    row.Focused = ImGui::IsItemFocused();
    if (spec.CanHold && spec.Enabled)
    {
        PressKind press = HoldPress(app);
        row.Pressed = press == PressKind::Short;
        row.LongPressed = press == PressKind::Long;
    }
    row.Active = row.Focused || ImGui::IsItemActive();
    RowBackAt(app, row.Min, row.Max, row.Active);
    row.TitleColor = Faded(row.Active ? c.RowTitle : spec.Danger ? c.Danger : c.Ink, spec.Enabled);
    // (on the light theme's focus fill red doesn't show)
    row.DetailColor = Faded(spec.HasWarning && !(row.Active && !c.Dark) ? c.Danger : row.Active ? c.RowDetail : c.Dim, spec.Enabled);

    float middle = pos.y + height / 2, left = pos.x + app.Px(BAR + 16), right = row.Max.x - (action > 0 ? action : app.Px(12));
    row.Leading = ImVec2(left, pos.y + app.Px(8));
    if (spec.LeadingWidth > 0)
        left += app.Px(spec.LeadingWidth + 16);
    if (spec.Divider)
        DashedLineAt(app, spec.LeadingWidth > 0 ? left : pos.x, row.Max.x, row.Max.y - LineWidth(app), c.Line);
    right = RowEndAt(app, spec, row, left, right, middle);

    float room = std::max(right - left, 0.f), titleHeight = FontPx(app, app.Mono, MONO_16);
    float detailHeight = spec.Summary.empty() ? 0 : app.Px(4) + FontPx(app, app.Mono, MONO_13);
    float top = middle - (titleHeight + detailHeight) / 2;
    if (spec.Capitals)
        LabelAt(app, MONO_16, ImVec2(left, top), row.TitleColor, FitLabel(app, MONO_16, spec.Title, room));
    else
        TextAt(app, app.Mono, MONO_16, ImVec2(left, top), row.TitleColor, Ellipsize(app, app.Mono, MONO_16, spec.Title, room).c_str());
    if (!spec.Summary.empty())
        TextAt(app, app.Mono, MONO_13, ImVec2(left, top + titleHeight + app.Px(4)), row.DetailColor,
            Ellipsize(app, app.Mono, MONO_13, spec.Summary, room).c_str());

    if (spec.Action)
    {
        ImGui::SetCursorScreenPos(ImVec2(row.Max.x - action, pos.y));
        row.ActionPressed = RowItem("##action", ImVec2(action, height), true, !spec.CanHold);
        app.TrackFocus(false);
        row.ActionFocused = ImGui::IsItemFocused();
        ImVec2 min(row.Max.x - action, middle - action / 2), max(row.Max.x, middle + action / 2);
        bool isLit = row.ActionFocused || row.Active || ImGui::IsItemHovered();
        if (row.ActionFocused)
            FocusFrameAt(app, min, max, true, c.Ink);
        ImVec2 size = TextSize(app, app.Mono, MONO_16, spec.Action);
        TextAt(app, app.Mono, MONO_16, ImVec2((min.x + max.x - size.x) / 2, middle - size.y / 2), isLit ? c.Ink : c.Dim, spec.Action);
    }
    ImGui::PopID();
    return row;
}

SettingRowResult SettingRow(App& app, const char* id, const std::string& title, const std::string& summary, float controlWidth,
    float controlHeight, ControlPlace place, bool isDefault, bool enabled, const LineIcon* icon)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x, padding = app.Px(ROW_PADDING), gap = app.Px(ROW_CONTROL_GAP);
    float inner = std::max(width - 2 * padding, 0.f), wanted = std::min(app.Px(controlWidth), inner), control = app.Px(controlHeight);
    bool isBelow = place == ControlPlace::Below || (place == ControlPlace::EndOrBelow && inner - wanted - gap < app.Px(220));
    float iconRoom = icon ? app.Px(ROW_ICON + ROW_ICON_GAP) : 0;
    float textWidth = std::max((isBelow || wanted <= 0 ? inner : inner - wanted - gap) - iconRoom, 0.f);

    std::vector<BigLine> titles = WrapBig(app, title, BIG_TITLE, textWidth, TITLE_LINES);
    float titleLine = BigLineHeight(titles[0]), titleHeight = titles.size() * titleLine, summaryLine = FontPx(app, app.Mono, MONO_12);
    std::vector<std::string> lines;
    if (!summary.empty())
        lines = WrapLines(app, app.Mono, MONO_12, summary, textWidth, SUMMARY_LINES);
    float texts = titleHeight + lines.size() * summaryLine;
    float content = isBelow ? texts + app.Px(8) + control : std::max(texts, control);
    float height = Snap(app, std::max(content + app.Px(10), app.Px(55)));

    SettingRowResult row {false, false, RowInk(c, false), {}, isBelow ? inner : wanted};
    row.Pressed = RowItem(id, ImVec2(width, height), enabled);
    app.TrackFocus(isDefault);
    row.Focused = ImGui::IsItemFocused();
    bool active = row.Focused || ImGui::IsItemActive();
    row.Ink = RowInk(c, active);
    RowBackAt(app, pos, ImVec2(pos.x + width, pos.y + height), active);

    float contentTop = pos.y + (height - content) / 2, x = pos.x + padding;
    float y = isBelow ? contentTop : pos.y + (height - texts) / 2;
    ImU32 titleColor = Faded(row.Ink.Title, enabled);
    if (icon)
        LineIconAt(app, *icon, ROW_ICON, ImVec2(x, y + (texts - app.Px(ROW_ICON)) / 2), titleColor);
    float textX = x + iconRoom;
    for (const BigLine& line : titles)
    {
        BigAt(app, line, ImVec2(textX, y + BigLineTop(line)), titleColor);
        y += titleLine;
    }
    for (const std::string& text : lines)
    {
        TextAt(app, app.Mono, MONO_12, ImVec2(textX, y), Faded(row.Ink.Detail, enabled, DISABLED_SUMMARY), text.c_str());
        y += summaryLine;
    }
    row.Control = isBelow ? ImVec2(x, contentTop + texts + app.Px(8))
                          : ImVec2(pos.x + width - padding - wanted, pos.y + (height - control) / 2);
    if (!enabled)
    {
        for (ImU32* color : {&row.Ink.Value, &row.Ink.Box, &row.Ink.BoxText, &row.Ink.Selected, &row.Ink.CellOff})
            *color = WithAlpha(*color, DISABLED);
    }
    return row;
}

bool HasIconRoom(App& app, const std::string& title, float width, float controlWidth)
{
    float room = width - app.Px(2 * ROW_PADDING + controlWidth + ROW_CONTROL_GAP + ROW_ICON + ROW_ICON_GAP);
    // a cut title ends with an ellipsis
    return title.ends_with(WrapBig(app, title, BIG_TITLE, std::max(room, 0.f), TITLE_LINES).back().Text);
}

int SelectorRowWith(App& app, const char* id, const char* title, const char* summary, const char* value, const SelectorState& state,
    bool isDefault, bool enabled, bool* confirmed)
{
    // the value wraps to a second line in its box rather than lose its end
    std::string capitals = UpperCase(value);
    float valueWidth = app.Px(SELECTOR_WIDTH - 2 * CONTROL_HEIGHT - 12), line = FontPx(app, app.Mono, MONO_13);
    std::vector<std::string> lines = WrapLines(app, app.Mono, MONO_13, capitals, valueWidth, 2);
    float textHeight = std::max<size_t>(lines.size(), 1) * line, cells = state.Total > 0 ? app.Px(4 + 6) : 0;
    float boxHeight = std::max(app.Px(CONTROL_HEIGHT), textHeight + cells + app.Px(8));
    SettingRowResult row = SettingRow(app, id, title, summary ? summary : "", SELECTOR_WIDTH, boxHeight / app.GetScale(), ControlPlace::EndOrBelow,
        isDefault, enabled);

    ImVec2 min = row.Control, max(min.x + row.ControlWidth, min.y + boxHeight);
    float arrow = app.Px(CONTROL_HEIGHT), width = LineWidth(app);
    int change = 0;
    if (row.Pressed)
    {
        // a click on an arrow steps; confirm, or a click elsewhere, is the caller's
        float x = ImGui::GetIO().MousePos.x;
        bool isClick = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
        if (isClick && x >= min.x && x < min.x + arrow)
            change = -1;
        else if (isClick && x >= max.x - arrow && x < max.x)
            change = 1;
        else if (confirmed)
            *confirmed = true;
        else
            change = 1;
    }
    if (row.Focused && !app.Busy)
        change = PressedLeft() ? -1 : PressedRight() ? 1 : change;

    ImDrawList* draw = ImGui::GetWindowDrawList();
    BoxAt(app, min, max, {0, row.Ink.Box});
    ImVec2 a = Snap(app, min), b = Snap(app, max);
    FillAt(draw, ImVec2(a.x + arrow - width, a.y), ImVec2(a.x + arrow, b.y), row.Ink.Box);
    FillAt(draw, ImVec2(b.x - arrow, a.y), ImVec2(b.x - arrow + width, b.y), row.Ink.Box);
    auto arrowAt = [&](const char* text, float x, bool hasValue)
    {
        ImVec2 size = TextSize(app, app.Mono, MONO_16, text);
        TextAt(app, app.Mono, MONO_16, ImVec2(x + (arrow - size.x) / 2, (min.y + max.y - size.y) / 2), Faded(row.Ink.BoxText, hasValue), text);
    };
    arrowAt(ARROW_BACK, min.x, state.HasPrevious);
    arrowAt(ARROW_NEXT, max.x - arrow, state.HasNext);
    float y = (min.y + max.y - textHeight - cells) / 2, middle = (min.x + max.x) / 2;
    for (const std::string& text : lines)
    {
        float w = TextSize(app, app.Mono, MONO_13, text.c_str()).x;
        TextAt(app, app.Mono, MONO_13, ImVec2(middle - w / 2, y), row.Ink.Value, text.c_str());
        y += line;
    }
    if (state.Total > 0)
    {
        float barWidth = std::min(max.x - min.x - 2 * arrow - app.Px(12), state.Total * app.Px(14) + (state.Total - 1) * app.Px(2));
        CellBarAt(app, ImVec2(middle - barWidth / 2, y + app.Px(4)), barWidth, state.Lit, state.Total, row.Ink.Selected, row.Ink.CellOff, 6);
    }
    return change;
}

int SelectorRow(App& app, const char* id, const char* title, const char* summary, const std::vector<std::string>& values, int index,
    bool isDefault, bool isScale, bool enabled)
{
    int count = (int)values.size();
    SelectorState state {index > 0, index < count - 1, index + 1, isScale && index >= 0 ? count : 0};
    bool isConfirmed = false;
    const char* value = index >= 0 && index < count ? values[index].c_str() : "";
    int change = SelectorRowWith(app, id, title, summary, value, state, isDefault, enabled, &isConfirmed);
    ImGuiID item = ImGui::GetItemID();
    if (isConfirmed && count > 0)
    {
        app.Push(MakePanelScreen("choices", title, "", [values, index, item](App& app)
        {
            for (int i = 0; i < (int)values.size(); i++)
            {
                FlatRowSpec spec;
                spec.Title = values[i];
                spec.End = RowEnd::Check;
                spec.On = i == index;
                spec.Height = 48;
                if (FlatRow(app, ("##value" + std::to_string(i)).c_str(), spec, i == std::max(index, 0)).Pressed)
                {
                    app.Pop();
                    app.OfferPick(item, i);
                    return;
                }
            }
        }));
    }
    int picked = app.TakePick(item);
    if (picked >= 0)
        return picked < count && picked != index ? picked : -1;
    int next = index + change;
    return change != 0 && next >= 0 && next < count ? next : -1;
}

int ChoicesRow(App& app, const char* id, const char* title, const char* summary, const std::vector<std::string>& values, int index,
    const std::vector<ImU32>& swatches, bool isDefault)
{
    const TerminalColors& c = app.Terminal();
    int count = (int)values.size();
    bool hasSwatches = !swatches.empty();
    float height = hasSwatches ? 80 : CONTROL_HEIGHT;
    SettingRowResult row = SettingRow(app, id, title, summary ? summary : "", 0, height, ControlPlace::Below, isDefault);
    float gap = app.Px(hasSwatches ? 8 : 5), room = row.ControlWidth - gap * (count - 1);
    float spacing = LABEL_SPACING;
    std::vector<float> widths;
    auto measure = [&](float padding)
    {
        widths.clear();
        for (const std::string& value : values)
            widths.push_back(hasSwatches ? 0 : LabelSize(app, MONO_13, value, spacing).x + padding);
        return std::accumulate(widths.begin(), widths.end(), 0.f);
    };
    if (measure(app.Px(26)) > room)
    {
        // as much of every label as there's room for
        spacing = 0;
        measure(0);
    }
    widths = ShareWidths(widths, room);

    int result = -1;
    float x = row.Control.x;
    for (int i = 0; i < count; i++)
    {
        ImVec2 min(x, row.Control.y), max(x + widths[i], row.Control.y + app.Px(height));
        bool isPicked = i == index;
        if (row.Pressed && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::IsMouseHoveringRect(min, max))
            result = i;
        const std::string& value = values[i];
        if (hasSwatches && i < (int)swatches.size())
        {
            float padding = app.Px(6), text = FontPx(app, app.Mono, MONO_12);
            BoxAt(app, min, max, {0, isPicked ? row.Ink.Value : row.Ink.Box, isPicked ? 2.f : 1.f});
            BoxAt(app, ImVec2(min.x + padding, min.y + padding), ImVec2(max.x - padding, max.y - 2 * padding - text), {swatches[i], 0});
            LabelAt(app, MONO_12, ImVec2(min.x + padding, max.y - padding - text), isPicked ? row.Ink.Value : row.Ink.BoxText,
                FitLabel(app, MONO_12, value, max.x - min.x - 2 * padding, 0), 0);
        }
        else
        {
            BoxAt(app, min, max, {isPicked ? c.Selected : 0, isPicked ? c.Selected : row.Ink.Box});
            std::string fitted = FitLabel(app, MONO_13, value, max.x - min.x - app.Px(8), spacing);
            ImVec2 size = LabelSize(app, MONO_13, fitted, spacing);
            LabelAt(app, MONO_13, ImVec2((min.x + max.x - size.x) / 2, (min.y + max.y - size.y) / 2), isPicked ? c.OnSelected : row.Ink.BoxText, fitted, spacing);
        }
        x += widths[i] + gap;
    }
    if (row.Focused && !app.Busy && (PressedLeft() || PressedRight()))
    {
        int next = index + (PressedRight() ? 1 : -1);
        result = next >= 0 && next < count ? next : -1;
    }
    return result == index ? -1 : result;
}

// ---- buttons, tabs, fields

bool BoxButton(App& app, const char* id, const BoxButtonSpec& spec, bool isDefault)
{
    const TerminalColors& c = app.Terminal();
    float size = spec.Compact ? MONO_13 : MONO_14, spacing = spec.Compact ? LABEL_SPACING : WIDE_SPACING, padding = app.Px(spec.Compact ? 14 : 18);
    ImVec2 text = LabelSize(app, size, spec.Text, spacing), trailing = LabelSize(app, size, spec.Trailing, spacing);
    float trailingRoom = spec.Trailing.empty() ? 0 : trailing.x + app.Px(10);
    float width = spec.Width > 0 ? spec.Width : spec.Compact ? std::max(text.x + trailingRoom + 2 * padding, app.Px(CONTROL_HEIGHT))
                                                             : ImGui::GetContentRegionAvail().x;
    ImVec2 pos = ImGui::GetCursorScreenPos(), max(pos.x + width, pos.y + app.Px(spec.Compact ? CONTROL_HEIGHT : 60));
    bool pressed = RowItem(id, ImVec2(width, max.y - pos.y), spec.Enabled);
    app.TrackFocus(isDefault);
    bool held = ImGui::IsItemActive(), active = ImGui::IsItemFocused() || held, hovered = ImGui::IsItemHovered();
    ImU32 ink = active ? c.RowTitle : spec.Danger ? c.Danger : spec.Compact ? c.SegmentText : c.Ink;
    ImU32 fill = held && c.Dark ? c.Pressed : active ? c.RowFill : hovered ? WithAlpha(c.RowFill, 0.5f) : 0;
    ImU32 border = active ? c.RowBar : spec.Compact ? c.SegmentLine : c.Line;
    BoxAt(app, pos, max, {Faded(fill, spec.Enabled), Faded(border, spec.Enabled), active ? 2.f : 1.f});
    float y = (pos.y + max.y - text.y) / 2;
    std::string fitted = FitLabel(app, size, spec.Text, width - 2 * padding - trailingRoom, spacing);
    float x = spec.Compact ? pos.x + (width - LabelSize(app, size, fitted, spacing).x - trailingRoom) / 2 : pos.x + padding;
    ImVec2 drawn = LabelAt(app, size, ImVec2(x, y), Faded(ink, spec.Enabled), fitted, spacing);
    if (!spec.Trailing.empty())
        LabelAt(app, size, ImVec2(spec.Compact ? x + drawn.x + app.Px(10) : max.x - padding - trailing.x, y),
            Faded(active ? c.RowDetail : spec.Compact ? c.Ink : c.Dim, spec.Enabled), spec.Trailing, spacing);
    return pressed;
}

bool ResumeButton(App& app, const char* id, const char* text, float width, float height, float size, const char* chip, bool isDefault)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos(), max(pos.x + width, pos.y + app.Px(height));
    bool pressed = RowItem(id, ImVec2(width, max.y - pos.y), true);
    app.TrackFocus(isDefault);
    bool held = ImGui::IsItemActive(), focused = ImGui::IsItemFocused();
    ImU32 fill = !held ? c.ResumeFill : c.Dark ? c.Ink : c.Accent, ink = held ? c.OnAccent : c.ResumeInk;
    float cut = size * 0.3f;
    BoxAt(app, pos, max, {fill, 0, 1, 0, cut, cut});
    HatchAt(app, pos, max, app.Px(cut), held ? WithAlpha(c.OnAccent, 0.2f) : c.ResumeHatch);
    if (focused)
        BoxAt(app, pos, max, {0, ink, 3, 4, cut, cut});
    float right = max.x - app.Px(cut), middle = (pos.y + max.y) / 2;
    if (chip)
    {
        ImVec2 label = LabelSize(app, MONO_13, chip, WIDE_SPACING);
        ImVec2 min(right - label.x - app.Px(22), middle - label.y / 2 - app.Px(6));
        BoxAt(app, min, ImVec2(right, middle + label.y / 2 + app.Px(6)), {ink, 0});
        LabelAt(app, MONO_13, ImVec2(min.x + app.Px(11), middle - label.y / 2), fill, chip, WIDE_SPACING);
        right = min.x - app.Px(12);
    }
    float x = pos.x + app.Px(cut);
    BigLine line = FitBig(app, UpperCase(text), size, right - x, app.Px(height - 20), 5);
    BigAt(app, line, ImVec2(x, middle - line.Size.y / 2), ink);
    return pressed;
}

bool PlayButton(App& app, const char* id, const char* text, float width, float height, float size, bool isDefault, bool enabled)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos(), max(pos.x + width, pos.y + app.Px(height));
    bool pressed = RowItem(id, ImVec2(width, max.y - pos.y), enabled);
    app.TrackFocus(isDefault);
    bool held = ImGui::IsItemActive(), focused = ImGui::IsItemFocused();
    bool isOnAccent = focused || c.Dark;
    ImU32 fill = held ? (c.Dark ? c.Ink : c.Ground) : isOnAccent ? c.Accent : c.Ink;
    ImU32 border = held ? c.Ink : fill;
    ImU32 ink = held ? (c.Dark ? c.OnAccent : c.Ink) : isOnAccent ? c.OnAccent : c.Accent;
    float cut = std::min(size * 0.3f, height);
    BoxAt(app, pos, max, {Faded(fill, enabled), Faded(border, enabled), 2, 0, cut, 0});
    if (focused)
        BoxAt(app, pos, max, {0, ink, 3, 4, cut, 0});
    std::string capitals = UpperCase(text);
    float room = width - 2 * app.Px(24), boxHeight = max.y - pos.y;
    BigLine line = FitBig(app, capitals, size, room, boxHeight - 2 * app.Px(12), 4);
    while (line.Pixels > 1 && line.Size.x > room - PlayEndRoom(app, app.Px(cut), boxHeight, line.Pixels))
        line = FitBig(app, capitals, size, line.Size.x - 1, boxHeight - 2 * app.Px(12), 4);
    BigAt(app, line, ImVec2(pos.x + app.Px(24), pos.y + (boxHeight - line.Size.y) / 2), Faded(ink, enabled));
    return pressed;
}

int TabRow(App& app, ImVec2 pos, float width, const std::vector<TabSpec>& tabs, int selected)
{
    float box = app.Px(CONTROL_HEIGHT), gap = app.Px(6), room = width - 2 * box - gap * (tabs.size() + 1);
    std::vector<float> widths;
    for (const TabSpec& tab : tabs)
        widths.push_back(LabelSize(app, MONO_13, tab.Text).x + app.Px(16) + (tab.Count.empty() ? 0 : LabelSize(app, MONO_13, tab.Count).x + app.Px(8)));
    float equal = room / std::max<size_t>(tabs.size(), 1);
    bool isEqual = std::all_of(widths.begin(), widths.end(), [equal](float w) { return w <= equal; });
    widths = isEqual ? std::vector<float>(tabs.size(), equal) : ShareWidths(widths, room);

    ImGui::PushID("##tabrow");
    int clicked = StepBox(app, "##previous", pos, app.UsingPad() ? "L" : "Q") && selected > 0 ? selected - 1 : -1;
    float x = pos.x + box + gap;
    for (int i = 0; i < (int)tabs.size(); i++)
    {
        ImGui::SetCursorScreenPos(ImVec2(x, pos.y));
        ImGui::PushID(i);
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        if (ImGui::InvisibleButton("##tab", ImVec2(widths[i], box)))
            clicked = i;
        ImGui::PopItemFlag();
        ImGui::PopID();
        SegmentAt(app, ImVec2(x, pos.y), ImVec2(x + widths[i], pos.y + box), tabs[i].Text, tabs[i].Count, i == selected, ImGui::IsItemHovered());
        x += widths[i] + gap;
    }
    if (StepBox(app, "##next", ImVec2(pos.x + width - box, pos.y), app.UsingPad() ? "R" : "W") && selected + 1 < (int)tabs.size())
        clicked = selected + 1;
    ImGui::PopID();
    return clicked;
}

bool TextField(App& app, const char* id, const TextFieldSpec& spec, bool isDefault)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x, small = FontPx(app, app.Mono, MONO_12), gap = app.Px(6), box = app.Px(CONTROL_HEIGHT);
    float label = spec.Label.empty() ? 0 : small + gap, note = spec.Note.empty() ? 0 : small + gap;
    bool pressed = RowItem(id, ImVec2(width, label + box + note), spec.Enabled);
    app.TrackFocus(isDefault);
    bool focused = ImGui::IsItemFocused();
    if (label > 0)
        LabelAt(app, MONO_12, pos, spec.IsError ? c.Danger : c.Dim, FitLabel(app, MONO_12, spec.Label, width, WIDE_SPACING), WIDE_SPACING);
    ImVec2 min(pos.x, pos.y + label), max(pos.x + width, min.y + box);
    ImU32 edge = spec.IsError ? c.Danger : focused ? c.RowBar : c.SegmentLine;
    BoxAt(app, min, max, {0, Faded(edge, spec.Enabled), focused ? 2.f : 1.f});
    bool isEmpty = spec.Value.empty();
    std::string text = Ellipsize(app, app.Mono, MONO_14, isEmpty ? spec.Placeholder : spec.Value, width - app.Px(24));
    TextAt(app, app.Mono, MONO_14, ImVec2(min.x + app.Px(12), (min.y + max.y - FontPx(app, app.Mono, MONO_14)) / 2),
        Faded(isEmpty ? c.Dim : c.Ink, spec.Enabled), text.c_str());
    if (note > 0)
        TextAt(app, app.Mono, MONO_12, ImVec2(pos.x, max.y + gap), spec.IsError ? c.Danger : c.Dim,
            Ellipsize(app, app.Mono, MONO_12, spec.Note, width).c_str());
    return pressed;
}

// ---- page parts

ImVec2 Message(App& app, ImVec2 min, ImVec2 max, const char* word, const char* reason, float actionHeight)
{
    const TerminalColors& c = app.Terminal();
    float width = max.x - min.x, gap = app.Px(16), lineHeight = FontPx(app, app.Mono, MONO_14), middle = (min.x + max.x) / 2;
    std::vector<std::string> lines;
    if (reason && *reason)
        lines = WrapLines(app, app.Mono, MONO_14, reason, std::min(app.Px(480), width), 6);
    float below = (lines.empty() ? 0 : gap + lines.size() * lineHeight) + (actionHeight > 0 ? gap + actionHeight : 0);
    BigLine line = FitBig(app, UpperCase(word), 112, width, std::max(max.y - min.y - below, 1.f));
    float y = std::max(min.y, (min.y + max.y - line.Size.y - below) / 2);
    BigAt(app, line, ImVec2(middle - line.Size.x / 2, y), c.Ink);
    y += line.Size.y + gap;
    for (const std::string& text : lines)
    {
        TextAt(app, app.Mono, MONO_14, ImVec2(middle - TextSize(app, app.Mono, MONO_14, text.c_str()).x / 2, y), c.Dim, text.c_str());
        y += lineHeight;
    }
    return ImVec2(middle, lines.empty() ? y : y + gap);
}

Dialog DrawDialogBox(App& app, const std::string& title, float width, float contentHeight, bool hasButtons)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 win = ImGui::GetMainViewport()->Pos, size = ImGui::GetMainViewport()->Size;
    float frame = LineWidth(app), padding = app.Px(DIALOG_PADDING);
    float w = std::min(size.x - 2 * padding, app.Px(width));
    std::vector<BigLine> titles = WrapBig(app, title, BIG_TITLE, w - 2 * padding, TITLE_LINES);
    float titleLine = BigLineHeight(titles[0]), head = app.Px(14 + 8) + titles.size() * titleLine, foot = hasButtons ? app.Px(DIALOG_BUTTONS_HEIGHT) : app.Px(12);
    float h = std::min(head + contentHeight + foot, size.y - 2 * padding);
    Dialog dialog;
    dialog.Min = Snap(app, ImVec2(win.x + (size.x - w) / 2, win.y + (size.y - h) / 2));
    dialog.Max = Snap(app, ImVec2(dialog.Min.x + w, dialog.Min.y + h));
    BoxAt(app, dialog.Min, dialog.Max, {c.Ground, c.SegmentLine});
    for (size_t i = 0; i < titles.size(); i++)
        BigAt(app, titles[i], ImVec2(dialog.Min.x + padding, dialog.Min.y + app.Px(14) + i * titleLine + BigLineTop(titles[i])), c.Ink);
    // the line around it stays clear of the rows' focus fill
    dialog.Content = ImVec2(dialog.Min.x + frame, dialog.Min.y + head);
    dialog.ContentWidth = dialog.Max.x - dialog.Min.x - 2 * frame;
    dialog.Bottom = std::max(dialog.Max.y - foot, dialog.Content.y);
    return dialog;
}

int DialogButtons(App& app, const Dialog& dialog, std::initializer_list<DialogButton> buttons)
{
    float gap = app.Px(8), total = gap * (buttons.size() - 1);
    std::vector<float> widths;
    for (const DialogButton& button : buttons)
    {
        widths.push_back(std::max(LabelSize(app, MONO_13, button.Text).x + app.Px(28), app.Px(CONTROL_HEIGHT)));
        total += widths.back();
    }
    float x = dialog.Max.x - app.Px(DIALOG_PADDING) - total, y = dialog.Max.y - app.Px(12 + CONTROL_HEIGHT);
    int pressed = -1, i = 0;
    for (const DialogButton& button : buttons)
    {
        BoxButtonSpec spec;
        spec.Text = button.Text;
        spec.Width = widths[i];
        spec.Compact = true;
        spec.Danger = button.Danger;
        spec.Enabled = button.Enabled;
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushID(i);
        if (BoxButton(app, "##button", spec, button.IsDefault))
            pressed = i;
        ImGui::PopID();
        x += widths[i++] + gap;
    }
    return pressed;
}

}
