#include "LaunchCardLayout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace Ui
{

namespace
{

constexpr float JOLT_END = 0.2f, MOVE_END = 0.42f;
constexpr double LAUNCH_MS = 900;
// the most the card still covers a game that is ready
constexpr double MAX_COVER_MS = 250;
// how long the card waits for the first frame of a game that runs; a shader build can take longer and shows its own text
constexpr double MAX_FIRST_FRAME_WAIT_MS = 3000;
// of the closed card's side
constexpr float CREST_SHARE = 320 / 360.f;
// how far a screen can be from where it was expected, in pixels, for its half to close there without a visible jump
constexpr int MAX_AREA_SHIFT = 8;

int RoundUp(float v)
{
    return (int)std::floor(v + 0.5f);
}

// an even number, so both halves are the same
int CardSide(int width, int height)
{
    return std::min(width, height) / 4 * 2;
}

float Share(float progress, float start, float end)
{
    return std::clamp((progress - start) / (end - start), 0.f, 1.f);
}

LaunchRect Between(const LaunchRect& from, const LaunchRect& to, float share)
{
    auto at = [share](int a, int b) { return a + RoundUp((b - a) * share); };
    return {at(from.Left, to.Left), at(from.Top, to.Top), at(from.Right, to.Right), at(from.Bottom, to.Bottom)};
}

// where a half is after its jolt and after its move
struct Path
{
    LaunchRect Jolted, Moved;
};

// Along the axis on which [area] and the [other] one lie apart, over the middle of its own.
Path MovedApart(const LaunchRect& half, const LaunchRect& area, const LaunchRect& other, int jolt)
{
    int x = area.CenterX() - other.CenterX(), y = area.CenterY() - other.CenterY();
    if (std::abs(x) >= std::abs(y))
        return {half.Moved(x > 0 ? jolt : -jolt, 0), half.Moved(area.CenterX() - half.CenterX(), 0)};
    return {half.Moved(0, y > 0 ? jolt : -jolt), half.Moved(0, area.CenterY() - half.CenterY())};
}

LaunchRect AlongPath(float progress, const LaunchRect& half, const Path& path, const LaunchRect& area)
{
    if (progress < JOLT_END)
        return Between(half, path.Jolted, Share(progress, LAUNCH_HOLD_END, JOLT_END));
    if (progress < MOVE_END)
        return Between(path.Jolted, path.Moved, Share(progress, JOLT_END, MOVE_END));
    return Between(path.Moved, area, Share(progress, MOVE_END, LAUNCH_OPEN_END));
}

bool IsNear(const LaunchArea& a, const LaunchArea& b)
{
    auto isClose = [](int from, int to) { return std::abs(from - to) <= MAX_AREA_SHIFT; };
    return a.Display == b.Display && isClose(a.Rect.Left, b.Rect.Left) && isClose(a.Rect.Top, b.Rect.Top)
        && isClose(a.Rect.Right, b.Rect.Right) && isClose(a.Rect.Bottom, b.Rect.Bottom);
}

}

int LaunchCrestSide(int width, int height)
{
    return RoundUp(CardSide(width, height) * CREST_SHARE);
}

void LaunchCrestOffset(const LaunchPiece& piece, int side, int& left, int& top)
{
    const LaunchRect& rect = piece.Rect;
    left = rect.Left + RoundUp((rect.Width() - side) / 2.f);
    top = piece.Part == LaunchPart::Whole ? rect.Top + RoundUp((rect.Height() - side) / 2.f)
        : (piece.Part == LaunchPart::Top ? rect.Bottom : rect.Top) - side / 2;
}

float LaunchClosedShare(float progress)
{
    return Share(progress, LAUNCH_OPEN_END, 1);
}

std::vector<LaunchPiece> LaunchPieces(float progress, LaunchDisplay display, int width, int height, const std::vector<LaunchArea>& areas,
    int jolt)
{
    int side = CardSide(width, height), left = (width - side) / 2, top = (height - side) / 2;
    LaunchRect card {left, top, left + side, top + side};
    if (areas.empty() || progress < LAUNCH_HOLD_END)
        return display == LaunchDisplay::Main ? std::vector<LaunchPiece> {{LaunchPart::Whole, card}} : std::vector<LaunchPiece>();
    if (areas.size() == 1)
    {
        if (areas[0].Display != display)
            return {};
        return {{LaunchPart::Whole, Between(card, areas[0].Rect, Share(progress, LAUNCH_HOLD_END, LAUNCH_OPEN_END))}};
    }
    std::vector<LaunchPiece> pieces;
    int hinge = card.Top + side / 2;
    for (int i = 0; i < 2; i++)
    {
        const LaunchArea& area = areas[i];
        const LaunchArea& other = areas[1 - i];
        if (area.Display != display)
            continue;
        LaunchRect half = i == 0 ? LaunchRect {card.Left, card.Top, card.Right, hinge} : LaunchRect {card.Left, hinge, card.Right, card.Bottom};
        // a half alone in its window stands still until it grows
        Path path = other.Display == display ? MovedApart(half, area.Rect, other.Rect, jolt) : Path {half, half};
        pieces.push_back({i == 0 ? LaunchPart::Top : LaunchPart::Bottom, AlongPath(progress, half, path, area.Rect)});
    }
    return pieces;
}

std::vector<LaunchArea> LaunchClosingAreas(const std::vector<LaunchArea>& expected, const std::vector<LaunchArea>& shown, bool hasOpened)
{
    if (shown.empty())
        return expected;
    if (!hasOpened || expected.empty())
        return shown;
    bool isNear = std::equal(expected.begin(), expected.end(), shown.begin(), shown.end(), IsNear);
    return isNear ? shown : std::vector<LaunchArea>();
}

void LaunchTimeline::SetAreas(double nowMs, const std::vector<LaunchArea>& areas)
{
    bool hasOpened = OpensAt >= 0 && nowMs > OpensAt;
    if (ClosesAt >= 0 || hasOpened || areas.empty())
        return;
    if (OpensAt < 0)
        OpensAt = std::max(StartedAt + LAUNCH_HOLD_END * LAUNCH_MS, nowMs);
    Places = areas;
}

void LaunchTimeline::OnFirstFrame(double nowMs, const std::vector<LaunchArea>& shown)
{
    if (ClosesAt >= 0)
        return;
    float progress = Progress(nowMs);
    Places = LaunchClosingAreas(Places, shown, progress > LAUNCH_HOLD_END);
    ClosesFrom = progress;
    ClosingMs = Places.empty() ? 0 : std::min((1 - progress) * LAUNCH_MS, MAX_COVER_MS);
    ClosesAt = nowMs;
}

float LaunchTimeline::Progress(double nowMs) const
{
    if (ClosesAt >= 0)
        return ClosingMs <= 0 ? 1 : ClosesFrom + (1 - ClosesFrom) * (float)std::clamp((nowMs - ClosesAt) / ClosingMs, 0., 1.);
    if (OpensAt >= 0 && nowMs >= OpensAt)
        return std::min(LAUNCH_HOLD_END + (float)((nowMs - OpensAt) / LAUNCH_MS), LAUNCH_OPEN_END);
    return std::clamp((float)((nowMs - StartedAt) / LAUNCH_MS), 0.f, LAUNCH_HOLD_END);
}

bool LaunchTimeline::IsOver(double nowMs) const
{
    if (ClosesAt >= 0)
        return nowMs >= ClosesAt + ClosingMs;
    return RunningAt >= 0 && nowMs >= RunningAt + MAX_FIRST_FRAME_WAIT_MS;
}

}
