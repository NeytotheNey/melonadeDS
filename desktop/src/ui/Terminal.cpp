// The Terminal look's text, shapes and motion; the controls are in TerminalControls.cpp.
#include "Terminal.h"

#include <algorithm>
#include <cmath>

#include "imgui_internal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

// Jersey 10's ImGui size (its ascent and descent) and its box's baseline, in font pixels
constexpr int BIG_FONT_PIXELS = 20;
constexpr int BIG_BASELINE = 1 + BIG_CAPITAL_PIXELS;

// calls [use] with each character of [text]
template <typename Use> void ForEachChar(const std::string& text, Use use)
{
    const char* at = text.c_str();
    const char* end = at + text.size();
    while (at < end)
    {
        unsigned int c = 0;
        at += std::max(ImTextCharFromUtf8(&c, at, end), 1);
        use((ImWchar)c);
    }
}

// the width of [text] in the baked size's own unit
float RunWidth(ImFontBaked* baked, const std::string& text, float spacing)
{
    float width = 0;
    int count = 0;
    ForEachChar(text, [&](ImWchar c)
    {
        width += baked->GetCharAdvance(c);
        count++;
    });
    return width + spacing * std::max(count - 1, 0);
}

// Glyph by glyph, as ImGui has no letter spacing and rounds sizes to whole points; [scale] is the points per unit of the baked size
void DrawRun(ImDrawList* draw, ImFontBaked* baked, const std::string& text, float spacing, ImVec2 origin, float scale, ImU32 color)
{
    // every glyph is loaded first, since loading one can move the atlas under the ones drawn
    int count = 0;
    ForEachChar(text, [&](ImWchar c)
    {
        baked->FindGlyph(c);
        count++;
    });
    if (count == 0 || (color & IM_COL32_A_MASK) == 0)
        return;
    float x = 0;
    ForEachChar(text, [&](ImWchar c)
    {
        const ImFontGlyph* glyph = baked->FindGlyph(c);
        if (glyph->Visible)
        {
            draw->PrimReserve(6, 4);
            draw->PrimRectUV(ImVec2(origin.x + (x + glyph->X0) * scale, origin.y + glyph->Y0 * scale),
                ImVec2(origin.x + (x + glyph->X1) * scale, origin.y + glyph->Y1 * scale), ImVec2(glyph->U0, glyph->V0),
                ImVec2(glyph->U1, glyph->V1), color);
        }
        x += glyph->AdvanceX + spacing;
    });
}

// a font size in points with [em] of letter spacing, in whole device pixels
float LabelSpacing(App& app, float size, float em)
{
    return Snap(app, app.Px(size / 1.32f) * em);
}

ImFontBaked* BigFont(App& app, int pixels)
{
    // one unit is one device pixel, whatever the window's points are
    return app.Jersey->GetFontBaked((float)(BIG_FONT_PIXELS * pixels), 1.f);
}

BigLine MeasureBig(App& app, const std::string& text, int pixels, float spacing)
{
    BigLine line;
    line.Text = text;
    line.Pixels = pixels;
    line.Pixel = pixels / app.PixelsPerPoint();
    line.Spacing = spacing / app.PixelsPerPoint();
    line.Size = ImVec2(RunWidth(BigFont(app, pixels), text, spacing) / app.PixelsPerPoint(), BigBoxPixels(text) * line.Pixel);
    return line;
}

}

// ---- text

ImVec2 LabelSize(App& app, float size, const std::string& text, float spacing)
{
    float px = FontPx(app, app.Mono, size);
    return ImVec2(RunWidth(app.Mono->GetFontBaked(px), UpperCase(text), LabelSpacing(app, size, spacing)), px);
}

ImVec2 LabelAt(App& app, float size, ImVec2 pos, ImU32 color, const std::string& text, float spacing)
{
    float px = FontPx(app, app.Mono, size), gap = LabelSpacing(app, size, spacing);
    std::string capitals = UpperCase(text);
    ImFontBaked* baked = app.Mono->GetFontBaked(px);
    DrawRun(ImGui::GetWindowDrawList(), baked, capitals, gap, Snap(app, pos), 1, color);
    return ImVec2(RunWidth(baked, capitals, gap), px);
}

std::string FitLabel(App& app, float size, const std::string& text, float width, float spacing)
{
    std::string cut = UpperCase(text);
    if (LabelSize(app, size, cut, spacing).x <= width)
        return cut;
    while (!cut.empty())
    {
        while (!cut.empty() && ((unsigned char)cut.back() & 0xC0) == 0x80)
            cut.pop_back();
        if (!cut.empty())
            cut.pop_back();
        if (LabelSize(app, size, cut + "\xe2\x80\xa6", spacing).x <= width)
            break;
    }
    return cut + "\xe2\x80\xa6";
}

LabelFit FitWholeLabel(App& app, float size, const std::string& text, float width, float spacing)
{
    if (LabelSize(app, size, text, spacing).x <= width)
        return {size, spacing};
    // each size is measured, as the letters are whole pixels wide
    float scale = app.GetScale();
    int pixels = FitTextPixels((int)FontPx(app, app.Mono, size), width, [&](int px) { return LabelSize(app, px / scale, text, 0).x; });
    return {pixels / scale, 0};
}

BigLine FitBig(App& app, const std::string& text, float size, float width, float height, float spacing)
{
    float perPoint = app.PixelsPerPoint();
    int wanted = BigPixelsFor(app.Px(size) * perPoint);
    float wantedSpacing = app.Px(spacing) * perPoint;
    auto spacingAt = [&](int pixels) { return std::round(wantedSpacing * pixels / wanted); };
    int most = std::max(1, (int)std::min(height * perPoint / BigBoxPixels(text), (float)wanted));
    int pixels = FitBigPixels(most, width * perPoint, [&](int n) { return RunWidth(BigFont(app, n), text, spacingAt(n)); });
    return MeasureBig(app, text, pixels, spacingAt(pixels));
}

std::vector<BigLine> WrapBig(App& app, const std::string& text, float size, float width, int lines)
{
    int pixels = BigPixelsFor(app.Px(size) * app.PixelsPerPoint());
    std::vector<BigLine> out;
    std::string rest = text;
    while ((int)out.size() < lines - 1)
    {
        BigLine whole = MeasureBig(app, rest, pixels, 0);
        size_t space = rest.size();
        while (whole.Size.x > width && (space = rest.rfind(' ', space - 1)) != std::string::npos && space > 0)
            whole = MeasureBig(app, rest.substr(0, space), pixels, 0);
        if (whole.Size.x > width)
            break;
        out.push_back(whole);
        if (space >= rest.size())
            return out;
        rest = rest.substr(space + 1);
    }
    BigLine last = MeasureBig(app, rest, pixels, 0);
    std::string cut = rest;
    while (last.Size.x > width && !cut.empty())
    {
        while (!cut.empty() && ((unsigned char)cut.back() & 0xC0) == 0x80)
            cut.pop_back();
        if (!cut.empty())
            cut.pop_back();
        last = MeasureBig(app, cut + "\xe2\x80\xa6", pixels, 0);
    }
    out.push_back(last);
    return out;
}

float BigLineHeight(const BigLine& line)
{
    return BIG_LINE_PIXELS * line.Pixel;
}

float BigLineTop(const BigLine& line)
{
    return (BIG_LINE_PIXELS - BIG_CAPITAL_PIXELS - 2) / 2.f * line.Pixel;
}

void BigAt(App& app, const BigLine& line, ImVec2 pos, ImU32 color)
{
    ImFontBaked* baked = BigFont(app, line.Pixels);
    // from the baseline, as ImGui rounds the ascent its glyphs are placed by up
    ImVec2 origin = Snap(app, pos);
    float scale = 1 / app.PixelsPerPoint();
    origin.y += BIG_BASELINE * line.Pixel - IM_ROUND(baked->Ascent) * scale;
    DrawRun(ImGui::GetWindowDrawList(), baked, line.Text, line.Spacing * app.PixelsPerPoint(), origin, scale, color);
}

// ---- shapes

float LineWidth(App& app, float v)
{
    return WholeLine(app.Px(v) * app.PixelsPerPoint()) / app.PixelsPerPoint();
}

float Snap(App& app, float v)
{
    return std::round(v * app.PixelsPerPoint()) / app.PixelsPerPoint();
}

ImVec2 Snap(App& app, ImVec2 v)
{
    return ImVec2(Snap(app, v.x), Snap(app, v.y));
}

void FillAt(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color)
{
    if (max.x > min.x && max.y > min.y)
        draw->AddRectFilled(min, max, color);
}

void BoxAt(App& app, ImVec2 min, ImVec2 max, const BoxLook& look)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    min = Snap(app, min);
    max = Snap(app, max);
    float width = LineWidth(app, look.Width), inset = Snap(app, app.Px(look.Inset));
    if (look.CutTopRight <= 0 && look.CutBottomLeft <= 0)
    {
        if (look.Fill)
            FillAt(draw, min, max, look.Fill);
        min = ImVec2(min.x + inset, min.y + inset);
        max = ImVec2(max.x - inset, max.y - inset);
        if (!look.Border || max.x - min.x < 2 * width || max.y - min.y < 2 * width)
            return;
        FillAt(draw, min, ImVec2(max.x, min.y + width), look.Border);
        FillAt(draw, ImVec2(min.x, max.y - width), max, look.Border);
        FillAt(draw, ImVec2(min.x, min.y + width), ImVec2(min.x + width, max.y - width), look.Border);
        FillAt(draw, ImVec2(max.x - width, min.y + width), ImVec2(max.x, max.y - width), look.Border);
        return;
    }
    float topRight = Snap(app, app.Px(look.CutTopRight)), bottomLeft = Snap(app, app.Px(look.CutBottomLeft));
    if (look.Fill)
    {
        CutOutline fill = CutCorners(min, max, topRight, bottomLeft);
        draw->AddConvexPolyFilled(fill.Points, fill.Count, look.Fill);
    }
    if (look.Border)
    {
        CutOutline line = CutCorners(min, max, topRight, bottomLeft, inset + width / 2);
        draw->AddPolyline(line.Points, line.Count, look.Border, width, ImDrawFlags_Closed);
    }
}

void LineIconAt(App& app, const LineIcon& icon, float size, ImVec2 pos, ImU32 color)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float perPoint = app.PixelsPerPoint();
    IconGrid grid(app.Px(size) * perPoint);
    ImVec2 origin = Snap(app, pos);
    auto addPoints = [&](const IconPath& path)
    {
        for (const IconPoint& point : path.Points)
        {
            ImVec2 at = grid.Place(point);
            draw->PathLineTo(ImVec2(origin.x + at.x / perPoint, origin.y + at.y / perPoint));
        }
    };
    for (const IconPath& path : icon.Lines)
    {
        addPoints(path);
        draw->PathStroke(color, grid.LineWidth() / perPoint, ImDrawFlags_JoinMiter | (path.IsClosed ? ImDrawFlags_Closed : 0));
    }
    for (const IconPath& path : icon.Fills)
    {
        addPoints(path);
        draw->PathFillConvex(color);
    }
}

void DashedLineAt(App& app, float x0, float x1, float y, ImU32 color)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float width = LineWidth(app), dash = LineWidth(app, 3);
    y = Snap(app, y);
    for (float x = Snap(app, x0); x < x1; x += 2 * dash)
        FillAt(draw, ImVec2(x, y), ImVec2(std::min(x + dash, x1), y + width), color);
}

void ActiveRowAt(App& app, ImVec2 min, ImVec2 max)
{
    const TerminalColors& c = app.Terminal();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    min = Snap(app, min);
    max = Snap(app, max);
    FillAt(draw, min, max, c.RowFill);
    FillAt(draw, min, ImVec2(min.x + LineWidth(app, 3), max.y), c.RowBar);
}

void CellBarAt(App& app, ImVec2 pos, float width, int lit, int total, ImU32 color, ImU32 off, float height)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float perPoint = app.PixelsPerPoint();
    int cells = CellCount(total), litCells = LitCellCount(lit, total, cells);
    CellRow row = MakeCellRow((int)(width * perPoint), cells, WholeLine(app.Px(2) * perPoint));
    ImVec2 min = Snap(app, pos);
    float bottom = Snap(app, min.y + app.Px(height));
    for (int cell = 0; cell < cells; cell++)
    {
        float x = min.x + row.Start(cell) / perPoint;
        FillAt(draw, ImVec2(x, min.y), ImVec2(x + row.CellWidth / perPoint, bottom), cell < litCells ? color : off);
    }
}

float ToggleBoxAt(App& app, ImVec2 end, bool on, const RowInk& ink)
{
    const char* text = on ? "On" : "Off";
    ImVec2 size = LabelSize(app, MONO_13, text);
    float width = app.Px(76), height = app.Px(44);
    ImVec2 min(end.x - width, end.y - height / 2);
    BoxAt(app, min, ImVec2(end.x, min.y + height), {on ? ink.Selected : 0, on ? ink.Selected : ink.Box});
    LabelAt(app, MONO_13, ImVec2(min.x + (width - size.x) / 2, end.y - size.y / 2), on ? ink.OnSelected : ink.BoxText, text);
    return width;
}

// ---- motion

float Motion::Progress(App& app)
{
    float progress = MotionProgress(Kind, app.Style().Effects, Timer.ElapsedMs(app.Now()));
    if (progress < 1)
        app.KeepMoving();
    return progress;
}

// whether the window has the keyboard; a hidden run's never does and counts as if
static bool IsWindowInUse(App& app)
{
    if (app.GetHost().Hidden)
        return true;
    // the SDL backend keeps the window's id there; ImGui's own AppFocusLost only lasts a frame
    SDL_Window* window = SDL_GetWindowFromID((Uint32)(uintptr_t)ImGui::GetMainViewport()->PlatformHandle);
    Uint32 flags = window ? SDL_GetWindowFlags(window) : 0;
    return (flags & SDL_WINDOW_INPUT_FOCUS) && !(flags & SDL_WINDOW_MINIMIZED);
}

double LoopSeconds(App& app)
{
    if (app.Style().Effects != TerminalEffects::Full || !IsWindowInUse(app))
        return 0;
    app.KeepMoving();
    return app.Now();
}

}
