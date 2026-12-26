// The line icons' paths and whole pixels, and that every settings page has one
#include "Test.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ui/LineIcon.h"
#include "ui/SettingsPages.h"

using namespace Ui;

namespace
{

bool IsAt(const IconPoint& point, float x, float y)
{
    return point.X.At == x && point.Y.At == y;
}

struct Segment
{
    IconPoint A, B;
};

// the level lines of [icon], or the upright ones with their X and Y swapped
std::vector<Segment> LevelLines(const LineIcon& icon, bool isUpright)
{
    std::vector<Segment> lines;
    for (const IconPath& path : icon.Lines)
    {
        size_t count = path.Points.size();
        for (size_t i = 0; i + (path.IsClosed ? 0 : 1) < count; i++)
        {
            Segment line {path.Points[i], path.Points[(i + 1) % count]};
            if (isUpright)
            {
                std::swap(line.A.X, line.A.Y);
                std::swap(line.B.X, line.B.Y);
            }
            if (line.A.Y.At + line.A.Y.Arm == line.B.Y.At + line.B.Y.Arm)
                lines.push_back(line);
        }
    }
    return lines;
}

// whether [a] and [b] are over each other with a gap between them on the 24x24 grid
bool HasGap(const Segment& a, const Segment& b)
{
    auto from = [](const Segment& line) { return std::min(line.A.X.At + line.A.X.Arm, line.B.X.At + line.B.X.Arm); };
    auto to = [](const Segment& line) { return std::max(line.A.X.At + line.A.X.Arm, line.B.X.At + line.B.X.Arm); };
    return std::abs(a.A.Y.At - b.A.Y.At) > ICON_LINE && std::max(from(a), from(b)) < std::min(to(a), to(b));
}

bool IsWhole(float v)
{
    return std::abs(v - std::round(v)) < 0.001f;
}

}

TEST(LineIcon, readsEveryCommand)
{
    std::vector<IconPath> paths = ParseIconPaths("M3 4h18v12H3zM5 19l-2-3v-5l5-6 2.5.5V2L1 2");
    CHECK(paths.size() == 2);
    CHECK(paths[0].IsClosed && paths[0].Points.size() == 4);
    CHECK(IsAt(paths[0].Points[2], 21, 16) && IsAt(paths[0].Points[3], 3, 16));
    CHECK(!paths[1].IsClosed && paths[1].Points.size() == 7);
    CHECK(IsAt(paths[1].Points[1], 3, 16));
    CHECK(IsAt(paths[1].Points[3], 8, 5));
    CHECK(IsAt(paths[1].Points[4], 10.5f, 5.5f));
    CHECK(IsAt(paths[1].Points[5], 10.5f, 2));
    CHECK(IsAt(paths[1].Points[6], 1, 2));
}

TEST(LineIcon, aPathWithAnythingElseGivesNone)
{
    for (const char* path : {"", "h4", "M3", "M3 4c1 1 2 2 3 3", "M3 4h", "M3 4h4zh2", "M3 4h4 x"})
        CHECK(ParseIconPaths(path).empty());
}

TEST(LineIcon, everyPageHasOneInsideTheGrid)
{
    for (const SettingsPage& page : SETTINGS_PAGES)
    {
        LineIcon icon = MakeLineIcon(page.Icon, page.IconFill);
        CHECK(!icon.Lines.empty());
        CHECK(icon.Fills.empty() == (page.IconFill == nullptr));
        for (const std::vector<IconPath>* paths : {&icon.Lines, &icon.Fills})
        {
            for (const IconPath& path : *paths)
            {
                CHECK(path.Points.size() >= 2);
                for (const IconPoint& point : path.Points)
                {
                    for (float at : {point.X.At + point.X.Arm, point.Y.At + point.Y.Arm})
                        CHECK(at >= 0 && at <= ICON_GRID);
                }
            }
        }
    }
}

TEST(LineIcon, straightLinesHaveWholePixelsAtEverySize)
{
    LineIcon icon = MakeLineIcon("M5 3h14v7H5zM5 14h14v7H5zM12 14v6", nullptr);
    for (int size = 11; size <= 112; size++)
    {
        IconGrid grid((float)size);
        float half = grid.LineWidth() / 2.f;
        for (int i = 0; i < 2; i++)
        {
            for (const IconPoint& point : icon.Lines[i].Points)
                CHECK(IsWhole(grid.Place(point).x - half) && IsWhole(grid.Place(point).y - half));
        }
        ImVec2 end = grid.Place(icon.Lines[2].Points[1]);
        CHECK(IsWhole(end.x - half) && IsWhole(end.y));
        // the gap between the boxes stays open
        CHECK(grid.Place(icon.Lines[1].Points[0]).y - grid.Place(icon.Lines[0].Points[2]).y - grid.LineWidth() >= 1);
    }
}

TEST(LineIcon, gapsBetweenLinesStayOpenAtEverySize)
{
    int gaps = 0;
    for (const SettingsPage& page : SETTINGS_PAGES)
    {
        LineIcon icon = MakeLineIcon(page.Icon, page.IconFill);
        for (bool isUpright : {false, true})
        {
            std::vector<Segment> lines = LevelLines(icon, isUpright);
            for (size_t i = 0; i < lines.size(); i++)
            {
                for (size_t j = i + 1; j < lines.size(); j++)
                {
                    if (!HasGap(lines[i], lines[j]))
                        continue;
                    gaps++;
                    for (float size = 11; size <= 112; size += 0.1f)
                    {
                        IconGrid grid(size);
                        float apart = std::abs(grid.Place(lines[i].A).y - grid.Place(lines[j].A).y);
                        CHECK(apart - grid.LineWidth() > 0.999f);
                    }
                }
            }
        }
    }
    CHECK(gaps > 20);
}

TEST(LineIcon, onlySmallIconsHaveThinLines)
{
    CHECK_EQ(1, IconGrid(19.4f).LineWidth());
    CHECK_EQ(2, IconGrid(20).LineWidth());
    CHECK_EQ(2, IconGrid(22).LineWidth());
    CHECK_EQ(2, IconGrid(28).LineWidth());
}

TEST(LineIcon, aPlusHasEqualArms)
{
    LineIcon icon = MakeLineIcon("M8.5 8.5v4M6.5 10.5h4", nullptr);
    for (int size = 11; size <= 112; size++)
    {
        IconGrid grid((float)size);
        ImVec2 top = grid.Place(icon.Lines[0].Points[0]), bottom = grid.Place(icon.Lines[0].Points[1]);
        ImVec2 left = grid.Place(icon.Lines[1].Points[0]), right = grid.Place(icon.Lines[1].Points[1]);
        CHECK(IsWhole(top.y) && IsWhole(left.x));
        CHECK_NEAR(left.y - top.y, bottom.y - left.y, 0.001f);
        CHECK_NEAR(top.x - left.x, right.x - top.x, 0.001f);
        CHECK_NEAR(bottom.y - top.y, right.x - left.x, 0.001f);
        CHECK(bottom.y - top.y >= grid.LineWidth() + 2);
    }
}

TEST(LineIcon, slantedLinesStayWhereTheyAre)
{
    LineIcon icon = MakeLineIcon("M11 16l5-6", nullptr);
    ImVec2 from = IconGrid(28).Place(icon.Lines[0].Points[0]);
    CHECK_NEAR(from.x, 11 * 28 / 24.f, 0.001f);
    CHECK_NEAR(from.y, 16 * 28 / 24.f, 0.001f);
}
