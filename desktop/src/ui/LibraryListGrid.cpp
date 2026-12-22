// The library's List and Grid views.
#include <algorithm>
#include <cmath>

#include "Icons.h"
#include "LibraryCards.h"
#include "LibraryScreen.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

// a small tag under a grid tile
float MetaChip(App& app, ImDrawList* draw, ImVec2 pos, const std::string& text, float maxWidth, ImU32 bg, ImU32 fg)
{
    std::string fitted = Ellipsize(app, app.Regular, 13, text, maxWidth - app.Px(12));
    ImVec2 s = TextSize(app, app.Regular, 13, fitted.c_str());
    float w = s.x + app.Px(12), h = app.Px(22);
    draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), bg, app.Px(5));
    TextAt(app, app.Regular, 13, ImVec2(pos.x + app.Px(6), pos.y + (h - s.y) / 2), fg, fitted.c_str());
    return w;
}

}

bool LibraryScreen::DrawList(App& app, ImVec2 pos, ImVec2 area)
{
    const Palette& p = app.Colors();
    float width = std::min(area.x, app.Px(1100));
    pos.x += (area.x - width) / 2;
    float rowH = app.Px(76), spacing = app.Px(4);
    BeginGames(app, "##list", pos, width, area.y);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, spacing));
    int def = DefaultIndex(app);
    ImGuiListClipper clipper;
    clipper.Begin((int)Visible.size(), rowH + spacing);
    if (WantFocus)
        clipper.IncludeItemByIndex(def);
    bool any = false;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
        {
            const LibraryEntry& e = *Visible[i];
            ImGui::PushID((int)(e.Id ^ (e.Id >> 32)));
            ImVec2 at = ImGui::GetCursorScreenPos();
            ImVec2 size(ImGui::GetContentRegionAvail().x, rowH);
            ImGui::InvisibleButton("##rom", size, ImGuiButtonFlags_EnableNav);
            app.TrackFocus(i == def);
            TilePress(app, e);
            bool focused = ImGui::IsItemFocused(), hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
            ImGui::PopID();
            if (focused)
            {
                Focused(app, e);
                any = true;
            }
            ImVec2 max(at.x + size.x, at.y + size.y);
            float radius = app.Px(16);
            ImU32 bg = focused ? p.SecondaryContainer : held ? WithAlpha(p.OnSurface, 0.12f) : hovered ? WithAlpha(p.OnSurface, 0.08f) : 0;
            if (bg)
                draw->AddRectFilled(at, max, bg, radius);
            if (focused)
                FocusRing(app, draw, at, max, radius);
            ImU32 on = focused ? p.OnSecondaryContainer : p.OnSurface;
            ImU32 sub = focused ? p.OnSecondaryContainer : p.OnSurfaceVariant;
            float art = rowH - app.Px(16);
            ImVec2 a0(at.x + app.Px(12), at.y + app.Px(8));
            GameArt(app, draw, e, a0, ImVec2(a0.x + art, a0.y + art), app.Px(10), 0.85f);
            float tx = a0.x + art + app.Px(18);
            std::string played = PlayedText(e.LastPlayed);
            float playedW = played.empty() ? 0 : TextSize(app, app.Regular, 15, played.c_str()).x + app.Px(24);
            float tw = max.x - app.Px(20) - playedW - tx;
            std::string title = Ellipsize(app, app.Medium, 19, e.Name(), tw);
            ImVec2 ts = TextSize(app, app.Medium, 19, title.c_str());
            ImVec2 ls = TextSize(app, app.Regular, 15, "Ag");
            float ty = at.y + (rowH - ts.y - ls.y - app.Px(3)) / 2;
            TextAt(app, app.Medium, 19, ImVec2(tx, ty), on, title.c_str());
            float ly = ty + ts.y + app.Px(3);
            if (e.HasMetadata())
            {
                std::string line = e.Developer.empty() ? e.FileName : e.Developer + "  \xc2\xb7  " + e.FileName;
                TextAt(app, app.Regular, 15, ImVec2(tx, ly), sub, Ellipsize(app, app.Regular, 15, line, tw).c_str());
            }
            else
            {
                ImVec2 none = ItalicTextAt(app, app.Regular, 15, ImVec2(tx, ly), sub, "No metadata");
                std::string rest = "  \xc2\xb7  " + e.FileName;
                TextAt(app, app.Regular, 15, ImVec2(tx + none.x + app.Px(2), ly), sub,
                    Ellipsize(app, app.Regular, 15, rest, tw - none.x - app.Px(2)).c_str());
            }
            if (!played.empty())
            {
                ImVec2 ps = TextSize(app, app.Regular, 15, played.c_str());
                TextAt(app, app.Regular, 15, ImVec2(max.x - app.Px(20) - ps.x, at.y + (rowH - ps.y) / 2), sub, played.c_str());
            }
            // a hairline between rows, as the app's list has
            if (!focused && i + 1 < (int)Visible.size())
                draw->AddLine(ImVec2(tx, max.y + spacing / 2), ImVec2(max.x - app.Px(12), max.y + spacing / 2), p.OutlineVariant,
                    std::max(1.f, app.Px(1)));
        }
    }
    ImGui::PopStyleVar();
    EndGames();
    return any;
}

bool LibraryScreen::DrawGrid(App& app, ImVec2 pos, ImVec2 area)
{
    const Palette& p = app.Colors();
    float gap = app.Px(16);
    // tiles of about 176 wide: six columns at 720p, as many as fit on a wider window, at least two
    int columns = std::max(2, (int)((area.x + gap) / (app.Px(176) + gap)));
    float tileW = std::floor((area.x - gap * (columns - 1)) / columns);
    float inset = app.Px(8);
    float artW = tileW - 2 * inset, artH = std::floor(artW * 10 / 9);
    float lineH = TextSize(app, app.Medium, 16, "Ag").y;
    float tileH = inset + artH + app.Px(8) + 2 * lineH + app.Px(6) + app.Px(22) + app.Px(10);
    int rows = ((int)Visible.size() + columns - 1) / columns;
    BeginGames(app, "##grid", pos, area.x, area.y);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    int def = DefaultIndex(app);
    ImGuiListClipper clipper;
    clipper.Begin(rows, tileH + gap);
    if (WantFocus)
        clipper.IncludeItemByIndex(def / columns);
    bool any = false;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    while (clipper.Step())
    {
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++)
        {
            for (int col = 0; col < columns; col++)
            {
                int i = row * columns + col;
                if (i >= (int)Visible.size())
                    break;
                if (col)
                    ImGui::SameLine();
                const LibraryEntry& e = *Visible[i];
                ImGui::PushID((int)(e.Id ^ (e.Id >> 32)));
                ImVec2 at = ImGui::GetCursorScreenPos();
                ImGui::InvisibleButton("##rom", ImVec2(tileW, tileH), ImGuiButtonFlags_EnableNav);
                app.TrackFocus(i == def);
                TilePress(app, e);
                bool focused = ImGui::IsItemFocused(), hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
                ImGui::PopID();
                if (focused)
                {
                    Focused(app, e);
                    any = true;
                }
                ImVec2 max(at.x + tileW, at.y + tileH);
                float radius = app.Px(18);
                ImU32 bg = focused ? p.SecondaryContainer : held ? WithAlpha(p.OnSurface, 0.12f) : hovered ? WithAlpha(p.OnSurface, 0.08f) : 0;
                if (bg)
                    draw->AddRectFilled(at, max, bg, radius);
                if (focused)
                    FocusRing(app, draw, at, max, radius);
                ImVec2 a0(at.x + inset, at.y + inset), a1(a0.x + artW, a0.y + artH);
                if (GameArt(app, draw, e, a0, a1, app.Px(12), 0.62f) && e.Icon)
                {
                    // the banner icon as a badge in the art's corner, as the app's grid tile
                    float b = app.Px(40);
                    ImVec2 b0(a0.x + app.Px(8), a1.y - app.Px(8) - b), b1(b0.x + b, b0.y + b);
                    draw->AddRectFilled(ImVec2(b0.x - app.Px(3), b0.y - app.Px(3)), ImVec2(b1.x + app.Px(3), b1.y + app.Px(3)),
                        WithAlpha(p.SurfaceContainerHighest, 0.92f), app.Px(8));
                    if (GLuint icon = app.IconTexture(e.Id, e.Icon))
                        draw->AddImage(ImTextureRef((ImTextureID)(intptr_t)icon), b0, b1);
                }
                if (e.State == LibraryEntry::kNotRead)
                    IconAt(app, Icon::Cloud, 18, ImVec2(a1.x - app.Px(16), a0.y + app.Px(16)), p.OnSurfaceVariant);
                ImU32 on = focused ? p.OnSecondaryContainer : p.OnSurface;
                ImU32 sub = focused ? p.OnSecondaryContainer : p.OnSurfaceVariant;
                float y = a1.y + app.Px(8);
                for (const std::string& line : WrapLines(app, app.Medium, 16, e.Name(), artW, 2))
                {
                    TextAt(app, app.Medium, 16, ImVec2(a0.x, y), on, line.c_str());
                    y += lineH;
                }
                y = a1.y + app.Px(8) + 2 * lineH + app.Px(6);
                if (e.HasMetadata())
                {
                    ImU32 chipBg = focused ? Blend(p.SecondaryContainer, p.OnSecondaryContainer, 0.12f) : p.SurfaceContainerHigh;
                    float x = a0.x;
                    std::string region = RegionShort(e.GameCode);
                    if (!region.empty())
                        x += MetaChip(app, draw, ImVec2(x, y), region, artW, chipBg, sub) + app.Px(4);
                    if (!e.Developer.empty() && a1.x - x > app.Px(40))
                        MetaChip(app, draw, ImVec2(x, y), e.Developer, a1.x - x, chipBg, sub);
                }
                else
                    ItalicTextAt(app, app.Regular, 14, ImVec2(a0.x, y + app.Px(2)), sub, "No metadata");
            }
        }
    }
    ImGui::PopStyleVar();
    EndGames();
    return any;
}

}
