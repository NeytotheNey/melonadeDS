#include "Widgets.h"

#include <algorithm>
#include <cmath>

#include "imgui_internal.h"
#include "ControlsInternal.h"
#include "Icons.h"
#include "Terminal.h"
#include "Ui.h"

namespace Ui
{

namespace
{

constexpr float kRowHeight = 52;

}

float FontPx(App& app, ImFont* font, float size)
{
    // whole sizes keep the mono font's letters sharp; Roboto is the popups', drawn as before
    return font == app.Mono ? std::max(IM_ROUND(app.Px(size)), 1.f) : app.Px(size);
}

ImVec2 TextSize(App& app, ImFont* font, float size, const char* text, float wrapWidth)
{
    return font->CalcTextSizeA(FontPx(app, font, size), FLT_MAX, wrapWidth, text);
}

ImVec2 TextAt(App& app, ImFont* font, float size, ImVec2 pos, ImU32 color, const char* text, float wrapWidth)
{
    ImGui::GetWindowDrawList()->AddText(font, FontPx(app, font, size), ImVec2(IM_ROUND(pos.x), IM_ROUND(pos.y)), color, text, nullptr, wrapWidth);
    return TextSize(app, font, size, text, wrapWidth);
}

std::string Ellipsize(App& app, ImFont* font, float size, const std::string& text, float width)
{
    if (TextSize(app, font, size, text.c_str()).x <= width)
        return text;
    std::string cut = text;
    while (!cut.empty())
    {
        // drop a whole UTF-8 character: its continuation bytes, then its first one
        while (!cut.empty() && ((unsigned char)cut.back() & 0xC0) == 0x80)
            cut.pop_back();
        if (!cut.empty())
            cut.pop_back();
        if (TextSize(app, font, size, (cut + "\xe2\x80\xa6").c_str()).x <= width)
            break;
    }
    return cut + "\xe2\x80\xa6";
}

void IconAt(App& app, ImWchar icon, float size, ImVec2 center, ImU32 color)
{
    const char* text = IconText(icon);
    ImVec2 extent = TextSize(app, app.Icons, size, text);
    ImGui::GetWindowDrawList()->AddText(app.Icons, app.Px(size), ImVec2(IM_ROUND(center.x - extent.x / 2), IM_ROUND(center.y - extent.y / 2)),
        color, text);
}

ImVec2 ItalicTextAt(App& app, ImFont* font, float size, ImVec2 pos, ImU32 color, const char* text)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    int first = draw->VtxBuffer.Size;
    ImVec2 at(IM_ROUND(pos.x), IM_ROUND(pos.y));
    draw->AddText(font, FontPx(app, font, size), at, color, text);
    // about 12 degrees, around the baseline
    float baseline = at.y + app.Px(size) * 0.8f;
    for (int i = first; i < draw->VtxBuffer.Size; i++)
        draw->VtxBuffer[i].pos.x += (baseline - draw->VtxBuffer[i].pos.y) * 0.21f;
    return TextSize(app, font, size, text);
}

std::vector<std::string> WrapLines(App& app, ImFont* font, float size, const std::string& text, float width, int lines)
{
    std::vector<std::string> out;
    const char* p = text.c_str();
    const char* end = p + text.size();
    while (p < end && (int)out.size() < lines)
    {
        while (p < end && *p == ' ')
            p++;
        if (p >= end)
            break;
        if ((int)out.size() == lines - 1)
        {
            out.push_back(Ellipsize(app, font, size, std::string(p, end), width));
            break;
        }
        const char* cut = font->CalcWordWrapPosition(FontPx(app, font, size), p, end, width);
        if (cut <= p)
            cut = p + 1;
        // (a UTF-8 character whole)
        while (cut < end && ((unsigned char)*cut & 0xC0) == 0x80)
            cut++;
        std::string line(p, cut);
        while (!line.empty() && line.back() == ' ')
            line.pop_back();
        out.push_back(line);
        p = cut;
    }
    return out;
}

void FocusRing(App& app, ImDrawList* draw, ImVec2 min, ImVec2 max, float rounding)
{
    // inside the item, and square whatever [rounding] the screens still pass
    min = Snap(app, min);
    max = Snap(app, max);
    float width = LineWidth(app, 2);
    ImU32 color = app.Terminal().Ink;
    FillAt(draw, min, ImVec2(max.x, min.y + width), color);
    FillAt(draw, ImVec2(min.x, max.y - width), max, color);
    FillAt(draw, ImVec2(min.x, min.y + width), ImVec2(min.x + width, max.y - width), color);
    FillAt(draw, ImVec2(max.x - width, min.y + width), ImVec2(max.x, max.y - width), color);
}

bool MenuRow(App& app, const char* id, ImWchar icon, const char* label, const char* hint, bool isDefault, bool enabled)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 size(ImGui::GetContentRegionAvail().x, app.Px(kRowHeight));
    bool pressed = RowItem(id, size, enabled);
    app.TrackFocus(isDefault);
    bool active = ImGui::IsItemFocused() || ImGui::IsItemActive();
    ImVec2 max(pos.x + size.x, pos.y + size.y);
    RowBackAt(app, pos, max, active);
    ImU32 ink = active ? c.RowTitle : c.Ink, sub = active ? c.RowDetail : c.Dim;
    if (!enabled)
    {
        ink = WithAlpha(ink, 0.4f);
        sub = WithAlpha(sub, 0.65f);
    }
    float left = pos.x + app.Px(19), right = max.x - app.Px(16), cy = pos.y + size.y / 2;
    // the picked one of a list, which has the check and the first focus; an action has at most the check
    if (icon == Icon::Check && isDefault)
    {
        ImVec2 tick = TextSize(app, app.Mono, MONO_16, TICK);
        right -= tick.x;
        TextAt(app, app.Mono, MONO_16, ImVec2(right, cy - tick.y / 2), ink, TICK);
        right -= app.Px(12);
    }
    float room = std::max(right - left, 0.f);
    ImVec2 l = LabelSize(app, MONO_14, label), h = hint ? TextSize(app, app.Mono, MONO_13, hint) : ImVec2(0, 0);
    if (hint && *hint && l.x + app.Px(16) + h.x > room)
    {
        // too long for beside the label: under it
        float small = FontPx(app, app.Mono, MONO_12), top = cy - (l.y + small + app.Px(1)) / 2;
        LabelAt(app, MONO_14, ImVec2(left, top), ink, FitLabel(app, MONO_14, label, room));
        TextAt(app, app.Mono, MONO_12, ImVec2(left, top + l.y + app.Px(1)), sub, Ellipsize(app, app.Mono, MONO_12, hint, room).c_str());
        return pressed;
    }
    LabelAt(app, MONO_14, ImVec2(left, cy - l.y / 2), ink, FitLabel(app, MONO_14, label, room));
    if (hint)
        TextAt(app, app.Mono, MONO_13, ImVec2(right - h.x, cy - h.y / 2), sub, hint);
    return pressed;
}

bool ToggleRow(App& app, const char* id, ImWchar icon, const char* label, const char* detail, bool value, bool isDefault, bool enabled)
{
    SettingRowResult row = SettingRow(app, id, label, detail ? detail : "", 76, 44, ControlPlace::End, isDefault, enabled);
    ToggleBoxAt(app, ImVec2(row.Control.x + row.ControlWidth, row.Control.y + app.Px(22)), value, row.Ink);
    return row.Pressed;
}

int ChoiceRow(App& app, const char* id, ImWchar icon, const char* label, const char* value, bool isDefault, const char* detail,
    bool* confirmed)
{
    return SelectorRowWith(app, id, label, detail, value, {}, isDefault, true, confirmed);
}

int SliderRow(App& app, const char* id, ImWchar icon, const char* label, const std::function<std::string(int step)>& format, int step,
    int stepCount, bool isDefault)
{
    constexpr float kBarTop = 27, kBarHeight = 12;
    SettingRowResult row = SettingRow(app, id, label, "", SELECTOR_WIDTH, 44, ControlPlace::EndOrBelow, isDefault);
    float barX = row.Control.x, barY = row.Control.y + app.Px(kBarTop), reach = app.Px(8);

    // a drag starts with a press on the bar (with some room around it), and the step is taken when the mouse lets go
    ImGuiID itemId = ImGui::GetItemID();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    ImVec2 mouse = ImGui::GetIO().MousePos;
    if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        bool isOnBar = mouse.x >= barX - reach && mouse.x <= barX + row.ControlWidth + reach
            && std::abs(mouse.y - barY - app.Px(kBarHeight / 2)) <= app.Px(16);
        storage->SetBool(itemId, isOnBar);
        if (isOnBar)
            app.Drag.Cancel();
    }
    int shown = std::clamp(step, 0, std::max(stepCount, 0));
    int result = -1;
    if (storage->GetBool(itemId, false))
    {
        shown = SliderStepAt(mouse.x - barX, row.ControlWidth, reach, stepCount);
        if (!ImGui::IsItemActive())
        {
            storage->SetBool(itemId, false);
            result = shown;
        }
    }
    else if (row.Focused && !app.Busy)
    {
        if (PressedLeft() && shown > 0)
            result = shown - 1;
        else if (PressedRight() && shown < stepCount)
            result = shown + 1;
    }

    std::string value = format(shown);
    ImVec2 size = TextSize(app, app.Mono, MONO_13, value.c_str());
    TextAt(app, app.Mono, MONO_13, ImVec2(barX + row.ControlWidth - size.x, barY - app.Px(5) - size.y), row.Ink.Value, value.c_str());
    CellBarAt(app, ImVec2(barX, barY), row.ControlWidth, shown, stepCount, row.Ink.Selected, row.Ink.CellOff, kBarHeight);
    return result;
}

bool DetailRow(App& app, const char* id, ImWchar icon, const char* label, const char* detail, bool isDefault, bool enabled)
{
    ImVec2 arrow = TextSize(app, app.Mono, MONO_16, ARROW_NEXT);
    SettingRowResult row = SettingRow(app, id, label, detail ? detail : "", arrow.x / app.GetScale(), arrow.y / app.GetScale(), ControlPlace::End,
        isDefault, enabled);
    TextAt(app, app.Mono, MONO_16, row.Control, row.Ink.Detail, ARROW_NEXT);
    return row.Pressed;
}

namespace
{

// one tab of a TabStrip at x,y, [w] wide; true when it's clicked
bool StripTab(App& app, int i, const char* label, float x, float y, float w, float textSize, bool on)
{
    const TerminalColors& c = app.Terminal();
    float h = app.Px(40);
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::PushID(i);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    bool pressed = ImGui::InvisibleButton("##tab", ImVec2(w, h));
    ImGui::PopItemFlag();
    ImGui::PopID();
    BoxAt(app, ImVec2(x, y), ImVec2(x + w, y + h), {on ? c.Selected : ImGui::IsItemHovered() ? c.Pressed : 0, on ? c.Selected : c.SegmentLine});
    ImVec2 s = LabelSize(app, textSize, label);
    LabelAt(app, textSize, ImVec2(x + (w - s.x) / 2, y + (h - s.y) / 2), on ? c.OnSelected : c.SegmentText, label);
    return pressed;
}

}

int TabStrip(App& app, ImVec2 pos, float width, const char* const* labels, int count, int selected)
{
    const TerminalColors& c = app.Terminal();
    float x = pos.x, y = pos.y;
    int clicked = -1;
    float capW = app.Px(40);
    auto cap = [&](const char* text)
    {
        ImVec2 s = LabelSize(app, MONO_13, text);
        BoxAt(app, ImVec2(x, y), ImVec2(x + capW, y + capW), {0, c.SegmentLine});
        LabelAt(app, MONO_13, ImVec2(x + (capW - s.x) / 2, y + (capW - s.y) / 2), c.Ink, text);
        x += capW + app.Px(6);
    };
    // the tabs' padding shrinks, then their text, when they don't fit the width (a narrow window)
    float room = width - app.Px(16) - 2 * (capW + app.Px(6));
    float textSize = MONO_13, pad = 36, total = 0;
    for (;;)
    {
        total = 0;
        for (int i = 0; i < count; i++)
            total += LabelSize(app, textSize, labels[i]).x + app.Px(pad) + app.Px(6);
        if (total <= room || textSize <= MONO_12)
            break;
        if (pad > 16)
            pad -= 4;
        else
            textSize = MONO_12;
    }
    const char* left = app.UsingPad() ? "L" : "Q";
    const char* right = app.UsingPad() ? "R" : "W";
    cap(left);
    if (total <= room)
    {
        for (int i = 0; i < count; i++)
        {
            float w = LabelSize(app, textSize, labels[i]).x + app.Px(pad);
            if (StripTab(app, i, labels[i], x, y, w, textSize, i == selected))
                clicked = i;
            x += w + app.Px(6);
        }
        cap(right);
        return clicked;
    }

    // Still too wide: the tabs scroll between the caps, the right cap at the end of the width, a chevron's gutter on either side
    float h = app.Px(40), gutter = app.Px(14);
    float rightCap = pos.x + width - app.Px(16) - capW;
    float view0 = x + gutter, view1 = std::max(view0 + 1, rightCap - app.Px(10) - gutter);
    float viewW = view1 - view0;
    float content = 0, selLeft = 0, selRight = 0;
    for (int i = 0; i < count; i++)
    {
        float w = LabelSize(app, textSize, labels[i]).x + app.Px(pad);
        if (i == selected)
        {
            selLeft = content;
            selRight = content + w;
        }
        content += w + (i + 1 < count ? app.Px(6) : 0);
    }
    // the strip's scroll and the tab it last brought into view, kept in the window's state
    ImGuiStorage* state = ImGui::GetStateStorage();
    float* scroll = state->GetFloatRef(ImGui::GetID("##tabscroll"), 0.f);
    int* shown = state->GetIntRef(ImGui::GetID("##tabshown"), -1);
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(ImVec2(view0 - gutter, y), ImVec2(view1 + gutter, y + h)))
        *scroll -= (io.MouseWheelH != 0 ? io.MouseWheelH : io.MouseWheel) * app.Px(60);
    // the selected tab into view when it changes, only as far as it takes
    if (*shown != selected)
    {
        *shown = selected;
        if (selLeft < *scroll)
            *scroll = selLeft;
        else if (selRight > *scroll + viewW)
            *scroll = selRight - viewW;
    }
    *scroll = std::clamp(*scroll, 0.f, std::max(0.f, content - viewW));
    *scroll = app.Drag.Strip(ImGui::GetID("##tabscroll"), ImVec2(view0, y), ImVec2(view1, y + h), *scroll, content - viewW);

    ImGui::PushClipRect(ImVec2(view0, y), ImVec2(view1, y + h), true);
    float tx = view0 - *scroll;
    for (int i = 0; i < count; i++)
    {
        float w = LabelSize(app, textSize, labels[i]).x + app.Px(pad);
        if (StripTab(app, i, labels[i], tx, y, w, textSize, i == selected))
            clicked = i;
        tx += w + app.Px(6);
    }
    ImGui::PopClipRect();
    // a chevron on each side with tabs out of view
    auto chevron = [&](const char* text, float x0)
    {
        ImVec2 s = TextSize(app, app.Mono, MONO_16, text);
        TextAt(app, app.Mono, MONO_16, ImVec2(x0 + (gutter - s.x) / 2, y + (h - s.y) / 2), c.Dim, text);
    };
    if (*scroll > 0.5f)
        chevron("\xe2\x80\xb9", view0 - gutter);
    if (*scroll < content - viewW - 0.5f)
        chevron("\xe2\x80\xba", view1);
    x = rightCap;
    cap(right);
    return clicked;
}

bool BigButton(App& app, const char* id, ImWchar icon, const char* label, const char* detail, bool filled, float width, bool isDefault)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool hasDetail = detail && *detail;
    ImVec2 size(width > 0 ? width : ImGui::GetContentRegionAvail().x, app.Px(hasDetail ? 84 : 68));
    bool pressed = RowItem(id, size, true);
    app.TrackFocus(isDefault);
    bool active = ImGui::IsItemFocused() || ImGui::IsItemActive();
    ImVec2 max(pos.x + size.x, pos.y + size.y);
    ImU32 fill = filled ? c.Selected : active ? c.RowFill : ImGui::IsItemHovered() ? WithAlpha(c.RowFill, 0.5f) : 0;
    ImU32 ink = filled ? c.OnSelected : active ? c.RowTitle : c.Ink;
    BoxAt(app, pos, max, {fill, filled ? c.Selected : active ? c.RowBar : c.Line, active && !filled ? 2.f : 1.f});
    if (active && filled)
        BoxAt(app, pos, max, {0, ink, 2, 4});
    float textX = pos.x + app.Px(18), textW = size.x - app.Px(36), cy = pos.y + size.y / 2;
    float labelH = FontPx(app, app.Mono, MONO_14), detailH = hasDetail ? app.Px(4) + FontPx(app, app.Mono, MONO_13) : 0;
    float top = cy - (labelH + detailH) / 2;
    LabelAt(app, MONO_14, ImVec2(textX, top), ink, FitLabel(app, MONO_14, label, textW, WIDE_SPACING), WIDE_SPACING);
    if (hasDetail)
        TextAt(app, app.Mono, MONO_13, ImVec2(textX, top + labelH + app.Px(4)), filled ? ink : active ? c.RowDetail : c.Dim,
            Ellipsize(app, app.Mono, MONO_13, detail, textW).c_str());
    return pressed;
}

void SectionLabel(App& app, const char* text)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float padding = app.Px(16), right = pos.x + ImGui::GetContentRegionAvail().x - padding;
    ImVec2 size = LabelAt(app, MONO_12, ImVec2(pos.x + padding, pos.y + app.Px(14)), c.Dim, text, WIDE_SPACING);
    DashedLineAt(app, pos.x + padding + size.x + app.Px(10), right, pos.y + app.Px(14) + size.y / 2, c.Line);
    ImGui::Dummy(ImVec2(1, size.y + app.Px(18)));
}

bool ScreenHeader(App& app, const char* title, bool backArrow, const char* subtitle)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float margin = app.Px(SCREEN_MARGIN), left = pos.x + margin, right = pos.x + ImGui::GetWindowSize().x - margin;
    float middle = pos.y + app.Px(16 + 60 / 2.f), gap = app.Px(16);
    bool back = false;
    if (backArrow)
    {
        // for the mouse only, since a controller has B
        ImVec2 text = LabelSize(app, MONO_13, "Back"), arrow = TextSize(app, app.Mono, MONO_13, ARROW_BACK);
        float width = arrow.x + app.Px(8) + text.x + app.Px(26);
        ImVec2 min(right - width, middle - app.Px(22)), max(right, middle + app.Px(22));
        ImGui::SetCursorScreenPos(min);
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        back = ImGui::InvisibleButton("##back", ImVec2(max.x - min.x, max.y - min.y));
        ImGui::PopItemFlag();
        bool hovered = ImGui::IsItemHovered();
        ImU32 ink = hovered ? c.Ink : c.Dim;
        BoxAt(app, min, max, {hovered ? c.Pressed : 0, c.Line});
        TextAt(app, app.Mono, MONO_13, ImVec2(min.x + app.Px(13), middle - arrow.y / 2), ink, ARROW_BACK);
        LabelAt(app, MONO_13, ImVec2(min.x + app.Px(13 + 8) + arrow.x, middle - text.y / 2), ink, "Back");
        right = min.x - gap;
    }
    float subtitleWidth = subtitle && *subtitle ? std::min(TextSize(app, app.Mono, MONO_13, subtitle).x, (right - left) * 0.4f) + gap : 0;
    BigLine line = FitBig(app, title, BIG_SCREEN, std::max(right - left - subtitleWidth, 1.f), app.Px(60), 3);
    // the capitals in the middle, which small letters reach under
    BigAt(app, line, ImVec2(left, middle - (BIG_CAPITAL_PIXELS + 2) * line.Pixel / 2), c.Ink);
    left += line.Size.x + gap;
    if (subtitleWidth > 0)
    {
        std::string text = Ellipsize(app, app.Mono, MONO_13, subtitle, subtitleWidth - gap);
        ImVec2 size = TextSize(app, app.Mono, MONO_13, text.c_str());
        TextAt(app, app.Mono, MONO_13, ImVec2(left, middle - size.y / 2), c.Dim, text.c_str());
        left += size.x + gap;
    }
    float y = Snap(app, middle);
    FillAt(ImGui::GetWindowDrawList(), ImVec2(Snap(app, left), y), ImVec2(Snap(app, right), y + LineWidth(app)), c.Line);
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(ImVec2(1, app.Px(HEADER_HEIGHT)));
    return back;
}

float FooterHeight(App& app)
{
    return app.Px(44);
}

void FooterHints(App& app, std::initializer_list<Hint> hints, ImU32 background, float left)
{
    const TerminalColors& c = app.Terminal();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 max(window->Pos.x + window->Size.x, window->Pos.y + window->Size.y);
    ImVec2 min(window->Pos.x + left, max.y - FooterHeight(app));
    draw->AddRectFilled(min, max, background);
    float margin = app.Px(SCREEN_MARGIN), y = Snap(app, min.y);
    FillAt(draw, ImVec2(Snap(app, min.x + margin), y), ImVec2(Snap(app, max.x - margin), y + LineWidth(app)), c.Line);
    float x = max.x - margin, top = min.y + app.Px(11);
    // right to left; one that isn't shown keeps its place, so the others never move
    std::vector<Hint> list(hints);
    for (auto it = list.rbegin(); it != list.rend(); ++it)
    {
        std::string button = it->Button, action = it->Action;
        size_t sep = button.find('|');
        if (sep != std::string::npos)
            button = app.UsingPad() ? button.substr(0, sep) : button.substr(sep + 1);
        std::transform(action.begin(), action.end(), action.begin(), [](char ch) { return ch >= 'A' && ch <= 'Z' ? (char)(ch + 32) : ch; });
        x -= TextSize(app, app.Mono, MONO_12, action.c_str()).x;
        if (it->IsShown)
            TextAt(app, app.Mono, MONO_12, ImVec2(x, top), c.Dim, action.c_str());
        x -= app.Px(7) + TextSize(app, app.Mono, MONO_12, button.c_str()).x;
        if (it->IsShown)
            TextAt(app, app.Mono, MONO_12, ImVec2(x, top), c.Ink, button.c_str());
        x -= app.Px(18);
    }
}

}
