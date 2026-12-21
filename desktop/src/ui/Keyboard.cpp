#include "Ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "imgui_internal.h"
#include "Icons.h"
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
    const Palette& p = *Colors_;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImVec2 vmin = viewport->Pos, vsize = viewport->Size;
    // dims what's behind, then a sheet along the bottom
    ImGui::GetBackgroundDrawList(); // (the screen behind is already drawn)
    ImGui::SetNextWindowPos(vmin);
    ImGui::SetNextWindowSize(vsize);
    if (KeyboardFocus)
        ImGui::SetNextWindowFocus();
    ImGui::Begin("##keyboard", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(vmin, ImVec2(vmin.x + vsize.x, vmin.y + vsize.y), WithAlpha(p.Scrim, 0.45f));

    float gap = Px(8);
    float sheetW = std::min(vsize.x, Px(880));
    float keyW = std::floor((sheetW - Px(48) - gap * 9) / 10), keyH = std::min(keyW, Px(60));
    float sheetH = Px(24) + Px(28) + Px(16) + Px(56) + Px(20) + 5 * keyH + 4 * gap + Px(24) + FooterHeight(*this);
    ImVec2 s0(vmin.x + (vsize.x - sheetW) / 2, vmin.y + vsize.y - sheetH), s1(s0.x + sheetW, vmin.y + vsize.y);
    draw->AddRectFilled(s0, s1, p.SurfaceContainer, Px(28), ImDrawFlags_RoundTop);

    float x0 = s0.x + Px(24);
    float y = s0.y + Px(24);
    TextAt(*this, Medium, 20, ImVec2(x0, y), p.OnSurface, KeyboardTitle.c_str());
    y += Px(28) + Px(16);
    // the text so far, with a caret
    float fieldW = sheetW - Px(48);
    ImVec2 f0(x0, y), f1(x0 + fieldW, y + Px(56));
    draw->AddRectFilled(f0, f1, p.SurfaceContainerHighest, Px(12));
    draw->AddRect(f0, f1, p.Primary, Px(12), std::max(1.f, Px(2)));
    std::string shown = KeyboardTarget ? *KeyboardTarget : "";
    if (KeyboardMasked)
    {
        // a dot for each character (keys are ASCII)
        std::string dots;
        for (size_t i = 0; i < shown.size(); i++)
            dots += "\xe2\x80\xa2";
        shown = dots;
    }
    ImVec2 ts = TextSize(*this, Regular, 22, shown.empty() ? "Ag" : shown.c_str());
    float tx = f0.x + Px(16), ty = f0.y + (Px(56) - ts.y) / 2;
    ImVec2 drawn = TextAt(*this, Regular, 22, ImVec2(tx, ty), p.OnSurface, shown.c_str());
    if (std::fmod(ImGui::GetTime(), 1.0) < 0.6 || Hidden)
        draw->AddRectFilled(ImVec2(tx + (shown.empty() ? 0 : drawn.x) + Px(1), ty), ImVec2(tx + (shown.empty() ? 0 : drawn.x) + Px(3), ty + ts.y), p.Primary);
    y += Px(56) + Px(20);

    bool focusSet = !KeyboardFocus;
    auto key = [&](const char* id, const char* label, ImWchar icon, float width, bool accent, bool isDefault) -> bool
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
        bool focused = ImGui::IsItemFocused(), hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        ImU32 base = accent ? p.PrimaryContainer : p.SurfaceContainerHighest;
        ImU32 on = accent ? p.OnPrimaryContainer : p.OnSurface;
        if (focused)
        {
            base = p.SecondaryContainer;
            on = p.OnSecondaryContainer;
        }
        ImU32 bg = held ? Blend(base, on, 0.12f) : hovered ? Blend(base, on, 0.08f) : base;
        ImVec2 max(pos.x + width, pos.y + keyH);
        draw->AddRectFilled(pos, max, bg, Px(12));
        if (focused)
            FocusRing(*this, draw, pos, max, Px(12));
        ImVec2 c(pos.x + width / 2, pos.y + keyH / 2);
        if (icon)
            IconAt(*this, icon, 26, label ? ImVec2(pos.x + Px(28), c.y) : c, on);
        if (label)
        {
            ImVec2 ls = TextSize(*this, Medium, 22, label);
            float lx = icon ? pos.x + Px(48) : c.x - ls.x / 2;
            TextAt(*this, Medium, 22, ImVec2(lx, c.y - ls.y / 2), on, label);
        }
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
            if (key(id, label, 0, keyW, false, row == 1 && i == 0))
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
    if (key("##shift", "Shift", Icon::Capslock, 2 * unit - gap, KeyboardShift, false))
        KeyboardShift = !KeyboardShift;
    ImGui::SameLine(0, gap);
    if (key("##space", "Space", Icon::SpaceBar, 4 * unit - gap, false, false))
        KeyboardType(" ");
    ImGui::SameLine(0, gap);
    if (key("##backspace", nullptr, Icon::Backspace, 2 * unit - gap, false, false))
        KeyboardBackspace();
    ImGui::SameLine(0, gap);
    bool done = key("##done", "Done", Icon::Check, 2 * unit - gap, true, false);
    KeyboardFocus = false;

    FooterHints(*this, {{"A|Enter", "Type"}, {"B|Esc", "Done"}}, p.SurfaceContainerLow);
    ImGui::End();
    if (done)
        KeyboardTarget = nullptr;
}

}
