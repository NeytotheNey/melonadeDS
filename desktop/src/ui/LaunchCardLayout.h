// The launch card's times and places, as the app's LaunchCardLayout.kt and LaunchCardHost.kt have them; tested without ImGui.
#pragma once

#include <vector>

namespace Ui
{

struct LaunchRect
{
    int Left = 0, Top = 0, Right = 0, Bottom = 0;

    int Width() const { return Right - Left; }
    int Height() const { return Bottom - Top; }
    int CenterX() const { return Left + Width() / 2; }
    int CenterY() const { return Top + Height() / 2; }
    LaunchRect Moved(int x, int y) const { return {Left + x, Top + y, Right + x, Bottom + y}; }
    bool operator==(const LaunchRect&) const = default;
};

// the window a part of the card is in
enum class LaunchDisplay { Main, Second };

// where the game shows one of its screens, in the window's pixels
struct LaunchArea
{
    LaunchDisplay Display = LaunchDisplay::Main;
    LaunchRect Rect;

    bool operator==(const LaunchArea&) const = default;
};

// the card, or the half of it above or below the hinge
enum class LaunchPart { Whole, Top, Bottom };

struct LaunchPiece
{
    LaunchPart Part = LaunchPart::Whole;
    LaunchRect Rect;

    bool operator==(const LaunchPiece&) const = default;
};

// The moments of the launch as shares of its time: the card holds, jolts apart, its halves move, grow and then close.
constexpr float LAUNCH_HOLD_END = 0.18f;
constexpr float LAUNCH_OPEN_END = 0.7f;

// the crest's side in a window [width] x [height], which stays that of the closed card
int LaunchCrestSide(int width, int height);
// The left and top of the crest of [side] in [piece]: in its middle, or with its own middle on the hinge, so each half has its share.
void LaunchCrestOffset(const LaunchPiece& piece, int side, int& left, int& top);
// how much of a piece is gone at [progress], from its top and bottom edges toward its middle
float LaunchClosedShare(float progress);
// What [display] shows at [progress]: the closed card until the game's [areas] are known, the top screen's first, then its parts on their way to them.
std::vector<LaunchPiece> LaunchPieces(float progress, LaunchDisplay display, int width, int height, const std::vector<LaunchArea>& areas,
    int jolt);
// Where the card closes once the game shows on [shown]: empty for a plain cut, when it had opened toward other places.
std::vector<LaunchArea> LaunchClosingAreas(const std::vector<LaunchArea>& expected, const std::vector<LaunchArea>& shown, bool hasOpened);

// How far the card is, in milliseconds of any clock; it follows the game's start and holds nothing back.
class LaunchTimeline
{
public:
    explicit LaunchTimeline(double nowMs) : StartedAt(nowMs) {}

    // The places the screens will have, which can change until the card opens toward them; it doesn't open before there are some.
    void SetAreas(double nowMs, const std::vector<LaunchArea>& areas);
    // the game runs, and its first frame has to come in time
    void SetRunning(double nowMs) { RunningAt = nowMs; }
    // the first frame is there, on [shown]: the card goes the rest of its way, in 250 ms at most
    void OnFirstFrame(double nowMs, const std::vector<LaunchArea>& shown);

    float Progress(double nowMs) const;
    bool IsOver(double nowMs) const;
    const std::vector<LaunchArea>& Areas() const { return Places; }

private:
    double StartedAt, RunningAt = -1, OpensAt = -1, ClosesAt = -1;
    float ClosesFrom = 0;
    double ClosingMs = 0;
    std::vector<LaunchArea> Places;
};

}
