// rowbincheck: host check of SporkGL's row bin ranges (GPU::SporkRowBin; the SporkRowBin pass and the
// SporkRowBin BinnedPixel in GPU3D_Compute_SporkShaders.h) against BinnedPixel's two BinPolygon tests
// (GPU3D_Compute_shaders.h), pixel by pixel. both are ported line by line with GLSL's wrapping int
// math. tile sizes as TileSizeFor gives them at scales 1 to 16 (the scale's own and the forced 8, 16
// and 32), rows on and off the polygon, X spans and extremes from tile edges to INT_MIN and INT_MAX.
// it prints 0 mismatches when the ranges are exact. Build and run (about 30 s):
//   c++ -O2 -std=c++17 rowbincheck.cpp -o /tmp/rowbincheck && /tmp/rowbincheck
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

// GLSL int math wraps
static int Sub(int a, int b) { return (int)((uint32_t)a - (uint32_t)b); }
static int Clamp(int v, int lo, int hi) { return std::min(std::max(v, lo), hi); }

struct Polygon
{
    int FirstXSpan, YTop, YBot, XMin, XMax, XMinY, XMaxY;
};
struct Span
{
    int X0, X1;
};
static std::vector<Span> XSpanSetups;

// BinPolygonFunction
static bool BinPolygon(const Polygon& polygon, int tlx, int tly, int brx, int bry)
{
    if (polygon.YTop > bry || polygon.YBot <= tly)
        return false;
    int polygonHeight = Sub(polygon.YBot, polygon.YTop);
    int polyInnerTopY = Clamp(Sub(tly, polygon.YTop), 0, std::max(polygonHeight - 1, 0));
    int polyInnerBotY = Clamp(Sub(bry, polygon.YTop), 0, std::max(polygonHeight - 1, 0));
    const Span& xspanTop = XSpanSetups[polygon.FirstXSpan + polyInnerTopY];
    const Span& xspanBot = XSpanSetups[polygon.FirstXSpan + polyInnerBotY];
    int minXL;
    if (polygon.XMinY >= tly && polygon.XMinY <= bry)
        minXL = polygon.XMin;
    else
        minXL = std::min(xspanTop.X0, xspanBot.X0);
    if (minXL > brx)
        return false;
    int maxXR;
    if (polygon.XMaxY >= tly && polygon.XMaxY <= bry)
        maxXR = polygon.XMax;
    else
        maxXR = Sub(std::max(xspanTop.X1, xspanBot.X1), 1);
    if (maxXR < tlx)
        return false;
    return true;
}

// the per-fragment BinnedPixel (pixel x and y are 0 or more)
static bool BinnedPixel(const Polygon& polygon, int x, int y, int tileSize, int coarseW, int coarseH)
{
    int ctlx = (x / coarseW) * coarseW, ctly = (y / coarseH) * coarseH;
    int cbrx = ctlx + coarseW - 1, cbry = ctly + coarseH - 1;
    int ftx = (x - ctlx) / tileSize, fty = (y - ctly) / tileSize;
    int ftlx = ctlx + ftx * tileSize, ftly = ctly + fty * tileSize;
    int fbrx = ftlx + tileSize - 1, fbry = ftly + tileSize - 1;
    return BinPolygon(polygon, ctlx, ctly, cbrx, cbry) && BinPolygon(polygon, ftlx, ftly, fbrx, fbry);
}

// the SporkRowBin pass: RowBinRange and main
static void RowBinRange(const Polygon& polygon, int top, int bot, int size, int& lo, int& hi)
{
    if (polygon.YTop > bot || polygon.YBot <= top)
    {
        lo = 1;
        hi = 0;
        return;
    }
    int polygonHeight = Sub(polygon.YBot, polygon.YTop);
    int spanTop = polygon.FirstXSpan + Clamp(Sub(top, polygon.YTop), 0, std::max(polygonHeight - 1, 0));
    int spanBot = polygon.FirstXSpan + Clamp(Sub(bot, polygon.YTop), 0, std::max(polygonHeight - 1, 0));
    int minXL;
    if (polygon.XMinY >= top && polygon.XMinY <= bot)
        minXL = polygon.XMin;
    else
        minXL = std::min(XSpanSetups[spanTop].X0, XSpanSetups[spanBot].X0);
    int maxXR;
    if (polygon.XMaxY >= top && polygon.XMaxY <= bot)
        maxXR = polygon.XMax;
    else
        maxXR = Sub(std::max(XSpanSetups[spanTop].X1, XSpanSetups[spanBot].X1), 1);
    lo = minXL & -size;
    hi = maxXR | (size - 1);
}

static uint32_t RowRange(const Polygon& polygon, int y, int tileSize, int coarseW, int coarseH)
{
    int coarseTop = (y / coarseH) * coarseH;
    int fineTop = coarseTop + ((y - coarseTop) / tileSize) * tileSize;
    int clo, chi, flo, fhi;
    RowBinRange(polygon, coarseTop, coarseTop + coarseH - 1, coarseW, clo, chi);
    RowBinRange(polygon, fineTop, fineTop + tileSize - 1, tileSize, flo, fhi);
    int lo = std::max(clo, flo), hi = std::min(chi, fhi);
    uint32_t range = 1;
    if (lo <= hi && hi >= 0 && lo <= 0xFFFF)
        range = (uint32_t)std::max(lo, 0) | ((uint32_t)std::min(hi, 0xFFFF) << 16);
    return range;
}

// TileSizeForScale with GetMSBit
static int TileSizeForScale(int scale)
{
    uint8_t s = (uint8_t)(2 * scale / 9);
    s |= s >> 1;
    s |= s >> 2;
    s |= s >> 4;
    s = (uint8_t)(s - (s >> 1));
    s = (uint8_t)(s << 1);
    s = (uint8_t)(s + (s == 0));
    return std::min(8 * s, 32);
}

int main()
{
    std::mt19937 rng(12345);
    auto pick = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    // an x near a tile edge, near the screen, past 0xFFFF, or an extreme
    auto xValue = [&](int width, int tile) {
        switch (pick(0, 9))
        {
        case 0: return pick(INT_MIN, INT_MAX);
        case 1: return pick(0, 3) == 0 ? INT_MIN : pick(0, 1) ? INT_MAX : INT_MIN + 1;
        case 2: return 0xFFFF + pick(-2 * tile, 2 * tile);
        case 3: return pick(-3 * tile, 0);
        case 4: return width + pick(-2 * tile, 2 * tile);
        default: return pick(0, width / tile) * tile + pick(-2, 2);
        }
    };
    long long cases = 0, rows = 0, pixels = 0, mismatches = 0, passing = 0;
    for (int scale = 1; scale <= 16; scale++)
    {
        int sizes[4] = {TileSizeForScale(scale), 8, 16, 32};
        for (int si = 0; si < 4; si++)
        {
            int tileSize = sizes[si];
            if (si > 0 && tileSize == sizes[0])
                continue;
            int coarseW = 8 * tileSize, coarseH = (tileSize < 32 ? 4 : 6) * tileSize;
            int width = 256 * scale;
            // polygons until a budget of pixels per tile size and scale
            long long comboStart = pixels;
            for (int n = 0; pixels - comboStart < 200000000; n++)
            {
                cases++;
                Polygon p;
                p.FirstXSpan = 0;
                p.YTop = pick(0, 4) == 0 ? pick(-coarseH, 0) : pick(0, 192 * scale);
                int height = pick(0, 4) == 0 ? pick(0, 2) : pick(1, 3 * coarseH);
                p.YBot = p.YTop + height;
                XSpanSetups.assign(std::max(height, 1), Span{});
                for (Span& s : XSpanSetups)
                {
                    s.X0 = xValue(width, tileSize);
                    s.X1 = pick(0, 3) == 0 ? xValue(width, tileSize) : s.X0 + pick(-3, 3 * tileSize);
                }
                p.XMin = xValue(width, tileSize);
                p.XMax = xValue(width, tileSize);
                p.XMinY = pick(0, 1) ? p.YTop + pick(-tileSize, height + tileSize) : pick(INT_MIN, INT_MAX);
                p.XMaxY = pick(0, 1) ? p.YTop + pick(-tileSize, height + tileSize) : pick(INT_MIN, INT_MAX);
                // every 50th case tries every x a 16 bit range has, the rest a wide screen's
                int xEnd = n % 50 == 0 ? 0x10000 : 2 * width + 64;
                // the polygon's rows, and rows around them where the y test fails
                for (int y = std::max(p.YTop - coarseH, 0); y < p.YBot + coarseH; y++)
                {
                    // a row the fragment shader reads is a span of the polygon; around it the pass
                    // computes the same, with the span index clamped like BinPolygon's
                    rows++;
                    uint32_t range = RowRange(p, y, tileSize, coarseW, coarseH);
                    uint32_t lo = range & 0xFFFF, hi = range >> 16;
                    for (int x = 0; x < xEnd; x++)
                    {
                        bool want = BinnedPixel(p, x, y, tileSize, coarseW, coarseH);
                        bool got = (uint32_t)x >= lo && (uint32_t)x <= hi;
                        pixels++;
                        passing += want;
                        if (want != got && mismatches++ < 10)
                            printf("mismatch scale=%d tile=%d ytop=%d ybot=%d y=%d x=%d want=%d range=%u..%u\n", scale, tileSize,
                                p.YTop, p.YBot, y, x, want, lo, hi);
                    }
                }
            }
        }
    }
    printf("polygons=%lld rows=%lld pixels=%lld passing=%lld mismatches=%lld\n", cases, rows, pixels, passing, mismatches);
    return mismatches != 0;
}
