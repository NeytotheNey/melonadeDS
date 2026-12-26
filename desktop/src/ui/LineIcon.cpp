#include "LineIcon.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>

#include "TerminalMath.h"

namespace Ui
{

namespace
{

// how far apart two lines with one unit between them are
constexpr float ICON_NARROW = ICON_LINE + 1;

// reads [count] numbers from [at] on, or none
bool ReadNumbers(const char*& at, const char* end, float* numbers, int count)
{
    const char* next = at;
    for (int i = 0; i < count; i++)
    {
        while (next < end && *next == ' ')
            next++;
        std::from_chars_result result = std::from_chars(next, end, numbers[i]);
        if (result.ec != std::errc())
            return false;
        next = result.ptr;
    }
    at = next;
    return true;
}

bool IsStraight(const IconPoint& a, const IconPoint& b)
{
    return a.X.At == b.X.At || a.Y.At == b.Y.At;
}

// lines along the grid get whole pixels at their sides and ends; slanted ones stay where they are
void SnapPath(IconPath& path)
{
    int count = (int)path.Points.size();
    for (int i = 0; i < count; i++)
    {
        IconPoint& point = path.Points[i];
        bool isEnd = !path.IsClosed && (i == 0 || i == count - 1);
        for (int next : {i - 1, i + 1})
        {
            if (!path.IsClosed && (next < 0 || next >= count))
                continue;
            const IconPoint& other = path.Points[(next + count) % count];
            if (other.X.At == point.X.At)
            {
                point.X.Snap = IconSnap::Line;
                if (isEnd)
                    point.Y.Snap = IconSnap::Edge;
            }
            else if (other.Y.At == point.Y.At)
            {
                point.Y.Snap = IconSnap::Line;
                if (isEnd)
                    point.X.Snap = IconSnap::Edge;
            }
        }
    }
}

// the ends of a line that another one crosses in the middle, measured from there
void MakeArms(IconPath& line)
{
    IconPoint &a = line.Points[0], &b = line.Points[1];
    for (auto axis : {&IconPoint::X, &IconPoint::Y})
    {
        float middle = ((a.*axis).At + (b.*axis).At) / 2, arm = (b.*axis).At - middle;
        if (arm == 0)
            continue;
        a.*axis = {middle, IconSnap::Line, -arm};
        b.*axis = {middle, IconSnap::Line, arm};
    }
}

bool IsPlus(const IconPath& a, const IconPath& b)
{
    if (a.Points.size() != 2 || b.Points.size() != 2 || !IsStraight(a.Points[0], a.Points[1]) || !IsStraight(b.Points[0], b.Points[1]))
        return false;
    return a.Points[0].X.At + a.Points[1].X.At == b.Points[0].X.At + b.Points[1].X.At
        && a.Points[0].Y.At + a.Points[1].Y.At == b.Points[0].Y.At + b.Points[1].Y.At;
}

}

std::vector<IconPath> ParseIconPaths(const char* path)
{
    std::vector<IconPath> paths;
    const char *at = path, *end = path + strlen(path);
    float x = 0, y = 0;
    while (at < end)
    {
        char command = *at++;
        if (command == ' ')
            continue;
        if (command != 'M' && (paths.empty() || !strchr("hvlHVLz", command)))
            return {};
        if (command == 'z')
        {
            paths.back().IsClosed = true;
            x = paths.back().Points[0].X.At;
            y = paths.back().Points[0].Y.At;
            continue;
        }
        bool isPair = strchr("MlL", command), isRelative = strchr("hvl", command), hasAny = false;
        float numbers[2];
        while (ReadNumbers(at, end, numbers, isPair ? 2 : 1))
        {
            float fromX = isRelative ? x : 0, fromY = isRelative ? y : 0;
            if (isPair || command == 'h' || command == 'H')
                x = fromX + numbers[0];
            if (isPair || command == 'v' || command == 'V')
                y = fromY + numbers[isPair ? 1 : 0];
            if (command == 'M' && !hasAny)
                paths.push_back({});
            else if (paths.back().IsClosed)
                return {};
            paths.back().Points.push_back({{x}, {y}});
            hasAny = true;
        }
        if (!hasAny)
            return {};
    }
    return paths;
}

LineIcon MakeLineIcon(const char* lines, const char* fill)
{
    LineIcon icon {ParseIconPaths(lines), fill ? ParseIconPaths(fill) : std::vector<IconPath>()};
    for (IconPath& path : icon.Lines)
        SnapPath(path);
    for (size_t i = 0; i < icon.Lines.size(); i++)
    {
        for (size_t j = i + 1; j < icon.Lines.size(); j++)
        {
            if (!IsPlus(icon.Lines[i], icon.Lines[j]))
                continue;
            MakeArms(icon.Lines[i]);
            MakeArms(icon.Lines[j]);
            break;
        }
    }
    for (IconPath& path : icon.Fills)
    {
        for (IconPoint& point : path.Points)
            point.X.Snap = point.Y.Snap = IconSnap::Edge;
    }
    return icon;
}

IconGrid::IconGrid(float size) : Line(WholeLine(size * ICON_LINE / ICON_GRID)), Size(WholeLine(size))
{
    // thinner where that would close a gap of one unit
    if (Line > 1 && std::lround(ICON_NARROW * Size / ICON_GRID) <= Line)
        Line--;
    // both odd or both even, so a line through the center has whole pixels on both sides
    if ((Size - Line) % 2 != 0)
        Size--;
}

float IconGrid::Place(const IconCoordinate& coordinate) const
{
    float scale = Size / ICON_GRID, distance = (coordinate.At - ICON_GRID / 2) * scale, center = Size / 2.f;
    // rounded from the center out, so both halves of an icon stay the same
    auto round = [](float v, float offset) { return std::copysign(std::floor(std::abs(v) - offset + 0.5f) + offset, v); };
    if (coordinate.Snap == IconSnap::Edge)
        distance = round(distance, Size % 2 / 2.f);
    else if (coordinate.Snap == IconSnap::Line)
    {
        distance = round(distance, 0);
        // a unit is under half a pixel in the smallest icons
        if (std::abs(coordinate.At - ICON_GRID / 2) >= ICON_NARROW)
            distance = std::copysign(std::max(std::abs(distance), Line + 1.f), distance);
    }
    if (coordinate.Arm != 0)
    {
        float half = Line / 2.f, arm = std::max(std::round(std::abs(coordinate.Arm) * scale - half), 1.f) + half;
        distance += std::copysign(arm, coordinate.Arm);
    }
    return center + distance;
}

}
