// Icons of straight lines on a 24x24 grid, from SVG paths and placed on whole pixels; no ImGui calls, so the tests build it
#pragma once

#include <vector>

#include "imgui.h"

namespace Ui
{

constexpr float ICON_GRID = 24;
constexpr float ICON_LINE = 2; // the lines' width on the grid

// what lands on whole pixels: nothing, the sides of the line along it, or the point itself (a line's end, a filled shape)
enum class IconSnap { None, Line, Edge };
struct IconCoordinate
{
    float At = 0;
    IconSnap Snap = IconSnap::None;
    float Arm = 0; // from At to here, for the ends of a plus, whose arms stay equal
};
struct IconPoint
{
    IconCoordinate X, Y;
};
struct IconPath
{
    std::vector<IconPoint> Points;
    bool IsClosed = false;
};
struct LineIcon
{
    std::vector<IconPath> Lines, Fills;
};

// The paths in [path], which has only M h v l H V L z; none when it has anything else.
std::vector<IconPath> ParseIconPaths(const char* path);
// [lines] and [fill] (may be null) with what of them snaps
LineIcon MakeLineIcon(const char* lines, const char* fill);

// Where an icon [size] device pixels big has its points
class IconGrid
{
public:
    explicit IconGrid(float size);

    int LineWidth() const { return Line; }
    // from the icon's top left
    ImVec2 Place(const IconPoint& point) const { return ImVec2(Place(point.X), Place(point.Y)); }

private:
    float Place(const IconCoordinate& coordinate) const;

    int Line, Size;
};

}
