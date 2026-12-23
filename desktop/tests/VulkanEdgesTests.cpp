// The core's outlines and skirts for the Vulkan renderer (GPU3D_Vulkan_Edges.cpp); VulkanSceneTests compares them with OpenGL's
#include <algorithm>
#include <memory>

#include "GPU3D_Vulkan_Scene.h"
#include "Test.h"

namespace Tests
{

using namespace melonDS;

struct Corner
{
    int X, Y;  // target pixels
    int Depth = 0x1000;
    int W = 0x1000;
    int Red = 0;
    int S = 0;
};

static const std::vector<Corner> SQUARE = {{10, 10}, {20, 10}, {20, 20}, {10, 20}};
static const std::vector<Corner> TRIANGLE = {{40, 40}, {60, 40}, {40, 60}};

// a scene that polygons are added to one by one, the way BuildVkScene does
struct EdgeScene
{
    std::unique_ptr<VkScene> Scene = std::make_unique<VkScene>();
    Polygon Poly {};
    Vertex Vertices[10] {};
    VkScenePolygon Drawn {};
    u32 First = 0;

    explicit EdgeScene(int scale = 2)
    {
        Scene->Scale = scale;
        Scene->PosFrac = 4;
        Scene->PosGrow = true;
        Scene->EdgeMark = true;
        Poly.Attr = 0x001F0000;
    }

    // only the first [drawn] corners become vertices, as for a line
    void Add(const std::vector<Corner>& corners, u32 drawn = 10)
    {
        Poly.NumVertices = (u32)corners.size();
        First = Scene->NumVertices;
        for (u32 j = 0; j < Poly.NumVertices; j++)
        {
            const Corner& corner = corners[j];
            Vertices[j].FinalColor[0] = corner.Red << 1;
            Vertices[j].TexCoords[0] = (s16)corner.S;
            Poly.Vertices[j] = &Vertices[j];
            Poly.FinalZ[j] = corner.Depth;
            Poly.FinalW[j] = corner.W;
            if (j < drawn) AddVertex(corner);
        }
        Drawn = {};
        Drawn.PolyData = &Poly;
        Drawn.Lines = Poly.Type == 1;
        Drawn.NumSkirtIndices = 99;
        BuildVkEdges(*Scene, Drawn, First);
        BuildVkSkirt(*Scene, Drawn, First);
    }

    void AddVertex(const Corner& corner)
    {
        u32 z, attr;
        VkPackDepth(corner.Depth, false, z, attr);
        VkSceneVertex& vertex = Scene->Vertices[Scene->NumVertices++];
        vertex = {{(u16)(corner.X << 4), (u16)(corner.Y << 4), (u16)z, (u16)corner.W}, {(u8)corner.Red, 0, 0, 31}, {(s16)corner.S, 0},
            attr | 0x05000000, 0x1234, 0x5678};
    }

    bool HasSkirt() const { return Drawn.NumSkirtIndices != 0; }
    double X(u32 vertex) const { return Scene->Vertices[vertex].Position[0] / 16.0; }
    double Y(u32 vertex) const { return Scene->Vertices[vertex].Position[1] / 16.0; }
};

static bool IsEdge(const VkSceneEdge& edge, float x, float y, float offset)
{
    return edge.X == x && edge.Y == y && edge.Offset == offset && edge.Pad == 0;
}

TEST(VulkanEdges, outlineIsInwardNormalsInBothWindings)
{
    // a DS pixel is 2 target pixels, and 1/64 more
    EdgeScene scene;
    scene.Add(SQUARE);
    CHECK(scene.Scene->NumEdges == 4);
    CHECK(IsEdge(scene.Scene->Edges[0], 0, 1, -12.015625f));
    CHECK(IsEdge(scene.Scene->Edges[1], -1, 0, 17.984375f));
    CHECK(IsEdge(scene.Scene->Edges[2], 0, -1, 17.984375f));
    CHECK(IsEdge(scene.Scene->Edges[3], 1, 0, -12.015625f));

    EdgeScene turned;
    turned.Add({SQUARE.rbegin(), SQUARE.rend()});
    CHECK(turned.Scene->NumEdges == 4);
    CHECK(IsEdge(turned.Scene->Edges[0], 0, -1, 17.984375f));
    CHECK(IsEdge(turned.Scene->Edges[2], 0, 1, -12.015625f));
}

TEST(VulkanEdges, neighborsHaveTheirOwnEdgesAndSkirts)
{
    // the rim x = 20 is in both, and each one's skirt reaches over it
    EdgeScene scene;
    scene.Add(SQUARE);
    scene.Add({{20, 10}, {30, 10}, {30, 20}, {20, 20}});
    CHECK(scene.First == 8 && scene.Scene->NumVertices == 16 && scene.Scene->NumEdges == 8);
    for (u32 v = 0; v < 16; v++)
        CHECK(scene.Scene->EdgeInfo[v] == (v < 8 ? 0x40000u : 0x40004u));
    CHECK_EQ(21.0, scene.X(5));
    CHECK_EQ(19.0, scene.X(12));
    CHECK(scene.Scene->SkirtIndices[24] == 8 && scene.Scene->SkirtIndices[26] == 13);
}

TEST(VulkanEdges, onlyOpaqueDrawsHaveAnOutline)
{
    // the number of edges, -1 when the vertices' info doesn't say so
    const auto edges = [](u32 attr, bool translucent, bool mask, int type)
    {
        EdgeScene scene;
        scene.Poly.Attr = attr;
        scene.Poly.Translucent = translucent;
        scene.Poly.IsShadowMask = mask;
        scene.Poly.Type = type;
        scene.Scene->EdgeInfo[0] = 1;
        scene.Add(SQUARE);
        return scene.Scene->EdgeInfo[0] == scene.Scene->NumEdges << 16 ? (int)scene.Scene->NumEdges : -1;
    };
    CHECK_EQ(4, edges(0x001F0000, false, false, 0));
    CHECK_EQ(4, edges(0x001F0000, true, false, 0));  // its opaque texels are
    CHECK_EQ(4, edges(0, false, false, 0));          // wireframe
    CHECK_EQ(0, edges(0x00100000, true, false, 0));
    CHECK_EQ(0, edges(0x001F0000, true, true, 0));
    CHECK_EQ(0, edges(0x001F0000, false, false, 1));
}

TEST(VulkanEdges, edgesWithoutLengthAreLeftOut)
{
    EdgeScene scene;
    scene.Add({{10, 10}, {20, 10}, {20, 10}, {20, 20}, {10, 20}});
    CHECK(scene.Scene->NumEdges == 4 && scene.Scene->EdgeInfo[0] == 0x40000);
    // the doubled corner moves out to one point
    CHECK(scene.Scene->NumVertices == 10 && scene.Drawn.NumSkirtIndices == 24);
    CHECK_EQ(21.0, scene.X(6));
    CHECK_EQ(9.0, scene.Y(6));
    CHECK_EQ(21.0, scene.X(7));
    CHECK_EQ(9.0, scene.Y(7));

    EdgeScene flat;
    flat.Add({{10, 10}, {20, 20}, {30, 30}});
    CHECK(flat.Scene->NumEdges == 0 && flat.Scene->EdgeInfo[0] == 0 && flat.Scene->NumVertices == 3 && !flat.HasSkirt());
}

TEST(VulkanEdges, skirtIsAPixelOutAndHalfAPixelAt1x)
{
    EdgeScene scene;
    scene.Add(SQUARE);
    CHECK(scene.Scene->NumVertices == 8 && scene.Scene->NumSkirtIndices == 24 && scene.Drawn.NumSkirtIndices == 24);
    const u16 first[12] = {0, 1, 5, 0, 5, 4, 1, 2, 6, 1, 6, 5};
    CHECK(std::equal(std::begin(first), std::end(first), scene.Scene->SkirtIndices));
    CHECK_EQ(9.0, scene.X(4));
    CHECK_EQ(9.0, scene.Y(4));
    CHECK_EQ(21.0, scene.X(6));
    CHECK_EQ(21.0, scene.Y(6));

    EdgeScene native(1);
    native.Add(SQUARE);
    CHECK_EQ(9.5, native.X(4));
    CHECK_EQ(20.5, native.X(6));

    // a sharp corner goes out by two pixels, not to where its moved edges meet
    EdgeScene sharp;
    sharp.Add({{100, 100}, {200, 98}, {200, 102}});
    CHECK_EQ(98.0, sharp.X(3));
}

TEST(VulkanEdges, skirtCarriesTheValuesOnWithinTheirLimits)
{
    EdgeScene scene;
    scene.Add({{10, 10, 60000, 0x1000, 10, 0}, {20, 10, 70000, 0x1000, 200, 160}, {20, 20, 70000, 0x1000, 200, 160},
        {10, 20, 60000, 0x1000, 10, 0}});
    const VkSceneVertex& left = scene.Scene->Vertices[4];
    const VkSceneVertex& right = scene.Scene->Vertices[5];
    // depth goes on past the polygon's, color stays in its range, texcoords a step inside theirs
    CHECK(left.Position[2] == 59000 && left.Attr == 0x05000000);
    CHECK(right.Position[2] == 71000 >> 1 && right.Attr == 0x05010000);
    CHECK(left.Color[0] == 10 && right.Color[0] == 200 && right.Color[3] == 31);
    CHECK(left.TexCoord[0] == 1 && right.TexCoord[0] == 159);
    CHECK(left.Position[3] == 0x1000 && right.Position[3] == 0x1000);
    CHECK(left.TexWord == 0x1234 && left.TexAttr == 0x5678);
}

TEST(VulkanEdges, onlySolidOpaquePolygonsGrowASkirt)
{
    const auto grows = [](void (*change)(Polygon&), const std::vector<Corner>& corners = SQUARE)
    {
        EdgeScene scene;
        change(scene.Poly);
        scene.Add(corners);
        return scene.HasSkirt() || scene.Scene->NumVertices != corners.size() || scene.Scene->NumSkirtIndices != 0;
    };
    CHECK(grows([](Polygon&) {}));
    CHECK(grows([](Polygon&) {}, TRIANGLE));
    CHECK(!grows([](Polygon& p) { p.Type = 1; }));
    CHECK(!grows([](Polygon& p) { p.Attr = 0; }));
    CHECK(!grows([](Polygon& p) { p.Attr |= 1 << 14; }));
    CHECK(!grows([](Polygon& p) { p.Translucent = true; }));
    CHECK(!grows([](Polygon& p) { p.IsShadow = true; }));
    CHECK(!grows([](Polygon& p) { p.IsShadowMask = true; }));
    CHECK(!grows([](Polygon& p) { p.Degenerate = true; }));
    CHECK(!grows([](Polygon&) {}, {{10, 10}, {20, 20}}));
    CHECK(!grows([](Polygon&) {}, {{10, 10}, {20, 10}, {20, 20, 0x1000, 0}}));
}

TEST(VulkanEdges, lineWithThreeCornersHasNeither)
{
    EdgeScene scene;
    scene.Add(SQUARE);
    scene.Poly.Type = 1;
    scene.Add({{30, 30}, {40, 30}, {40, 40}}, 2);
    CHECK(scene.Scene->NumVertices == 10 && scene.Scene->NumEdges == 4 && scene.Scene->NumSkirtIndices == 24);
    CHECK(!scene.HasSkirt() && scene.Scene->EdgeInfo[8] == 0 && scene.Scene->EdgeInfo[9] == 0);
}

TEST(VulkanEdges, clippedPolygonKeepsAllItsCorners)
{
    // the most corners a polygon can have
    EdgeScene scene;
    scene.Add({{40, 10}, {60, 10}, {75, 20}, {80, 35}, {75, 50}, {60, 60}, {40, 60}, {25, 50}, {20, 35}, {25, 20}});
    CHECK(scene.Scene->NumEdges == 10 && scene.Scene->EdgeInfo[19] == 0xA0000);
    CHECK(scene.Scene->NumVertices == 20 && scene.Drawn.NumSkirtIndices == 60);
    CHECK(scene.X(18) < 20 && scene.X(13) > 80);
}

TEST(VulkanEdges, fullArraysLeaveOutWholePolygons)
{
    EdgeScene edges;
    edges.Scene->NumEdges = kVkMaxEdges - 3;
    edges.Add(SQUARE);
    CHECK(edges.Scene->NumEdges == kVkMaxEdges - 3 && edges.Scene->EdgeInfo[0] == 0 && edges.HasSkirt());
    edges.Add(TRIANGLE);
    CHECK(edges.Scene->NumEdges == kVkMaxEdges && edges.Scene->EdgeInfo[edges.First] == (3 << 16 | (kVkMaxEdges - 3)));

    // the square's own four vertices fit, its skirt's only the second time
    EdgeScene vertices;
    vertices.Scene->NumVertices = kVkMaxVertices - 7;
    vertices.Add(SQUARE);
    CHECK(vertices.Scene->NumVertices == kVkMaxVertices - 3 && vertices.Scene->NumSkirtIndices == 0 && !vertices.HasSkirt());
    vertices.Scene->NumVertices = kVkMaxVertices - 8;
    vertices.Add(SQUARE);
    CHECK(vertices.Scene->NumVertices == kVkMaxVertices && vertices.HasSkirt());

    EdgeScene indices;
    indices.Scene->NumSkirtIndices = kVkMaxSkirtIndices - 23;
    indices.Add(SQUARE);
    CHECK(indices.Scene->NumSkirtIndices == kVkMaxSkirtIndices - 23 && indices.Scene->NumVertices == 4 && !indices.HasSkirt());
    indices.Add(TRIANGLE);
    CHECK(indices.Scene->NumSkirtIndices == kVkMaxSkirtIndices - 5 && indices.Drawn.NumSkirtIndices == 18);
}

}
