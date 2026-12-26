#include "TerminalMath.h"

#include <algorithm>
#include <cmath>

namespace Ui
{

namespace
{

// Jersey 10 draws on a grid of 75 units in a 1400-unit em
constexpr float EM_FONT_PIXELS = 1400.f / 75.f;
constexpr float SQRT_2 = 1.41421356f;
constexpr double HOLD_SECONDS = 0.5;

// the part of the convex [outline] where [sign] * (x - y) is at most [limit]
CutOutline CutWhere(const CutOutline& outline, float sign, float limit)
{
    CutOutline kept;
    auto add = [&kept](ImVec2 p)
    {
        const ImVec2* last = kept.Count > 0 ? &kept.Points[kept.Count - 1] : nullptr;
        if (kept.Count < IM_ARRAYSIZE(kept.Points) && !(last && last->x == p.x && last->y == p.y))
            kept.Points[kept.Count++] = p;
    };
    for (int i = 0; i < outline.Count; i++)
    {
        ImVec2 from = outline.Points[i], to = outline.Points[(i + 1) % outline.Count];
        float a = sign * (from.x - from.y), b = sign * (to.x - to.y);
        if (a <= limit)
            add(from);
        if ((a <= limit) != (b <= limit))
        {
            float part = (limit - a) / (b - a);
            add(ImVec2(from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part));
        }
    }
    return kept;
}

// the app's CubicBezierEasing(0.3, 0.6, 0.2, 1)
float WipeEase(float t)
{
    auto bezier = [](float s, float a, float b) { return 3 * (1 - s) * (1 - s) * s * a + 3 * (1 - s) * s * s * b + s * s * s; };
    float low = 0, high = 1;
    for (int i = 0; i < 16; i++)
    {
        float middle = (low + high) / 2;
        (bezier(middle, 0.3f, 0.2f) < t ? low : high) = middle;
    }
    return bezier((low + high) / 2, 0.6f, 1.f);
}

float StepEase(float t, int steps)
{
    return std::floor(t * steps) / steps;
}

}

int BigPixelsFor(float emPx)
{
    return std::max(1, (int)std::lround(emPx / EM_FONT_PIXELS));
}

int BigBoxPixels(const std::string& text)
{
    return BIG_CAPITAL_PIXELS + 2 + (UpperCase(text) != text ? BIG_DESCENDER_PIXELS : 0);
}

int FitBigPixels(int wanted, float room, const std::function<float(int pixels)>& widthAt)
{
    int pixels = std::max(wanted, 1);
    while (pixels > 1)
    {
        float width = widthAt(pixels);
        if (width <= room)
            break;
        pixels = std::max(1, std::min(pixels - 1, (int)(pixels * std::max(room, 0.f) / width)));
    }
    return pixels;
}

int FitTextPixels(int size, float room, const std::function<float(int size)>& widthAt)
{
    while (size > 1 && widthAt(size) > room)
        size--;
    return std::max(size, 1);
}

int WholeLine(float px)
{
    return std::max(1, (int)std::lround(px));
}

std::string UpperCase(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); i++)
    {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x80)
        {
            out += c >= 'a' && c <= 'z' ? (char)(c - 32) : (char)c;
            continue;
        }
        bool isLatin = c >= 0xC3 && c <= 0xC5 && i + 1 < text.size() && ((unsigned char)text[i + 1] & 0xC0) == 0x80;
        if (!isLatin)
        {
            out += (char)c;
            continue;
        }
        unsigned code = ((c & 0x1Fu) << 6) | ((unsigned char)text[++i] & 0x3Fu);
        if (code == 0xDF)
        {
            out += "SS";
            continue;
        }
        if (code >= 0xE0 && code <= 0xFE && code != 0xF7)
            code -= 0x20;
        else if (code == 0xFF)
            code = 0x178;
        else if ((code >= 0x139 && code <= 0x148) || (code >= 0x179 && code <= 0x17E))
            code -= code % 2 == 0 ? 1 : 0;
        else if (code >= 0x100 && code <= 0x177 && code != 0x131 && code != 0x138 && code != 0x149)
            code -= code % 2;
        out += (char)(0xC0 | (code >> 6));
        out += (char)(0x80 | (code & 0x3F));
    }
    return out;
}

int CellCount(int total, int maxCells)
{
    return std::clamp(total, 0, std::max(maxCells, 1));
}

int LitCellCount(int lit, int total, int cells)
{
    if (cells <= 0 || lit <= 0)
        return 0;
    if (lit >= total)
        return cells;
    return std::clamp((int)((long long)lit * cells / total), 1, std::max(cells - 1, 1));
}

CellRow MakeCellRow(int width, int cells, int gap)
{
    if (cells <= 0)
        return {};
    int gaps = cells - 1;
    // a bar too narrow for its gaps does without them
    int usedGap = width - gaps * gap >= cells ? gap : 0;
    int room = std::max(width - gaps * usedGap, 0);
    return {room / cells, usedGap, room % cells, gaps};
}

int SliderStepAt(float x, float width, float reach, int steps)
{
    float fraction = (x - reach) / std::max(width - 2 * reach, 1.f);
    return (int)std::lround(std::clamp(fraction, 0.f, 1.f) * std::max(steps, 0));
}

CutOutline CutCorners(ImVec2 min, ImVec2 max, float topRight, float bottomLeft, float inset)
{
    float w = max.x - min.x, h = max.y - min.y;
    CutOutline box;
    if (w - 2 * inset <= 0 || h - 2 * inset <= 0)
        return box;
    box.Count = 4;
    box.Points[0] = ImVec2(inset, inset);
    box.Points[1] = ImVec2(w - inset, inset);
    box.Points[2] = ImVec2(w - inset, h - inset);
    box.Points[3] = ImVec2(inset, h - inset);
    // moving a diagonal in by the inset moves where it meets a side by the inset times the square root of two
    float longest = std::min(w, h);
    if (topRight > 0)
        box = CutWhere(box, 1, w - std::min(topRight, longest) - inset * SQRT_2);
    if (bottomLeft > 0)
        box = CutWhere(box, -1, h - std::min(bottomLeft, longest) - inset * SQRT_2);
    for (int i = 0; i < box.Count; i++)
        box.Points[i] = ImVec2(box.Points[i].x + min.x, box.Points[i].y + min.y);
    return box;
}

std::vector<float> ShareWidths(const std::vector<float>& wanted, float room)
{
    if (wanted.empty())
        return {};
    float sum = 0;
    for (float width : wanted)
        sum += width;
    if (sum > room)
        return std::vector<float>(wanted.size(), std::floor(std::max(room, 0.f) / wanted.size()));
    float share = std::floor((room - sum) / wanted.size());
    std::vector<float> widths = wanted;
    for (float& width : widths)
        width += share;
    return widths;
}

PressKind ItemPress::Update(const PressInput& input)
{
    // a key held since another item doesn't press this one
    bool isNew = input.IsByMouse || input.IsConfirmNew || input.IsEnterNew;
    // Enter activates its item for one frame, and may do so again while it's held
    if (input.IsActivated && isNew && !(IsHeld(input.Item) && IsByEnter))
    {
        Item = input.Item;
        IsByMouse = input.IsByMouse;
        IsByEnter = !input.IsByMouse && !input.IsConfirmNew;
        StartedAt = input.Now;
        LastFrame = input.Frame;
        HasFired = false;
    }
    if (!IsHeld(input.Item))
        return PressKind::None;
    // away for a frame, or the mouse or the focus went off it
    if (input.Frame - LastFrame > 1 || !(IsByMouse ? input.IsHovered : input.IsFocused))
    {
        Drop();
        return PressKind::None;
    }
    LastFrame = input.Frame;
    if (IsByEnter ? input.IsEnterDown : input.IsActive)
    {
        if (HasFired || input.Now - StartedAt < HOLD_SECONDS)
            return PressKind::None;
        HasFired = true;
        return PressKind::Long;
    }
    bool isShort = !HasFired;
    Drop();
    return isShort ? PressKind::Short : PressKind::None;
}

double MotionTimer::ElapsedMs(double now)
{
    if (IsPending)
    {
        IsPending = false;
        StartedAt = now;
    }
    return (now - StartedAt) * 1000;
}

int MotionMs(MotionKind kind)
{
    switch (kind)
    {
    case MotionKind::Shear: return 180;
    case MotionKind::Print: return 400;
    case MotionKind::Wipe: return 200;
    case MotionKind::TintFade: return 120;
    default: return 900;
    }
}

bool IsMotionAllowed(MotionKind kind, TerminalEffects effects)
{
    bool isShort = kind == MotionKind::Wipe || kind == MotionKind::TintFade;
    return effects == TerminalEffects::Full || (isShort && effects == TerminalEffects::Low);
}

float MotionProgress(MotionKind kind, TerminalEffects effects, double elapsedMs)
{
    if (!IsMotionAllowed(kind, effects) || elapsedMs >= MotionMs(kind))
        return 1;
    float t = (float)std::max(elapsedMs / MotionMs(kind), 0.0);
    return kind == MotionKind::Shear ? StepEase(t, 4) : kind == MotionKind::Print ? StepEase(t, 12) : kind == MotionKind::Wipe ? WipeEase(t) : t;
}

}
