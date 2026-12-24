#include "Ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "imgui_internal.h"
#include "Terminal.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

size_t Utf8Length(const std::string& text)
{
    size_t count = 0;
    for (unsigned char c : text)
        count += (c & 0xC0) != 0x80;
    return count;
}

// the on-screen keyboard's keys, a row of ten each, and the shifted ones
const char* const kKeyRows[4] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm,.'"};
const char* const kShiftRows[4] = {"!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL_", "ZXCVBNM;:\""};

// the end of [text], where it's typed, that fits [width]
std::string FitEnd(App& app, const std::string& text, float width)
{
    constexpr size_t MAX_SHOWN = 256; // bytes, as measuring a long cheat code over and over takes too long
    std::string cut = text.size() > MAX_SHOWN ? text.substr(text.size() - MAX_SHOWN) : text;
    while (!cut.empty() && ((unsigned char)cut[0] & 0xC0) == 0x80)
        cut.erase(0, 1);
    while (!cut.empty() && TextSize(app, app.Mono, MONO_16, cut.c_str()).x > width)
    {
        cut.erase(0, 1);
        while (!cut.empty() && ((unsigned char)cut[0] & 0xC0) == 0x80)
            cut.erase(0, 1);
    }
    return cut;
}

// a key's box; [isOn] is a filled one (Shift held, Done)
void KeyAt(App& app, ImVec2 min, ImVec2 max, const char* label, bool isLetter, bool isOn)
{
    const TerminalColors& c = app.Terminal();
    bool isHeld = ImGui::IsItemActive(), isFocused = ImGui::IsItemFocused();
    ImU32 fill = isOn ? c.Selected : isFocused ? c.RowFill : isHeld || ImGui::IsItemHovered() ? c.Pressed : 0;
    ImU32 ink = isOn ? c.OnSelected : isFocused ? c.RowTitle : c.Ink;
    BoxAt(app, min, max, {isHeld && !isOn && c.Dark ? c.Pressed : fill, isOn ? c.Selected : c.SegmentLine});
    if (isFocused)
        BoxAt(app, min, max, {0, isOn ? c.OnSelected : c.RowBar, 2, isOn ? 4.f : 0.f});
    ImVec2 middle((min.x + max.x) / 2, (min.y + max.y) / 2);
    ImVec2 size = isLetter ? TextSize(app, app.Mono, MONO_16, label) : LabelSize(app, MONO_13, label);
    ImVec2 pos(middle.x - size.x / 2, middle.y - size.y / 2);
    if (isLetter)
        TextAt(app, app.Mono, MONO_16, pos, ink, label);
    else
        LabelAt(app, MONO_13, pos, ink, label);
}

}

void App::OpenKeyboard(std::string* target, const std::string& title, size_t maxLength, bool masked)
{
    KeyboardTarget = target;
    KeyboardMasked = masked;
    KeyboardTitle = title;
    KeyboardMax = maxLength;
    KeyboardShift = false;
    KeyboardFocus = true;
    printf("ui: keyboard\n");
    fflush(stdout);
}

void App::KeyboardType(const char* utf8)
{
    if (!KeyboardTarget)
        return;
    for (const char* p = utf8; *p;)
    {
        // one UTF-8 character at a time, up to the length
        int len = ((unsigned char)*p < 0x80) ? 1 : (((unsigned char)*p >> 5) == 6) ? 2 : (((unsigned char)*p >> 4) == 14) ? 3 : 4;
        std::string c(p, strnlen(p, len));
        p += c.size();
        if ((unsigned char)c[0] < 0x20)
            continue;
        if (Utf8Length(*KeyboardTarget) >= KeyboardMax)
            break;
        *KeyboardTarget += c;
    }
}

void App::KeyboardBackspace()
{
    if (!KeyboardTarget || KeyboardTarget->empty())
        return;
    std::string& text = *KeyboardTarget;
    // a whole UTF-8 character: its continuation bytes, then its first one
    while (!text.empty() && ((unsigned char)text.back() & 0xC0) == 0x80)
        text.pop_back();
    if (!text.empty())
        text.pop_back();
}

void App::DrawKeyboard()
{
    const TerminalColors& c = Terminal_;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImVec2 vmin = viewport->Pos, vsize = viewport->Size;
    ImGui::SetNextWindowPos(vmin);
    ImGui::SetNextWindowSize(vsize);
    if (KeyboardFocus)
        ImGui::SetNextWindowFocus();
    ImGui::Begin("##keyboard", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(vmin, ImVec2(vmin.x + vsize.x, vmin.y + vsize.y), WithAlpha(c.Ground, 0.6f));

    // a box along the bottom; in a narrow window the gaps shrink before the keys do
    float sheetW = std::min(vsize.x, Px(880));
    bool isNarrow = sheetW < Px(600);
    float pad = Px(isNarrow ? 10 : 20), gap = Snap(*this, Px(isNarrow ? 4 : 6));
    float keyW = std::floor((sheetW - 2 * pad - gap * 9) / 10), keyH = Snap(*this, std::clamp(keyW, Px(48), Px(60)));
    BigLine title = FitBig(*this, KeyboardTitle, BIG_TITLE, sheetW - 2 * pad);
    float titleH = BigLineHeight(title), fieldH = Px(52);
    float sheetH = Px(12) + titleH + Px(8) + fieldH + Px(16) + 5 * keyH + 4 * gap + Px(16) + FooterHeight(*this);
    ImVec2 s0 = Snap(*this, ImVec2(vmin.x + (vsize.x - sheetW) / 2, vmin.y + vsize.y - sheetH)), s1(s0.x + sheetW, vmin.y + vsize.y);
    BoxAt(*this, s0, s1, {c.Ground, c.SegmentLine});

    float x0 = s0.x + Snap(*this, (sheetW - 10 * keyW - 9 * gap) / 2), y = s0.y + Px(12);
    BigAt(*this, title, ImVec2(x0, y + BigLineTop(title)), c.Ink);
    y += titleH + Px(8);
    // the text so far, with a caret
    float fieldW = 10 * keyW + 9 * gap;
    ImVec2 f0(x0, y), f1(x0 + fieldW, y + fieldH);
    BoxAt(*this, f0, f1, {0, c.RowBar, 2});
    std::string shown = KeyboardTarget ? *KeyboardTarget : "";
    if (KeyboardMasked)
    {
        // a dot for each character (keys are ASCII)
        std::string dots;
        for (size_t i = 0; i < shown.size(); i++)
            dots += "\xe2\x80\xa2";
        shown = dots;
    }
    shown = FitEnd(*this, shown, fieldW - Px(32));
    float line = FontPx(*this, Mono, MONO_16), tx = f0.x + Px(14), ty = f0.y + (fieldH - line) / 2;
    float end = tx + (shown.empty() ? 0 : TextAt(*this, Mono, MONO_16, ImVec2(tx, ty), c.Ink, shown.c_str()).x);
    if (std::fmod(ImGui::GetTime(), 1.0) < 0.6 || Hidden)
        FillAt(draw, Snap(*this, ImVec2(end + Px(1), ty)), Snap(*this, ImVec2(end + Px(3), ty + line)), c.Selected);
    y = Snap(*this, y + fieldH + Px(16));

    bool focusSet = !KeyboardFocus;
    auto key = [&](const char* id, const char* label, float width, bool isLetter, bool isOn, bool isDefault) -> bool
    {
        ImVec2 pos = ImGui::GetCursorScreenPos();
        bool pressed = ImGui::InvisibleButton(id, ImVec2(width, keyH), ImGuiButtonFlags_EnableNav);
        if (!focusSet && isDefault)
        {
            ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
            ImGui::SetItemDefaultFocus();
            GImGui->NavCursorVisible = true;
            focusSet = true;
        }
        KeyAt(*this, pos, ImVec2(pos.x + width, pos.y + keyH), label, isLetter, isOn);
        return pressed;
    };

    for (int row = 0; row < 4; row++)
    {
        ImGui::SetCursorScreenPos(ImVec2(x0, y + row * (keyH + gap)));
        const char* keys = KeyboardShift ? kShiftRows[row] : kKeyRows[row];
        for (int i = 0; i < 10; i++)
        {
            if (i)
                ImGui::SameLine(0, gap);
            char label[2] = {keys[i], 0};
            char id[16];
            snprintf(id, sizeof(id), "##k%d_%d", row, i);
            if (key(id, label, keyW, true, false, row == 1 && i == 0))
            {
                KeyboardType(label);
                // one shifted key, as on a phone
                if (KeyboardShift && row > 0)
                    KeyboardShift = false;
            }
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(x0, y + 4 * (keyH + gap)));
    float unit = keyW + gap;
    if (key("##shift", "Shift", 2 * unit - gap, false, KeyboardShift, false))
        KeyboardShift = !KeyboardShift;
    ImGui::SameLine(0, gap);
    if (key("##space", "Space", 4 * unit - gap, false, false, false))
        KeyboardType(" ");
    ImGui::SameLine(0, gap);
    if (key("##backspace", "Delete", 2 * unit - gap, false, false, false))
        KeyboardBackspace();
    ImGui::SameLine(0, gap);
    bool done = key("##done", "Done", 2 * unit - gap, false, true, false);
    KeyboardFocus = false;

    FooterHints(*this, {{"A|Enter", "Type"}, {"B|Esc", "Done"}}, c.Ground);
    ImGui::End();
    if (done)
        KeyboardTarget = nullptr;
}

}
