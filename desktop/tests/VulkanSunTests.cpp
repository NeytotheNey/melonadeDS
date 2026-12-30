// The core's sun shadows for the Vulkan renderer (GPU3D_Vulkan_Sun.cpp); vktest compares them with OpenGL's own (gpu/SunTests.cpp)
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

#include "GPU3D_Vulkan_Scene.h"
#include "Test.h"

namespace Tests
{

using namespace melonDS;

namespace
{

constexpr u32 kOpaque = 31 << 16;
constexpr u32 kDepthWrite = 1 << 11;

struct Point
{
    double X, Y, Z;
};

// Polygons in view space under two equal cameras, the scene's (0) and the characters' (1): w is -z, the screen is as wide as w each way,
// and clip z is w - 2.
struct SunScene
{
    std::vector<std::unique_ptr<Vertex[]>> Vertices;
    std::vector<std::unique_ptr<Polygon>> Polygons;
    std::vector<const Polygon*> List;
    std::vector<u8> Texture = std::vector<u8>(512*1024);
    u16 Toon[32] {}, Edge[8] {};
    u8 FogDensity[34] {};
    // from behind the camera, 45 degrees up, so a shadow is as long as its caster is high, and points away
    SunShadows Sun {true, {0, 1, 1}, {0, 1, 0}};
    GPU3D::SceneCamera Camera;
    GPU3D::CameraTable Cameras;
    VkSceneInput Input;
    std::unique_ptr<VkScene> Scene = std::make_unique<VkScene>();

    SunScene()
    {
        Camera.Proj[0] = Camera.Proj[5] = 4096;
        Camera.Proj[10] = Camera.Proj[11] = -4096;
        Camera.Proj[14] = -8192;
        Camera.Viewport[4] = 256;
        Camera.Viewport[5] = 192;
        Camera.Index = 0;
        Camera.Valid = true;
        Cameras.Count = 2;
        for (GPU3D::CameraCount& camera : Cameras.Cameras)
        {
            std::copy_n(Camera.Proj, 16, camera.Proj);
            std::copy_n(Camera.Viewport, 6, camera.Viewport);
        }
        Input.DepthWanted = true;
        Input.TagCamera = 0;
        Input.Sun = &Sun;
        Input.Camera = &Camera;
        Input.Cameras = &Cameras;
        Input.TextureMemory = Texture.data();
        Input.ToonTable = Toon;
        Input.EdgeTable = Edge;
        Input.FogDensityTable = FogDensity;
    }

    Polygon& Add(const std::vector<Point>& corners, u32 attr = kOpaque)
    {
        auto polygon = std::make_unique<Polygon>();
        auto vertices = std::make_unique<Vertex[]>(corners.size());
        for (const Point& p : corners)
        {
            Vertex& vertex = vertices[polygon->NumVertices];
            vertex.Position[0] = (s32)std::lround(p.X * 4096);
            vertex.Position[1] = (s32)std::lround(p.Y * 4096);
            vertex.Position[2] = (s32)std::lround((-p.Z - 2) * 4096);
            vertex.Position[3] = (s32)std::lround(-p.Z * 4096);
            polygon->FinalW[polygon->NumVertices] = 0x1000;
            polygon->Vertices[polygon->NumVertices++] = &vertex;
        }
        polygon->Attr = attr;
        polygon->Camera = 1;
        Vertices.push_back(std::move(vertices));
        Polygons.push_back(std::move(polygon));
        List.push_back(Polygons.back().get());
        return *Polygons.back();
    }

    // 2 wide and 2 high, 8 away, with its feet 2 below the camera
    Polygon& AddSprite(u32 attr = kOpaque) { return Add({{-1, -2, -8}, {1, -2, -8}, {1, 0, -8}, {-1, 0, -8}}, attr); }

    const VkScene& Build()
    {
        Input.Polygons = List.data();
        Input.NumPolygons = (u32)List.size();
        // what the frame before this one could have left
        memset(static_cast<void*>(Scene.get()), 0xA5, sizeof(VkScene));
        BuildVkScene(Input, *Scene);
        return *Scene;
    }
};

bool VertexIs(const VkSceneVertex& vertex, int x, int y, double depth, int w)
{
    u32 z, attr;
    VkPackDepth((u32)std::lround(depth * 8388608.0 + 0x7FFE00), true, z, attr);
    return vertex.Position[0] == x && vertex.Position[1] == y && vertex.Position[2] == z && vertex.Position[3] == w
        && (vertex.Attr & 0x00FF000F) == attr;
}

// Whether the scene of one sprite, changed, has no shadow and nothing else either.
bool HasNone(const std::function<void(SunScene&, Polygon&)>& change)
{
    SunScene made;
    change(made, made.AddSprite());
    const VkScene& scene = made.Build();
    return scene.NumSunDraws == 0 && scene.NumVertices <= 4 && scene.NumIndices <= 6;
}

}

TEST(VulkanSun, aSpritesShadowLiesOnTheGround)
{
    SunScene made;
    Polygon& sprite = made.AddSprite(0x3F000000 | kOpaque | 0xFFFF);
    sprite.FacingView = true;
    sprite.TexParam = 0x00120345;
    sprite.TexPalette = 0x1ABC;
    sprite.Vertices[0]->FinalColor[1] = 0x1FF;
    sprite.Vertices[2]->TexCoords[0] = -5;
    sprite.Vertices[2]->TexCoords[1] = 300;
    const VkScene& scene = made.Build();
    CHECK_EQ(8, (int)scene.NumVertices);
    CHECK_EQ(12, (int)scene.NumIndices);
    // the feet stay, and the top is 2 further away at their height
    CHECK(VertexIs(scene.Vertices[4], 112, 120, 6 / 8.0, 52428));
    CHECK(VertexIs(scene.Vertices[5], 144, 120, 6 / 8.0, 52428));
    CHECK(VertexIs(scene.Vertices[6], 140, 115, 8 / 10.0, 65535));
    CHECK(VertexIs(scene.Vertices[7], 115, 115, 8 / 10.0, 65535));
    const u16 fan[6] = {4, 5, 6, 4, 6, 7};
    CHECK(std::equal(fan, fan + 6, &scene.Indices[6]));
    CHECK_EQ(1, (int)scene.NumSunDraws);
    CHECK(scene.SunDraws[0].FirstIndex == 6 && scene.SunDraws[0].NumIndices == 6 && scene.SunDraws[0].Mode == VkRenderMode_Opaque);
    const VkSceneVertex& vertex = scene.Vertices[6];
    CHECK((vertex.Attr & 0x1F00FFF0) == (0x1F00C8F0 | 1 << 8 | kVkVtxAttrSunShadow));
    CHECK(vertex.Color[0] == 0 && vertex.Color[1] == 0xFF && vertex.Color[2] == 0 && vertex.Color[3] == 31);
    CHECK(vertex.TexCoord[0] == -5 && vertex.TexCoord[1] == 300);
    CHECK(vertex.TexWord == 0x0345 && vertex.TexAttr == 0x1ABC0012);
}

TEST(VulkanSun, itTurnsAboutTheLowestRowThatShows)
{
    SunScene made;
    Polygon& sprite = made.AddSprite();
    // 8 x 8 texels of a byte each, whose color 0 is see-through; the lowest two rows are empty
    sprite.TexParam = 4 << 26 | 1 << 29;
    std::fill_n(made.Texture.begin(), 6 * 8, (u8)1);
    const s16 coords[4][2] = {{0, 128}, {128, 128}, {128, 0}, {0, 0}};
    for (int i = 0; i < 4; i++)
        std::copy_n(coords[i], 2, sprite.Vertices[i]->TexCoords);
    made.Input.DispCnt = 1;
    const VkScene& scene = made.Build();
    // the ground is half a unit higher: the bottom edge comes nearer by as much, and the top's shadow is 1.5 long
    CHECK_EQ(8, (int)scene.NumVertices);
    CHECK(VertexIs(scene.Vertices[4], 110, 115, 5.5 / 7.5, (int)std::lround(7.5 / 9.5 * 65535)));
    CHECK(VertexIs(scene.Vertices[7], 114, 111, 7.5 / 9.5, 65535));
}

TEST(VulkanSun, clipsAtTheNearPlane)
{
    SunScene made;
    // the sun is in front, so the shadow of this pole ends 2 behind the camera
    made.Sun.Direction = {0, 1, -1};
    made.Add({{-0.125, -0.125, -8}, {0.125, -0.125, -8}, {0.125, 9.875, -8}, {-0.125, 9.875, -8}});
    const VkScene& scene = made.Build();
    CHECK_EQ(8, (int)scene.NumVertices);
    // cut at a w of 0.25, where the depth is past the near end
    const double nearest = -0x7FFE00 / 8388608.0;
    CHECK(VertexIs(scene.Vertices[4], 64, 144, nearest, 2048));
    CHECK(VertexIs(scene.Vertices[5], 126, 97, 6 / 8.0, 65535));
    CHECK(VertexIs(scene.Vertices[6], 130, 97, 6 / 8.0, 65535));
    CHECK(VertexIs(scene.Vertices[7], 192, 144, nearest, 2048));
}

TEST(VulkanSun, clipsAtTheTargetsSides)
{
    SunScene made;
    // from 6 left of the camera to 9, where the screen ends at 8, but at 10 for the top's shadow
    Polygon& polygon = made.Add({{-9, -2, -8}, {-6, -2, -8}, {-6, 0, -8}, {-9, 0, -8}});
    const VkScene& scene = made.Build();
    CHECK_EQ(4 + 5, (int)scene.NumVertices);
    CHECK_EQ(0, (int)scene.Vertices[4].Position[0]);
    CHECK_EQ(0, (int)scene.Vertices[5].Position[0]);
    // a wide view, whose clip x is squeezed, shows all of it, 64 columns further right
    made.Input.TargetWidth = made.Input.RenderViewWidth = 384;
    for (u32 i = 0; i < polygon.NumVertices; i++)
        polygon.Vertices[i]->Position[0] = polygon.Vertices[i]->Position[0] * 256 / 384;
    made.Build();
    CHECK_EQ(4 + 4, (int)scene.NumVertices);
    CHECK(VertexIs(scene.Vertices[4], 48, 120, 6 / 8.0, 52428));
}

TEST(VulkanSun, whatCastsNone)
{
    CHECK(!HasNone([](SunScene&, Polygon&) {}));
    CHECK(HasNone([](SunScene& s, Polygon&) { s.Sun.On = false; }));
    CHECK(HasNone([](SunScene& s, Polygon&) { s.Input.Sun = nullptr; }));
    CHECK(HasNone([](SunScene& s, Polygon&) { s.Input.DepthWanted = false; }));
    // a W-buffered scene has no camera, and so has one that is mostly flat
    CHECK(HasNone([](SunScene& s, Polygon& p) { p.WBuffer = true; s.Input.TagCamera = GPU3D::NoSceneCamera; }));
    // the scene's own polygons, and ones without a camera
    CHECK(HasNone([](SunScene&, Polygon& p) { p.Camera = 0; }));
    CHECK(HasNone([](SunScene&, Polygon& p) { p.Camera = GPU3D::NoSceneCamera; }));
    // a camera without perspective, another viewport, or none the matrix can be undone for
    CHECK(HasNone([](SunScene& s, Polygon&) { s.Cameras.Cameras[1].Proj[11] = 0; }));
    CHECK(HasNone([](SunScene& s, Polygon&) { s.Cameras.Cameras[1].Viewport[4] = 128; }));
    CHECK(HasNone([](SunScene& s, Polygon&) { s.Cameras.Cameras[1].Proj[0] = 0; }));
    CHECK(HasNone([](SunScene&, Polygon& p) { p.IsShadowMask = true; }));
    CHECK(HasNone([](SunScene&, Polygon& p) { p.IsShadow = true; }));
    CHECK(HasNone([](SunScene&, Polygon& p) { p.Type = 1; }));
    CHECK(HasNone([](SunScene&, Polygon& p) { p.Vertices[2]->Position[3] = 0; }));
    // a sun at the horizon, below it, or of no length
    CHECK(HasNone([](SunScene& s, Polygon&) { s.Sun.Direction = {0, 0.01f, 1}; }));
    CHECK(HasNone([](SunScene& s, Polygon&) { s.Sun.Direction = {0, -1, 1}; }));
    CHECK(HasNone([](SunScene& s, Polygon&) { s.Sun.Up = {}; }));
}

TEST(VulkanSun, onlyTheFlagsTellAPolygonThatFacesAway)
{
    SunScene made;
    made.AddSprite().FacingView = true;
    made.AddSprite().FacingView = false;
    const VkScene& scene = made.Build();
    CHECK_EQ(16, (int)scene.NumVertices);
    CHECK((scene.Vertices[8].Attr ^ scene.Vertices[12].Attr) == 1 << 8);
    CHECK(memcmp(scene.Vertices[8].Position, scene.Vertices[12].Position, sizeof(scene.Vertices[8].Position)) == 0);
}

TEST(VulkanSun, drawsLikeThePolygonsThemselves)
{
    SunScene made;
    const auto translucent = [&](u32 attr) { made.AddSprite(attr).Translucent = true; };
    made.AddSprite();
    made.AddSprite();
    translucent(16 << 16);                 // writes no depth, so it has no shadow
    translucent(16 << 16 | kDepthWrite);
    translucent(kOpaque | kDepthWrite);    // both
    translucent(kOpaque);                  // only its opaque pixels
    const VkScene& scene = made.Build();
    const u32 first = 6 * 6;
    const VkSunDraw expected[] = {{first, 12, VkRenderMode_Opaque}, {first + 18, 12, VkRenderMode_Opaque},
        {first + 12, 12, VkRenderMode_Translucent}};
    CHECK_EQ(3, (int)scene.NumSunDraws);
    CHECK(memcmp(expected, scene.SunDraws, sizeof(expected)) == 0);
}

TEST(VulkanSun, shadowsWithoutRoomAreLeftOut)
{
    SunScene made;
    std::vector<Point> corners;
    for (int i = 0; i < 10; i++)
        corners.push_back({std::cos(i * 0.6283), std::sin(i * 0.6283) - 1, -8});
    for (u32 i = 0; i < PolygonRAMSize - 1; i++)
        made.Add(corners);
    // a small one at the end still fits
    made.Add({{-1, -2, -8}, {1, -2, -8}, {1, 0, -8}});
    const VkScene& scene = made.Build();
    const u32 room = kVkMaxVertices - ((PolygonRAMSize - 1) * 10 + 3), whole = room / 10, last = room % 10 >= 3 ? 3 : 0;
    CHECK_EQ((int)(kVkMaxVertices - room % 10 + last), (int)scene.NumVertices);
    CHECK_EQ((int)(((PolygonRAMSize - 1 + whole) * 8 + 1 + (last ? 1 : 0)) * 3), (int)scene.NumIndices);
    CHECK_EQ(1, (int)scene.NumSunDraws);
    CHECK_EQ((int)scene.NumIndices, (int)(scene.SunDraws[0].FirstIndex + scene.SunDraws[0].NumIndices));
}

TEST(VulkanSun, comesAfterTheSkirts)
{
    SunScene made;
    Polygon& sprite = made.AddSprite();
    const int corners[4][2] = {{10, 40}, {40, 40}, {40, 10}, {10, 10}};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 2; j++)
            sprite.Vertices[i]->HiresPosition[j] = (sprite.Vertices[i]->FinalPosition[j] = corners[i][j]) * 16;
    made.Input.Seams = 3;
    made.Input.Scale = 4;
    const VkScene& scene = made.Build();
    CHECK(scene.NumSkirtIndices > 0);
    CHECK_EQ((int)(6 + scene.NumSkirtIndices), (int)scene.SunDraws[0].FirstIndex);
    // the bottom left corner in fractions of a pixel at 4x
    const VkSceneVertex& vertex = scene.Vertices[scene.NumVertices - 4];
    CHECK_EQ(112 * 4 << scene.PosFrac, (int)vertex.Position[0]);
    CHECK_EQ(120 * 4 << scene.PosFrac, (int)vertex.Position[1]);
}

}
