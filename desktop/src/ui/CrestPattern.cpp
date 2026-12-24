#include "CrestPattern.h"

#include <cmath>
#include <cstdint>

#include "Library.h"
#include "lua/LuaText.h"

namespace Ui
{

namespace
{

constexpr int HALF = CREST_SIZE / 2;
constexpr double STRONG_SHARE = 0.72;

// The mockup's generator: an FNV-1a hash of the seed, then mulberry32.
class CrestRandom
{
public:
    explicit CrestRandom(std::string_view seed)
    {
        for (char16_t unit : Frontend::LuaText::ToUtf16(seed))
        {
            // the mockup's loop takes only the first half of a surrogate pair
            if (unit < 0xDC00 || unit > 0xDFFF)
                State = (State ^ unit) * 16777619u;
        }
    }

    // from 0 up to, but not including, 1
    double Next()
    {
        State += 0x6D2B79F5u;
        uint32_t mixed = (State ^ (State >> 15)) * (State | 1);
        mixed = (mixed + (mixed ^ (mixed >> 7)) * (mixed | 61)) ^ mixed;
        return (mixed ^ (mixed >> 14)) / 4294967296.0;
    }

private:
    uint32_t State = 0x811C9DC5u;
};

CrestCorner Mirrored(CrestCorner corner)
{
    switch (corner)
    {
    case CrestCorner::TopLeft: return CrestCorner::TopRight;
    case CrestCorner::TopRight: return CrestCorner::TopLeft;
    case CrestCorner::BottomRight: return CrestCorner::BottomLeft;
    case CrestCorner::BottomLeft: break;
    }
    return CrestCorner::BottomRight;
}

}

CrestPattern MakeCrest(std::string_view seed)
{
    CrestRandom random(seed);
    CrestPattern pattern;
    for (int row = 0; row < CREST_SIZE; row++)
    {
        for (int column = 0; column < HALF; column++)
        {
            double distance = std::hypot((HALF - 0.5 - column) / HALF, (row - (HALF - 0.5)) / HALF);
            // each cell draws its three numbers even when it stays empty, or the cells after it would change
            double fill = random.Next();
            CrestCorner corner = (CrestCorner)(int)(random.Next() * 4);
            std::vector<CrestCell>& layer = random.Next() < STRONG_SHARE ? pattern.Strong : pattern.Faint;
            if (distance > 1.05 || fill > 1.02 - distance * 0.45)
                continue;

            bool square = fill < 0.5 - distance * 0.2;
            layer.push_back({column, row, square ? std::nullopt : std::optional(corner)});
            layer.push_back({CREST_SIZE - 1 - column, row, square ? std::nullopt : std::optional(Mirrored(corner))});
        }
    }
    return pattern;
}

const std::string& CrestSeed(const Frontend::LibraryEntry& entry)
{
    if (!Frontend::LuaText::IsBlank(entry.RaHash))
        return entry.RaHash;
    return Frontend::LuaText::IsBlank(entry.FileName) ? entry.Title : entry.FileName;
}

std::array<int, CREST_SIZE + 1> CrestEdges(int side)
{
    std::array<int, CREST_SIZE + 1> edges {};
    for (int i = 0; i <= HALF; i++)
    {
        int edge = (int)std::lround(i * side / (float)CREST_SIZE);
        edges[CREST_SIZE - i] = side - edge;
        edges[i] = edge;
    }
    return edges;
}

}
