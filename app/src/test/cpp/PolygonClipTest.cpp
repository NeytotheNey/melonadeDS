// Host test for the core's GPU3D_Clip.h; it is not part of the Gradle build and exits 1 if a check fails.
// g++ -std=c++20 -O2 -fwrapv -Wall -Wextra -Wno-unused-parameter -I../melonDS-android-lib/src src/test/cpp/PolygonClipTest.cpp -o polygon-clip-test && ./polygon-clip-test

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <type_traits>
#include "GPU3D.h"
#include "GPU3D_Clip.h"

using namespace melonDS;

static int failures = 0;

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

// The clipping as it was before GPU3D_Clip.h, but for bigger arrays, the attributes as a parameter and the notes in these two.
namespace Old
{

static bool dividesByZero = false;
static int mostVertices = 0;

template<int comp, s32 plane, bool attribs, typename V>
void ClipSegment(V* outbuf, V* vin, V* vout)
{
    s64 factor_num = vin->Position[3] - (plane*vin->Position[comp]);
    s32 factor_den = factor_num - (vout->Position[3] - (plane*vout->Position[comp]));

    // such a division crashes on x86
    if (factor_den == 0) { dividesByZero = true; factor_den = 1; }

#define INTERPOLATE(var)  { outbuf->var = (vin->var + ((vout->var - vin->var) * factor_num) / factor_den); }

    if (comp != 0) INTERPOLATE(Position[0]);
    if (comp != 1) INTERPOLATE(Position[1]);
    if (comp != 2) INTERPOLATE(Position[2]);
    INTERPOLATE(Position[3]);
    outbuf->Position[comp] = plane*outbuf->Position[3];

    if constexpr (attribs)
    {
        INTERPOLATE(Color[0]);
        INTERPOLATE(Color[1]);
        INTERPOLATE(Color[2]);

        INTERPOLATE(TexCoords[0]);
        INTERPOLATE(TexCoords[1]);
    }

    outbuf->Clipped = true;

#undef INTERPOLATE
}

template<int comp, bool attribs, typename V>
int ClipAgainstPlane(u32 polygonAttr, V* vertices, int nverts, int clipstart)
{
    if (nverts >= clipstart)
    {
        bool allInside = true;
        for (int i = clipstart; i < nverts; i++)
        {
            const s32 w = vertices[i].Position[3];
            const s32 p = vertices[i].Position[comp];
            if (w < 0 || p > w || p < -w)
            {
                allInside = false;
                break;
            }
        }
        if (allInside)
            return nverts;
    }

    V temp[64];
    int prev, next;
    int c = clipstart;

    if (clipstart == 2)
    {
        temp[0] = vertices[0];
        temp[1] = vertices[1];
    }

    for (int i = clipstart; i < nverts; i++)
    {
        prev = i-1; if (prev < 0) prev = nverts-1;
        next = i+1; if (next >= nverts) next = 0;

        V vtx = vertices[i];
        if (vtx.Position[comp] > vtx.Position[3])
        {
            if ((comp == 2) && (!(polygonAttr & (1<<12)))) return 0;

            V* vprev = &vertices[prev];
            if (vprev->Position[comp] <= vprev->Position[3])
            {
                ClipSegment<comp, 1, attribs>(&temp[c], &vtx, vprev);
                c++;
            }

            V* vnext = &vertices[next];
            if (vnext->Position[comp] <= vnext->Position[3])
            {
                ClipSegment<comp, 1, attribs>(&temp[c], &vtx, vnext);
                c++;
            }
        }
        else
            temp[c++] = vtx;
    }

    mostVertices = std::max(mostVertices, c);
    nverts = c; c = clipstart;
    for (int i = clipstart; i < nverts; i++)
    {
        prev = i-1; if (prev < 0) prev = nverts-1;
        next = i+1; if (next >= nverts) next = 0;

        V vtx = temp[i];
        if (vtx.Position[comp] < -vtx.Position[3])
        {
            V* vprev = &temp[prev];
            if (vprev->Position[comp] >= -vprev->Position[3])
            {
                ClipSegment<comp, -1, attribs>(&vertices[c], &vtx, vprev);
                c++;
            }

            V* vnext = &temp[next];
            if (vnext->Position[comp] >= -vnext->Position[3])
            {
                ClipSegment<comp, -1, attribs>(&vertices[c], &vtx, vnext);
                c++;
            }
        }
        else
            vertices[c++] = vtx;
    }

    mostVertices = std::max(mostVertices, c);

    // checkme
    if constexpr (std::is_same_v<V, Vertex>)
    {
        for (int i = 0; i < c; i++)
        {
            Vertex* vtx = &vertices[i];

            vtx->Color[0] &= ~0xFFF; vtx->Color[0] += 0xFFF;
            vtx->Color[1] &= ~0xFFF; vtx->Color[1] += 0xFFF;
            vtx->Color[2] &= ~0xFFF; vtx->Color[2] += 0xFFF;
        }
    }

    return c;
}

template<bool attribs, typename V>
int ClipPolygon(u32 polygonAttr, V* vertices, int nverts, int clipstart)
{
    // clip.
    // for each vertex:
    // if it's outside, check if the previous and next vertices are inside
    // if so, place a new vertex at the edge of the view volume

    // TODO: check for 1-dot polygons
    // TODO: the hardware seems to use a different algorithm. it reacts differently to vertices with W=0
    // some vertices that should get Y=-0x1000 get Y=0x1000 for some reason on hardware. it doesn't make sense.
    // clipping seems to process the Y plane before the X plane.

    // Skip all three clipping passes when every vertex is already inside the positive-W frustum.
    bool allInside = true;
    for (int i = clipstart; i < nverts; i++)
    {
        const s32 w = vertices[i].Position[3];
        if (w < 0 ||
            vertices[i].Position[0] > w || vertices[i].Position[0] < -w ||
            vertices[i].Position[1] > w || vertices[i].Position[1] < -w ||
            vertices[i].Position[2] > w || vertices[i].Position[2] < -w)
        {
            allInside = false;
            break;
        }
    }
    if (allInside)
        return nverts;

    // Z clipping
    nverts = ClipAgainstPlane<2, attribs>(polygonAttr, vertices, nverts, clipstart);

    // Y clipping
    nverts = ClipAgainstPlane<1, attribs>(polygonAttr, vertices, nverts, clipstart);

    // X clipping
    nverts = ClipAgainstPlane<0, attribs>(polygonAttr, vertices, nverts, clipstart);

    return nverts;
}

}

static std::mt19937 rng(1);

static s32 Between(s32 low, s32 high)
{
    return (s32)((s64)low + (s64)(rng() % (u32)((s64)high - low + 1)));
}

// a value of a random size class, up to all 32 bits
static s32 AnySize(int maxBits)
{
    s32 value = (s32)(rng() >> (32 - Between(1, maxBits)));
    return (rng() & 1) ? -value : value;
}

enum Shape
{
    Shape_Tiny,      // coordinates of a few units, W 0 and below 0 included
    Shape_Near,      // on or a few units off the planes
    Shape_Scene,     // the size games use
    Shape_OutsideOf, // all vertices outside of one plane, some by just a unit
    Shape_LimitSize, // around the size where the early exit gives up
    Shape_Huge,      // all 32 bits
    Shape_Count,
};

static void MakePosition(s32* pos, Shape shape, int comp, int side)
{
    switch (shape)
    {
    case Shape_Tiny:
        for (int i = 0; i < 4; i++)
            pos[i] = Between(-6, 6);
        return;
    case Shape_Scene:
        pos[3] = (rng() % 4) ? Between(0, 1 << 20) : AnySize(20);
        for (int i = 0; i < 3; i++)
            pos[i] = AnySize(21);
        break;
    case Shape_LimitSize:
        for (int i = 0; i < 4; i++)
            pos[i] = ((rng() & 1) ? 1 : -1) * ((1 << Between(26, 30)) + Between(-3, 3));
        if (comp != 0)
            return;
        // a third of the polygons outside of X, and just small enough to leave early
        for (int i = 1; i < 4; i++)
            pos[i] = ((rng() & 1) ? 1 : -1) * ((1 << Between(26, 27)) + Between(-3, 3));
        pos[0] = side * (pos[3] + Between(1, 3));
        return;
    case Shape_Huge:
        for (int i = 0; i < 4; i++)
            pos[i] = (rng() % 8) ? (s32)rng() : INT32_MIN + Between(0, 1);
        // a W whose negative doesn't fit, in some polygons for all vertices
        if (comp == 0 || rng() % 4 == 0)
            pos[3] = INT32_MIN;
        return;
    default:
        pos[3] = (rng() % 8) ? std::abs(AnySize(24)) : AnySize(24);
        for (int i = 0; i < 3; i++)
            pos[i] = (rng() % 4) ? ((rng() & 1) ? 1 : -1) * pos[3] + Between(-3, 3) : AnySize(24);
        break;
    }
    if (shape == Shape_OutsideOf)
        pos[comp] = side * (pos[3] + ((rng() & 1) ? Between(1, 3) : std::abs(AnySize(20)) + 1));
}

static void MakeVertex(Vertex& vtx, Shape shape, int comp, int side, bool isReused)
{
    // the engine leaves W 0 to 0xFFFFFF and a position inside on those, but the clipping takes any
    MakePosition(vtx.Position, shape, comp, side);
    if (isReused && (rng() % 8))
    {
        vtx.Position[3] &= 0xFFFFFF;
        for (int i = 0; i < 3; i++)
            vtx.Position[i] = std::clamp(vtx.Position[i], -vtx.Position[3], vtx.Position[3]);
    }
    for (s32& color : vtx.Color)
        color = (rng() % 8) ? (s32)((rng() & 0x1F) << 12) + 0xFFF : (s32)(rng() & 0x1FFFF);
    for (s16& coord : vtx.TexCoords)
        coord = (s16)rng();
    for (s32& value : vtx.FinalPosition) value = (s32)rng();
    for (s32& value : vtx.FinalColor) value = (s32)rng();
    for (s32& value : vtx.HiresPosition) value = (s32)rng();
    vtx.Clipped = false;
}

static bool SameVertex(const Vertex& a, const Vertex& b)
{
    if (memcmp(a.Position, b.Position, sizeof(a.Position)) || memcmp(a.Color, b.Color, sizeof(a.Color))
        || memcmp(a.TexCoords, b.TexCoords, sizeof(a.TexCoords)) || a.Clipped != b.Clipped)
        return false;
    // a new vertex gets the rest from SubmitPolygon
    return a.Clipped || (!memcmp(a.FinalPosition, b.FinalPosition, sizeof(a.FinalPosition))
        && !memcmp(a.FinalColor, b.FinalColor, sizeof(a.FinalColor)) && !memcmp(a.HiresPosition, b.HiresPosition, sizeof(a.HiresPosition)));
}

static bool SameVertex(const ClipPosition& a, const ClipPosition& b)
{
    return !memcmp(a.Position, b.Position, sizeof(a.Position)) && a.Clipped == b.Clipped;
}

struct Counts
{
    int Inside = 0, Outside = 0, Clipped = 0, Gone = 0, DivideByZero = 0, TooMany = 0;
};

// Clips one polygon the old and the new way; false if anything the engine can read afterwards differs.
template<bool attribs, typename V>
static bool ClipsAlike(const V* sent, int nverts, int clipstart, u32 attr, Counts& counts)
{
    V old[64];
    std::copy_n(sent, nverts, old);
    Old::dividesByZero = false;
    Old::mostVertices = 0;
    const int expected = Old::ClipPolygon<attribs>(attr, old, nverts, clipstart);
    if (Old::dividesByZero)
    {
        counts.DivideByZero++;
        return true;
    }

    const V* verts[MaxClipVertices];
    for (int i = 0; i < nverts; i++)
        verts[i] = &sent[i];
    const ClipResult result = TestClip(verts, nverts, clipstart);
    V pool[ClipPoolSize];
    const int n = ClipPolygon<attribs>(verts, pool, nverts, clipstart, (attr & (1<<12)) != 0);

    counts.Inside += result == ClipResult::Inside;
    counts.Outside += result == ClipResult::Outside;
    counts.Clipped += result == ClipResult::Crosses && n > 0;
    counts.Gone += result == ClipResult::Crosses && n == 0;

    // the old code wrote past its arrays there
    if (Old::mostVertices > MaxClipVertices)
    {
        counts.TooMany++;
        return n >= 0 && n <= MaxClipVertices;
    }

    bool same = n == expected;
    for (int i = 0; same && i < n; i++)
        same = SameVertex(*verts[i], old[i]);
    return same;
}

int main()
{
    constexpr int numCases = 1000000;
    int different = 0;
    Counts counts[Shape_Count];
    for (int shape = 0; shape < Shape_Count; shape++)
    {
        for (int i = 0; i < numCases; i++)
        {
            const int nverts = 3 + (rng() & 1);
            const int clipstart = (rng() & 1) * 2;
            const u32 attr = (rng() & 1) << 12;
            const int comp = rng() % 3, side = (rng() & 1) ? 1 : -1;

            Vertex sent[4];
            ClipPosition native[4];
            for (int j = 0; j < nverts; j++)
            {
                MakeVertex(sent[j], (Shape)shape, comp, side, j < clipstart);
                std::copy_n(sent[j].Position, 4, native[j].Position);
                native[j].Clipped = false;
            }

            Counts ignored;
            bool same = ClipsAlike<true>(sent, nverts, clipstart, attr, counts[shape]);
            same &= ClipsAlike<false>(native, nverts, 0, attr, ignored);
            if (!same && different++ < 5)
            {
                std::printf("differs: shape %d, clipstart %d, far %d:", shape, clipstart, attr != 0);
                for (int j = 0; j < nverts; j++)
                    std::printf(" (%d %d %d %d)", sent[j].Position[0], sent[j].Position[1], sent[j].Position[2], sent[j].Position[3]);
                std::printf("\n");
            }
        }

        const Counts& c = counts[shape];
        std::printf("shape %d: %d inside, %d left early, %d clipped, %d clipped away, %d divide by zero, %d with too many vertices\n", shape,
            c.Inside, c.Outside, c.Clipped, c.Gone, c.DivideByZero, c.TooMany);
        CHECK(c.Clipped + c.Gone > 1000);
        CHECK(c.TooMany + c.DivideByZero < numCases / 20);
    }

    std::printf("%d of %d polygons differ\n", different, numCases * (int)Shape_Count);
    CHECK(different == 0);
    CHECK(counts[Shape_Scene].Inside > 1000);
    CHECK(counts[Shape_OutsideOf].Outside > 100000);
    CHECK(counts[Shape_LimitSize].Outside > 100000);

    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
