#include "SideName.h"

#include <algorithm>
#include <cmath>

// the glyphs' outlines, which ImGui's own copy of stb_truetype keeps to itself
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "imstb_rectpack.h"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"
#pragma GCC diagnostic pop

#include "imgui_internal.h"
#include "LibraryLayout.h"
#include "LibraryText.h"
#include "Terminal.h"
#include "Ui.h"

namespace Ui
{

namespace
{

// between the end of the name and the start of its next copy
constexpr float COPY_GAP = 70;
constexpr float OUTLINE = 2;
constexpr int CURVE_STEPS = 6;
// Jersey 10's ascent and descent, which is what ImGui calls its size, per em
constexpr float JERSEY_LINE_EMS = 1500.f / 1400.f;
// a filled letter is baked at most this large and stretched, so that a big window's names don't fill the atlas
constexpr float MAX_BAKED_SIZE = 320;

struct FontSource
{
    stbtt_fontinfo Info;
    float SizeScale = 1; // ImFontConfig's ExtraSizeScale
};

struct NameGlyph
{
    const FontSource* Source = nullptr;
    int Glyph = 0;
    ImWchar Char = 0;
};

// Jersey 10 and the fonts merged into it
std::vector<FontSource> OpenSources(const ImFont* font)
{
    std::vector<FontSource> sources;
    for (const ImFontConfig* config : font->Sources)
    {
        const unsigned char* data = (const unsigned char*)config->FontData;
        int offset = stbtt_GetFontOffsetForIndex(data, (int)config->FontNo);
        FontSource source;
        source.SizeScale = config->ExtraSizeScale;
        if (offset >= 0 && stbtt_InitFont(&source.Info, data, offset))
            sources.push_back(source);
    }
    return sources;
}

std::vector<NameGlyph> FindGlyphs(const std::vector<FontSource>& sources, const std::string& name)
{
    std::vector<NameGlyph> glyphs;
    const char* at = name.c_str();
    const char* end = at + name.size();
    while (at < end)
    {
        unsigned int c = 0;
        at += std::max(ImTextCharFromUtf8(&c, at, end), 1);
        for (const FontSource& source : sources)
        {
            if (int glyph = stbtt_FindGlyphIndex(&source.Info, (int)c))
            {
                glyphs.push_back({&source, glyph, (ImWchar)c});
                break;
            }
        }
    }
    return glyphs;
}

// how far the letters reach above and below the baseline, in shares of an em
struct Ink { float Top = 0, Bottom = 0; };
Ink InkOf(const std::vector<NameGlyph>& glyphs, bool isLettersOnly)
{
    Ink ink;
    for (const NameGlyph& glyph : glyphs)
    {
        // brackets and commas would shrink the letters
        if (isLettersOnly && glyph.Char < 0x80 && !isalnum((int)glyph.Char))
            continue;
        int x0, y0, x1, y1;
        if (!stbtt_GetGlyphBox(&glyph.Source->Info, glyph.Glyph, &x0, &y0, &x1, &y1))
            continue;
        float em = stbtt_ScaleForMappingEmToPixels(&glyph.Source->Info, 1);
        ink.Top = std::max(ink.Top, y1 * em);
        ink.Bottom = std::max(ink.Bottom, -y0 * em);
    }
    return ink;
}

// [use] gets the points of each of the glyph's closed lines, in font units
template <typename Use> void ForEachContour(const NameGlyph& glyph, Use use)
{
    stbtt_vertex* vertices = nullptr;
    int count = stbtt_GetGlyphShape(&glyph.Source->Info, glyph.Glyph, &vertices);
    std::vector<ImVec2> line;
    auto close = [&]
    {
        if (line.size() > 1 && line.front().x == line.back().x && line.front().y == line.back().y)
            line.pop_back();
        if (line.size() > 2)
            use(line);
        line.clear();
    };
    for (int i = 0; i < count; i++)
    {
        const stbtt_vertex& v = vertices[i];
        ImVec2 to(v.x, v.y), from = line.empty() ? to : line.back();
        if (v.type == STBTT_vmove)
            close();
        else if (v.type != STBTT_vline)
        {
            bool isCubic = v.type == STBTT_vcubic;
            ImVec2 a(v.cx, v.cy), b = isCubic ? ImVec2(v.cx1, v.cy1) : to;
            for (int step = 1; step < CURVE_STEPS; step++)
            {
                float t = (float)step / CURVE_STEPS;
                line.push_back(isCubic ? ImBezierCubicCalc(from, a, b, to, t) : ImBezierQuadraticCalc(from, a, to, t));
            }
        }
        line.push_back(to);
    }
    close();
    stbtt_FreeShape(&glyph.Source->Info, vertices);
}

}

void SideName::Build(App& app, const std::string& name, float letters)
{
    float density = app.PixelsPerPoint();
    BuiltName = name;
    BuiltLetters = letters;
    BuiltDensity = density;
    Letters.clear();
    std::vector<FontSource> sources = OpenSources(app.Jersey);
    std::vector<NameGlyph> glyphs = FindGlyphs(sources, UpperCase(SidewaysName(name)));
    Ink ink = InkOf(glyphs, false), letterInk = InkOf(glyphs, true);
    if (letterInk.Top + letterInk.Bottom <= 0)
        letterInk = ink;
    if (letterInk.Top + letterInk.Bottom <= 0)
        return;
    WordFit fit = FitWord(letters * density, letterInk.Top, letterInk.Bottom);
    LeftShift = fit.LeftShift(ink.Top) / density;
    BakedSize = std::round(fit.Em * JERSEY_LINE_EMS);
    float baseline = fit.Baseline / density, em = fit.Em / density, pen = 0;
    Depth = LeftShift + baseline + ink.Bottom * em;
    for (const NameGlyph& glyph : glyphs)
    {
        const stbtt_fontinfo& info = glyph.Source->Info;
        float scale = stbtt_ScaleForMappingEmToPixels(&info, em);
        int advance = 0, bearing = 0;
        stbtt_GetGlyphHMetrics(&info, glyph.Glyph, &advance, &bearing);
        Letter letter;
        letter.Pen = pen;
        letter.Baseline = baseline;
        letter.Char = glyph.Char;
        letter.FillScale = scale / stbtt_ScaleForPixelHeight(&info, glyph.Source->SizeScale);
        letter.Bottom = pen;
        letter.Top = pen + advance * scale;
        ForEachContour(glyph, [&](const std::vector<ImVec2>& line)
        {
            std::vector<ImVec2>& contour = letter.Contours.emplace_back();
            contour.reserve(line.size());
            // the letters' tops point left, and the name goes up
            for (const ImVec2& p : line)
                contour.push_back(ImVec2(baseline - p.y * scale, -(pen + p.x * scale)));
        });
        pen += advance * scale;
        Letters.push_back(std::move(letter));
    }
    Length = pen + app.Px(COPY_GAP);
}

void SideName::DrawOutline(ImDrawList* draw, const Letter& letter, float bottom, float left, float width, ImU32 color) const
{
    int first = draw->VtxBuffer.Size;
    for (const std::vector<ImVec2>& contour : letter.Contours)
        draw->AddPolyline(contour.data(), (int)contour.size(), color, width, ImDrawFlags_Closed);
    for (int i = first; i < draw->VtxBuffer.Size; i++)
    {
        draw->VtxBuffer[i].pos.x += left;
        draw->VtxBuffer[i].pos.y += bottom;
    }
}

void SideName::DrawFill(ImDrawList* draw, const ImFontBaked* baked, const Letter& letter, float bottom, float left, ImU32 color) const
{
    const ImFontGlyph* glyph = const_cast<ImFontBaked*>(baked)->FindGlyph(letter.Char);
    if (!glyph->Visible)
        return;
    float scale = letter.FillScale / baked->Size, ascent = IM_ROUND(baked->Ascent);
    float x0 = left + letter.Baseline + (glyph->Y0 - ascent) * scale, x1 = left + letter.Baseline + (glyph->Y1 - ascent) * scale;
    float y0 = bottom - letter.Pen - glyph->X0 * scale, y1 = bottom - letter.Pen - glyph->X1 * scale;
    draw->PrimReserve(6, 4);
    draw->PrimQuadUV(ImVec2(x0, y0), ImVec2(x0, y1), ImVec2(x1, y1), ImVec2(x1, y0), ImVec2(glyph->U0, glyph->V0),
        ImVec2(glyph->U1, glyph->V0), ImVec2(glyph->U1, glyph->V1), ImVec2(glyph->U0, glyph->V1), color);
}

void SideName::Draw(App& app, const std::string& name, ImVec2 min, ImVec2 max, float moved, bool isOutline, ImU32 color)
{
    float letters = max.x - min.x - app.Px(LIBRARY_NAME_GAP);
    if (letters <= 0)
        return;
    if (name != BuiltName || letters != BuiltLetters || app.PixelsPerPoint() != BuiltDensity)
        Build(app, name, letters);
    if (Letters.empty())
        return;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float width = LineWidth(app, OUTLINE), left = min.x + LeftShift + (isOutline ? width / 2 : 0);
    ImFontBaked* baked = nullptr;
    if (!isOutline)
    {
        baked = app.Jersey->GetFontBaked(std::min(BakedSize, MAX_BAKED_SIZE), 1.f);
        // all of them first, since loading one can move the atlas under the ones drawn
        for (const Letter& letter : Letters)
            baked->FindGlyph(letter.Char);
    }
    draw->PushClipRect(min, ImVec2(min.x + Depth + 2 * width, max.y), true);
    for (float bottom = max.y + std::fmod(moved, Length); bottom > min.y - width; bottom -= Length)
    {
        for (const Letter& letter : Letters)
        {
            if (bottom - letter.Top > max.y + width || bottom - letter.Bottom < min.y - width)
                continue;
            if (isOutline)
                DrawOutline(draw, letter, bottom, left, width, color);
            else
                DrawFill(draw, baked, letter, bottom, left, color);
        }
    }
    draw->PopClipRect();
}

}
