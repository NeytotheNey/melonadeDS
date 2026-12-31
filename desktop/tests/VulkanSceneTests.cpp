// The core's vertices, keys and constants for the Vulkan renderer (GPU3D_Vulkan_Scene.cpp)
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <utility>

#include "GPU3D_Vulkan_Scene.h"
#include "GPU3D_Vulkan_TexScan.h"
#include "GPU3D_Vulkan_TexUpscale.h"
#include "GPU3D_Vulkan_TexelHeap.h"
#include "SceneDumpInput.h"
#include "Test.h"

namespace Tests
{

using namespace melonDS;

// ---- scene dumps: the same bytes as OpenGL made of the frame

template <class T>
static bool SameBytes(const SceneDump::Reader& dump, SceneDump::Tag tag, const T* data, u32 count)
{
    size_t dumped;
    const T* bytes = dump.Get<T>(tag, dumped);
    return dumped == count && (!count || memcmp(bytes, data, count * sizeof(T)) == 0);
}

static bool SamePolygons(const SceneDump::Reader& dump, const SceneDumpInput& input, const VkScene& scene)
{
    size_t count;
    const auto* polygons = dump.Get<SceneDump::DrawPolygon>(SceneDump::Tag_DrawPolygons, count);
    int firstTranslucent = -1;
    for (size_t i = 0; i < count && i < scene.NumPolygons; i++)
    {
        const VkScenePolygon& p = scene.Polygons[i];
        const SceneDump::DrawPolygon made = {(u32)(p.PolyData - input.Polygons.data()), p.FirstIndex, p.NumIndices, p.FirstSkirtIndex,
            p.NumSkirtIndices, p.Lines ? SceneDump::Topology_Lines : SceneDump::Topology_Triangles, p.RenderKey, p.TexWord};
        if (memcmp(&made, &polygons[i], sizeof(made)) != 0) return false;
        if (firstTranslucent < 0 && p.PolyData->Translucent) firstTranslucent = (int)i;
    }
    return count == scene.NumPolygons && firstTranslucent == scene.FirstTranslucent;
}

static bool SameView(const SceneDump::Reader& dump, const VkScene& scene)
{
    const auto& view = *dump.GetOne<SceneDump::View>(SceneDump::Tag_View);
    return view.ScreenW == scene.Width && view.ScreenH == scene.Height && view.Scale == scene.Scale && view.PosFrac == scene.PosFrac
        && (view.PosGrow != 0) == scene.PosGrow && (view.WideFrameY != 0) == scene.WideFrameY && view.FrameMargin == scene.FrameMargin
        && view.FrameTop == scene.FrameTop && view.TargetTop == scene.TargetTop;
}

static bool SameClear(const SceneDump::Draw& draw, const VkScene& scene)
{
    if (draw.Kind == SceneDump::Draw_ClearTargets)
        return !scene.ClearBitmap && memcmp(draw.ClearColor, scene.ClearColor, sizeof(scene.ClearColor)) == 0
            && memcmp(draw.ClearAttr, scene.ClearAttr, sizeof(scene.ClearAttr)) == 0 && draw.ClearDepth == scene.ClearDepth;
    return draw.Program == SceneDump::Program_ClearBitmap && scene.ClearBitmap && draw.BitmapScale == scene.Push.Scale
        && draw.BitmapOffset[0] == scene.Push.OffsetX && draw.BitmapOffset[1] == scene.Push.OffsetY
        && (s32)draw.BitmapPolyID == scene.Push.PolyID;
}

static bool SameEdgePass(const SceneDump::Draw& draw, const VkPush& push)
{
    return draw.EdgeScale == push.Scale && draw.EdgeDepthUnbias == push.DepthUnbias && draw.EdgeClearPolyID == push.PolyID
        && draw.EdgeClearDepth == push.ClearDepth;
}

// the clear plane's and the final pass's draws; the scene's are the draw list's
static bool SamePasses(const SceneDump::Reader& dump, const VkScene& scene)
{
    size_t count;
    const auto* draws = dump.Get<SceneDump::Draw>(SceneDump::Tag_Draws, count);
    bool clear = false, edge = false, fog = false;
    for (size_t i = 0; i < count; i++)
    {
        const SceneDump::Draw& draw = draws[i];
        if (draw.Pass == SceneDump::Pass_Clear)
        {
            clear = true;
            if (!SameClear(draw, scene)) return false;
        }
        else if (draw.Pass == SceneDump::Pass_Edge)
        {
            edge = true;
            if (!SameEdgePass(draw, scene.Push)) return false;
        }
        else if (draw.Pass == SceneDump::Pass_Fog)
            fog = true;
        else if (draw.Kind == SceneDump::Draw_Indexed && (draw.WBuffer != 0) != scene.WBuffer)
            return false;
    }
    return clear && edge == scene.EdgePass && fog == scene.FogPass;
}

// the parts of one dump that differ, empty when there are none
static std::string DumpDifferences(const std::string& path)
{
    SceneDump::Reader dump;
    SceneDumpInput input;
    if (!dump.Load(path)) return " " + dump.Error;
    if (!input.Load(dump)) return " not a whole scene";
    const auto scene = std::make_unique<VkScene>();
    // what the frame before this one could have left
    memset(static_cast<void*>(scene.get()), 0xA5, sizeof(VkScene));
    BuildVkScene(input.Input, *scene);

    std::string different;
    const auto part = [&different](const char* name, bool same) { if (!same) different += std::string(" ") + name; };
    part("view", SameView(dump, *scene));
    part("config", SameBytes(dump, SceneDump::Tag_GLConfig, &scene->Config, 1));
    part("passes", SamePasses(dump, *scene));
    part("polygons", SamePolygons(dump, input, *scene));
    part("vertices", SameBytes(dump, SceneDump::Tag_GLVertices, scene->Vertices, scene->NumVertices));
    part("indices", SameBytes(dump, SceneDump::Tag_GLIndices, scene->Indices, scene->NumIndices));
    part("edgeinfo", SameBytes(dump, SceneDump::Tag_GLEdgeInfo, scene->EdgeInfo, scene->EdgeMark ? scene->NumVertices : 0));
    part("edges", SameBytes(dump, SceneDump::Tag_GLEdges, scene->Edges, scene->NumEdges));
    return different;
}

// MELONADE_SCENE_DUMPS is a folder of .scn files; dumps hold game data, so there are none here and the test does nothing without it
TEST(VulkanScene, sceneDumpsAreOpenGLsBytes)
{
    const char* folder = std::getenv("MELONADE_SCENE_DUMPS");
    if (!folder) return;
    int dumps = 0;
    std::string different;
    std::error_code error;
    for (const auto& file : std::filesystem::directory_iterator(folder, error))
    {
        if (file.path().extension() != ".scn") continue;
        dumps++;
        const std::string parts = DumpDifferences(file.path().string());
        if (!parts.empty()) different += "\n    " + file.path().filename().string() + ":" + parts;
    }
    std::printf("%d scene dumps\n", dumps);
    if (!dumps || !different.empty())
        Fail(__FILE__, __LINE__, "scene dumps that differ:" + (dumps ? different : " none in the folder"));
}

// ---- hand-made scenes

static constexpr u32 OPAQUE_ATTR = 31 << 16;
static constexpr u32 HALF_ATTR = 16 << 16;

// Polygons with their own vertices, and the input that names them.
struct MadeScene
{
    std::vector<std::unique_ptr<Vertex[]>> Vertices;
    std::vector<std::unique_ptr<Polygon>> Polygons;
    std::vector<const Polygon*> List;
    u16 Toon[32] {}, Edge[8] {};
    u8 FogDensity[34] {};
    VkSceneInput Input;
    std::unique_ptr<VkScene> Scene = std::make_unique<VkScene>();

    // corners in DS pixels, also as the hi-res position
    Polygon& Add(std::initializer_list<std::pair<int, int>> corners, u32 attr)
    {
        auto polygon = std::make_unique<Polygon>();
        auto vertices = std::make_unique<Vertex[]>(corners.size());
        for (const auto& [x, y] : corners)
        {
            Vertex& vertex = vertices[polygon->NumVertices];
            vertex.FinalPosition[0] = x;
            vertex.FinalPosition[1] = y;
            vertex.HiresPosition[0] = x * 16;
            vertex.HiresPosition[1] = y * 16;
            polygon->FinalW[polygon->NumVertices] = 0x1000;
            polygon->Vertices[polygon->NumVertices++] = &vertex;
        }
        polygon->Attr = attr;
        Vertices.push_back(std::move(vertices));
        Polygons.push_back(std::move(polygon));
        List.push_back(Polygons.back().get());
        return *Polygons.back();
    }

    const VkScene& Build()
    {
        Input.Polygons = List.data();
        Input.NumPolygons = (u32)List.size();
        Input.ToonTable = Toon;
        Input.EdgeTable = Edge;
        Input.FogDensityTable = FogDensity;
        // what the frame before this one could have left
        memset(static_cast<void*>(Scene.get()), 0xA5, sizeof(VkScene));
        BuildVkScene(Input, *Scene);
        return *Scene;
    }

    // the target pixel, in 1 / (1 << PosFrac), of the first polygon's first vertex with this hi-res position
    std::pair<int, int> Position(int hiresX, int hiresY)
    {
        Vertex& vertex = *List[0]->Vertices[0];
        vertex.HiresPosition[0] = hiresX;
        vertex.HiresPosition[1] = hiresY;
        const VkScene& scene = Build();
        return {scene.Vertices[0].Position[0], scene.Vertices[0].Position[1]};
    }
};

static std::vector<int> Indices(const VkScene& scene, u32 polygon)
{
    const u16* first = &scene.Indices[scene.Polygons[polygon].FirstIndex];
    return {first, first + scene.Polygons[polygon].NumIndices};
}

TEST(VulkanScene, vertexWords)
{
    MadeScene made;
    Polygon& polygon = made.Add({{10, 20}, {30, 20}, {30, 40}}, 0x3F000000 | 13 << 16 | 0xFFFF);
    polygon.Vertices[1]->FinalColor[0] = 0x1FF;
    polygon.Vertices[1]->FinalColor[2] = 0x101;
    polygon.Vertices[1]->TexCoords[0] = -5;
    polygon.Vertices[1]->TexCoords[1] = 300;
    polygon.FinalZ[1] = 0xABCDEF;
    polygon.FinalW[1] = 0xFEDC;
    polygon.PreciseDepth = true;
    polygon.FacingView = polygon.WBuffer = true;
    polygon.TexParam = 0x12345678;
    polygon.TexPalette = 0x1ABC;
    const VkScene& scene = made.Build();
    CHECK_EQ(3, (int)scene.NumVertices);
    const VkSceneVertex expected = {{30, 20, 0xABCD, 0xFEDC}, {0xFF, 0, 0x80, 13}, {-5, 300},
        0x1F00C8F0 | 1 << 8 | 1 << 9 | 8 << 16 | 0xE0 << 16 | 0xF, 0x5678, 0x1ABC1234};
    CHECK(memcmp(&expected, &scene.Vertices[1], sizeof(expected)) == 0);
}

TEST(VulkanScene, depthTagsOnVertices)
{
    constexpr u32 all = kVkVtxAttrOtherCamera | kVkVtxAttrLight | kVkVtxAttrUi | kVkVtxAttrSunShadow;
    MadeScene made;
    // every attribute bit, none of which may look like a tag
    made.Add({{0, 0}, {8, 0}, {8, 8}}, 0xFFFFFFFF).Camera = 2;
    made.Add({{0, 0}, {8, 0}, {8, 8}}, OPAQUE_ATTR).Camera = 3;
    const auto tags = [&](u32 vertex) { return made.Scene->Vertices[vertex].Attr & all; };
    CHECK(!made.Build().DepthTags);
    CHECK(tags(0) == 0 && tags(3) == 0);
    // with depth but without a camera that positions can be rebuilt with
    made.Input.DepthWanted = true;
    CHECK(made.Build().DepthTags);
    CHECK(tags(0) == 0 && tags(3) == 0);
    made.Input.TagCamera = 2;
    made.Build();
    CHECK(tags(0) == 0 && tags(3) == kVkVtxAttrOtherCamera && tags(5) == kVkVtxAttrOtherCamera);
}

TEST(VulkanScene, polygonsAreFans)
{
    MadeScene made;
    made.Add({{0, 0}, {8, 0}, {8, 8}}, OPAQUE_ATTR);
    made.Add({{0, 0}, {8, 0}, {12, 4}, {8, 8}, {0, 8}}, OPAQUE_ATTR);
    const VkScene& scene = made.Build();
    CHECK_EQ((std::vector<int> {0, 1, 2}), Indices(scene, 0));
    CHECK_EQ((std::vector<int> {3, 4, 5, 3, 5, 6, 3, 6, 7}), Indices(scene, 1));
    CHECK_EQ(8, (int)scene.NumVertices);
    CHECK_EQ(12, (int)scene.NumIndices);
    CHECK(!scene.Polygons[1].Lines && scene.Polygons[1].NumSkirtIndices == 0 && scene.Polygons[1].FirstSkirtIndex == 12);
}

TEST(VulkanScene, linesSkipVerticesOnTheSamePixel)
{
    MadeScene made;
    made.Add({{5, 5}, {5, 5}, {9, 5}, {5, 5}}, OPAQUE_ATTR).Type = 1;
    made.Add({{1, 1}, {3, 1}}, OPAQUE_ATTR).Type = 1;
    const VkScene& scene = made.Build();
    CHECK_EQ((std::vector<int> {0, 1}), Indices(scene, 0));
    CHECK_EQ((std::vector<int> {2, 3}), Indices(scene, 1));
    CHECK_EQ(4, (int)scene.NumIndices);
    CHECK_EQ(4, (int)scene.NumVertices);
    CHECK_EQ(9, (int)scene.Vertices[1].Position[0]);
    CHECK(scene.Polygons[0].Lines && scene.Polygons[1].Lines);
}

// the corners of a square of size, in the order of its two triangles
static std::vector<std::pair<int, int>> Square(int x, int y, int size)
{
    return {{x, y}, {x + size, y}, {x + size, y + size}, {x, y + size}};
}

static std::vector<std::pair<int, int>> Corners(const VkScene& scene, u32 first)
{
    std::vector<std::pair<int, int>> corners;
    for (u32 i = first; i < first + 4; i++)
        corners.emplace_back(scene.Vertices[i].Position[0], scene.Vertices[i].Position[1]);
    return corners;
}

TEST(VulkanScene, aLineOnOnePixelIsItsSquare)
{
    MadeScene made;
    made.Add({{1, 1}, {3, 1}}, OPAQUE_ATTR).Type = 1;
    Polygon& pixel = made.Add({{7, 8}, {7, 8}, {7, 8}}, OPAQUE_ATTR);
    pixel.Type = 1;
    pixel.Vertices[0]->FinalColor[0] = 0x1FF;
    pixel.Vertices[0]->TexCoords[1] = 300;
    pixel.FinalZ[0] = 0xABCDEF;
    pixel.FinalW[0] = 0xFEDC;
    made.Add({{4, 4}, {9, 4}}, OPAQUE_ATTR).Type = 1;
    made.Input.DispCnt = 1<<5;
    made.Input.Seams = 2;
    const VkScene& scene = made.Build();
    CHECK(scene.Polygons[0].Lines && !scene.Polygons[1].Lines && scene.Polygons[2].Lines);
    CHECK_EQ((std::vector<int> {2, 3, 4, 2, 4, 5}), Indices(scene, 1));
    CHECK_EQ((std::vector<int> {6, 7}), Indices(scene, 2));
    // edge marking flags all of it, as it does a line, and it grows no skirt
    CHECK(scene.EdgeMark && scene.NumEdges == 0 && scene.NumSkirtIndices == 0);
    for (u32 i = 2; i < 6; i++)
    {
        CHECK_EQ(0, (int)scene.EdgeInfo[i]);
        VkSceneVertex vertex = scene.Vertices[i];
        std::copy_n(scene.Vertices[2].Position, 2, vertex.Position);
        CHECK(memcmp(&vertex, &scene.Vertices[2], sizeof(vertex)) == 0);
    }

    made.Input.Seams = 0;
    CHECK_EQ(Square(7, 8, 1), Corners(made.Build(), 2));
    made.Input.Scale = 5;
    CHECK_EQ(Square(35, 40, 5), Corners(made.Build(), 2));
    made.Input.Seams = 3;
    CHECK_EQ(Square(35 * 16, 40 * 16, 5 * 16), Corners(made.Build(), 2));
    // a view of 342 x 224 pixels, whose native ones are 43 columns and 16 rows in
    made.Input.Seams = 0;
    made.Input.RenderViewWidth = made.Input.TargetWidth = 342;
    made.Input.RenderViewMargin = made.Input.TargetMargin = 16;
    CHECK_EQ(Square(35, 40, 5), Corners(made.Build(), 2));
    made.Input.Scale = 1;
    CHECK_EQ(Square(7, 8, 1), Corners(made.Build(), 2));
}

TEST(VulkanScene, degeneratePolygonsOnlyPickTheDepthMode)
{
    MadeScene made;
    Polygon& first = made.Add({{0, 0}, {8, 0}, {8, 8}}, HALF_ATTR);
    first.Degenerate = first.WBuffer = first.Translucent = true;
    made.Add({{0, 0}, {8, 0}, {8, 8}}, OPAQUE_ATTR);
    made.Add({{0, 0}, {8, 0}, {8, 8}}, HALF_ATTR).Translucent = true;
    const VkScene& scene = made.Build();
    CHECK_EQ(2, (int)scene.NumPolygons);
    CHECK_EQ(1, scene.FirstTranslucent);
    CHECK(scene.Polygons[0].PolyData == made.List[1]);
    CHECK(scene.WBuffer && scene.Push.WBuffer == 1 && scene.Push.DepthUnbias == 255.0f / 16777216.0f);
    CHECK(scene.Vertices[0].Attr == 0);

    // with nothing else fog still runs, as in GL
    made.List.resize(1);
    made.Input.DispCnt = 1<<5 | 1<<7;
    made.Build();
    CHECK(scene.HasPolygons && scene.FogPass && !scene.EdgePass);
    CHECK(scene.NumPolygons == 0 && scene.NumVertices == 0 && scene.NumIndices == 0 && scene.FirstTranslucent == -1);
}

TEST(VulkanScene, renderKeys)
{
    // depth-equal, depth write and fog, polygon ID 0x2A; the alpha is each case's
    constexpr u32 attr = 0x2A000000 | 1<<14 | 1<<11 | 1<<15;
    MadeScene made;
    const auto add = [&made](u32 polyattr, bool translucent, bool shadow, bool mask)
    {
        Polygon& polygon = made.Add({{0, 0}, {8, 0}, {8, 8}}, polyattr);
        polygon.Translucent = translucent;
        polygon.IsShadow = shadow;
        polygon.IsShadowMask = mask;
    };
    add(attr | OPAQUE_ATTR, false, false, false);
    add(attr, false, false, false); // wireframe
    add(attr | HALF_ATTR, true, false, false);
    add(attr | OPAQUE_ATTR, true, false, false); // also drawn opaque
    add(attr | HALF_ATTR, true, true, false);
    add(attr | HALF_ATTR, true, false, true);
    add(HALF_ATTR, true, false, true);
    const VkScene& scene = made.Build();
    constexpr u32 keys[] = {0x2A01, 0x2A03, 0x12A07, 0x16A07, 0x22A07, 0x30001, 0x30000};
    for (u32 i = 0; i < std::size(keys); i++)
        CHECK_EQ((int)keys[i], (int)scene.Polygons[i].RenderKey);
    CHECK_EQ(2, scene.FirstTranslucent);
}

// What a texture lets a polygon's draw leave out: a discard, and with the heap everything but the color plane.
TEST(VulkanScene, shortcutsByTexture)
{
    enum Kind { Kind_Opaque, Kind_Trans, Kind_Shadow, Kind_Mask };
    enum Word { Word_Param, Word_Color, Word_ColorAlpha, Word_Records };
    constexpr u32 decal = 1 << 4, color0Clear = 1 << 29;
    struct Case
    {
        const char* Name;
        u32 Format, Flags;
        u8 Memory;  // every byte of the texture memory
        u32 Attr;
        Kind PolygonKind;
        bool WBuffer, Texturing;
        // without and with VkTextureScan
        bool NoDiscard, ScannedNoDiscard;
        Word TexWord;
        bool TexPlane;
    };
    const Case cases[] =
    {
        {"untextured", 0, 0, 0, OPAQUE_ATTR, Kind_Opaque, false, true, true, true, Word_Param, true},
        {"textures off", 1, 0, 0, OPAQUE_ATTR, Kind_Opaque, false, false, true, true, Word_Param, true},
        {"A3I5", 1, 0, 0xFF, OPAQUE_ATTR, Kind_Opaque, false, true, false, false, Word_ColorAlpha, true},
        {"A5I3", 6, 0, 0xFF, OPAQUE_ATTR, Kind_Opaque, false, true, false, false, Word_ColorAlpha, true},
        {"I2", 2, 0, 0, OPAQUE_ATTR, Kind_Opaque, false, true, true, true, Word_Color, true},
        {"I4", 3, 0, 0, OPAQUE_ATTR, Kind_Opaque, false, true, true, true, Word_Color, true},
        {"I8", 4, 0, 0, OPAQUE_ATTR, Kind_Opaque, false, true, true, true, Word_Color, true},
        {"I2 with a clear color 0", 2, color0Clear, 0, OPAQUE_ATTR, Kind_Opaque, false, true, false, false, Word_Color, true},
        {"I8 with a clear color 0", 4, color0Clear, 0, OPAQUE_ATTR, Kind_Opaque, false, true, false, false, Word_Color, true},
        {"I2 without its clear color 0", 2, color0Clear, 0x55, OPAQUE_ATTR, Kind_Opaque, false, true, false, true, Word_Color, true},
        {"I8 without its clear color 0", 4, color0Clear, 0x55, OPAQUE_ATTR, Kind_Opaque, false, true, false, true, Word_Color, true},
        {"4x4 with a clear texel", 5, 0, 0x3F, OPAQUE_ATTR, Kind_Opaque, false, true, false, false, Word_Records, false},
        {"4x4 without", 5, 0, 0x15, OPAQUE_ATTR, Kind_Opaque, false, true, false, true, Word_Records, false},
        {"clear direct colors", 7, 0, 0x7F, OPAQUE_ATTR, Kind_Opaque, false, true, false, false, Word_Records, false},
        {"direct colors", 7, 0, 0x80, OPAQUE_ATTR, Kind_Opaque, false, true, false, true, Word_Records, false},
        // it keeps the polygon's alpha, whatever the texture's is
        {"a decal", 1, 0, 0, OPAQUE_ATTR | decal, Kind_Opaque, false, true, true, true, Word_ColorAlpha, true},
        {"toon shading", 4, color0Clear, 0, OPAQUE_ATTR | 2 << 4, Kind_Opaque, false, true, false, false, Word_Color, true},
        {"alpha 0, a wireframe", 0, 0, 0, 0, Kind_Opaque, false, true, false, false, Word_Param, true},
        {"alpha 30", 0, 0, 0, 30 << 16, Kind_Opaque, false, true, false, false, Word_Param, true},
        {"translucent", 4, 0, 0, HALF_ATTR, Kind_Trans, false, true, false, false, Word_Color, true},
        {"translucent with alpha 31", 4, 0, 0, OPAQUE_ATTR, Kind_Trans, false, true, false, false, Word_Color, true},
        {"a shadow", 4, 0, 0, OPAQUE_ATTR, Kind_Shadow, false, true, false, false, Word_Color, true},
        {"a shadow mask", 4, 0, 0, OPAQUE_ATTR, Kind_Mask, false, true, false, false, Word_Param, false},
        // no pipelines of their own, but the heap all the same
        {"W-buffered", 4, 0, 0, OPAQUE_ATTR, Kind_Opaque, true, true, false, false, Word_Color, false},
        {"W-buffered and untextured", 0, 0, 0, OPAQUE_ATTR, Kind_Opaque, true, true, false, false, Word_Param, false},
    };
    constexpr u32 wordBits[] = {0, kVkTexWordHeap | kVkTexWordColor, kVkTexWordHeap | kVkTexWordColor | kVkTexWordAlpha, kVkTexWordHeap};

    const std::vector<u8> palettes(128*1024);
    for (const Case& c : cases)
    {
        MadeScene made;
        Polygon& polygon = made.Add({{0, 0}, {8, 0}, {8, 8}}, c.Attr);
        polygon.TexParam = 0x1234 | c.Format << 26 | c.Flags;
        polygon.Translucent = c.PolygonKind != Kind_Opaque;
        polygon.IsShadow = c.PolygonKind == Kind_Shadow;
        polygon.IsShadowMask = c.PolygonKind == Kind_Mask;
        polygon.WBuffer = c.WBuffer;
        made.Input.DispCnt = c.Texturing;
        const auto noDiscard = [&made] { return (made.Build().Polygons[0].RenderKey & kVkRenderKeyNoDiscard) != 0; };

        // as with both switches off
        bool ok = !noDiscard() && !(made.Scene->Polygons[0].RenderKey & kVkRenderKeyTexPlane) && made.Scene->Vertices[0].TexWord == 0x1234;
        made.Input.NoDiscard = 1;
        ok &= noDiscard() == c.NoDiscard;

        const std::vector<u8> memory(512*1024, c.Memory);
        VkTextureDirty dirty;
        dirty.Texture.SetRange(0, 1024);
        dirty.Palette.SetRange(0, 256);
        dirty.TextureChanged = dirty.PaletteChanged = true;
        const auto scan = std::make_unique<VkTextureScan>();
        scan->BeginFrame(memory.data(), dirty);
        made.Input.Scan = scan.get();
        ok &= noDiscard() == c.NoDiscard;
        made.Input.NoDiscard = 3;
        ok &= noDiscard() == c.ScannedNoDiscard;

        const auto heap = std::make_unique<VkTexelHeap>();
        heap->BeginFrame(memory.data(), palettes.data(), dirty);
        made.Input.Heap = heap.get();
        ok &= noDiscard() == c.ScannedNoDiscard;
        const u32 word = made.Scene->Vertices[0].TexWord;
        // the first block of an empty heap
        ok &= word == (c.TexWord == Word_Param ? 0x1234 : wordBits[c.TexWord]);
        ok &= ((made.Scene->Polygons[0].RenderKey & kVkRenderKeyTexPlane) != 0) == c.TexPlane;
        if (!ok)
            Fail(__FILE__, __LINE__, c.Name);
    }
}

// Which of its two draws a polygon drawn as opaque and as translucent needs.
TEST(VulkanScene, alphaClasses)
{
    enum Kind { Kind_Opaque, Kind_Trans, Kind_Shadow, Kind_Mask };
    constexpr u32 decal = 1 << 4, toon = 2 << 4;
    constexpr u8 full = VkAlphaClass_Full, partial = VkAlphaClass_Partial, both = full | partial;
    struct Case
    {
        const char* Name;
        u32 Format;
        u8 Memory;  // every byte of the texture memory
        u32 Attr;
        Kind PolygonKind;
        bool Texturing;
        u8 AlphaClass, Unscanned;
    };
    const Case cases[] =
    {
        {"A3I5, opaque texels", 1, 0xE0, OPAQUE_ATTR, Kind_Trans, true, full, both},
        {"A3I5, translucent texels", 1, 0xDF, OPAQUE_ATTR, Kind_Trans, true, partial, both},
        {"A3I5, clear texels", 1, 0x1F, OPAQUE_ATTR, Kind_Trans, true, 0, both},
        {"A5I3, opaque texels", 6, 0xF8, OPAQUE_ATTR, Kind_Trans, true, full, both},
        {"A5I3, translucent texels", 6, 0xF7, OPAQUE_ATTR, Kind_Trans, true, partial, both},
        {"A5I3, clear texels", 6, 0x07, OPAQUE_ATTR, Kind_Trans, true, 0, both},
        {"toon shading", 6, 0xF7, OPAQUE_ATTR | toon, Kind_Trans, true, partial, both},
        // these keep the polygon's alpha
        {"a decal", 1, 0, OPAQUE_ATTR | decal, Kind_Trans, true, full, full},
        {"textures off", 1, 0, OPAQUE_ATTR, Kind_Trans, false, full, full},
        {"a shadow", 1, 0, OPAQUE_ATTR | 3 << 4, Kind_Shadow, true, full, full},
        {"untextured", 0, 0, OPAQUE_ATTR, Kind_Trans, true, full, full},
        // only drawn once
        {"translucent", 1, 0xE0, HALF_ATTR, Kind_Trans, true, both, both},
        {"opaque", 1, 0xE0, OPAQUE_ATTR, Kind_Opaque, true, both, both},
        {"a shadow mask", 1, 0xE0, OPAQUE_ATTR, Kind_Mask, true, both, both},
    };
    for (const Case& c : cases)
    {
        MadeScene made;
        Polygon& polygon = made.Add({{0, 0}, {8, 0}, {8, 8}}, c.Attr);
        polygon.TexParam = 0x1234 | c.Format << 26;
        polygon.Translucent = c.PolygonKind != Kind_Opaque;
        polygon.IsShadow = c.PolygonKind == Kind_Shadow;
        polygon.IsShadowMask = c.PolygonKind == Kind_Mask;
        made.Input.DispCnt = c.Texturing;
        const auto alphaClass = [&made](int transSkip)
        {
            made.Input.TransSkip = transSkip;
            return made.Build().Polygons[0].AlphaClass;
        };
        bool ok = alphaClass(2) == c.Unscanned;

        const std::vector<u8> memory(512*1024, c.Memory);
        VkTextureDirty dirty;
        dirty.Texture.SetRange(0, 1024);
        dirty.TextureChanged = true;
        const auto scan = std::make_unique<VkTextureScan>();
        scan->BeginFrame(memory.data(), dirty);
        made.Input.Scan = scan.get();
        ok &= alphaClass(2) == c.AlphaClass && !made.Scene->SkipRedrawn;
        ok &= alphaClass(1) == both && made.Scene->SkipRedrawn;
        if (!ok)
            Fail(__FILE__, __LINE__, c.Name);
    }
}

// Upscaled textures have draws of their own, but the ones that stay at their own size and shadow masks, which have none.
TEST(VulkanScene, upscaledTextures)
{
    constexpr u32 large = 7 << 20 | 6 << 23, a3i5 = 1 << 26, i8 = 4 << 26, a5i3 = 6 << 26;
    // solid texels only
    const std::vector<u8> memory(512*1024, 0xFF), palettes(128*1024);
    VkTextureDirty dirty;
    dirty.Texture.SetRange(0, 1024);
    dirty.Palette.SetRange(0, 256);
    dirty.TextureChanged = dirty.PaletteChanged = true;

    MadeScene made;
    made.Input.DispCnt = 1;
    made.Input.TransSkip = 2;
    for (u32 param : {0u, i8, a3i5, a5i3, i8 | large, i8})
    {
        Polygon& polygon = made.Add({{0, 0}, {8, 0}, {8, 8}}, OPAQUE_ATTR);
        polygon.TexParam = param | 0x1200;
        polygon.Translucent = param == a3i5 || param == a5i3;
    }
    made.Polygons.back()->IsShadowMask = true;
    const auto scan = std::make_unique<VkTextureScan>();
    scan->BeginFrame(memory.data(), dirty);
    const auto heap = std::make_unique<VkTexelHeap>();
    heap->BeginFrame(memory.data(), palettes.data(), dirty);
    VkUpscaledTextures upscaled(TexUpscale_xBRZ);
    upscaled.BeginFrame(memory.data(), palettes.data(), dirty, 0);
    made.Input.Scan = scan.get();
    made.Input.Heap = heap.get();
    made.Input.Upscaled = &upscaled;
    const VkScene& scene = made.Build();

    constexpr u8 full = VkAlphaClass_Full, both = VkAlphaClass_Full | VkAlphaClass_Partial;
    const struct { bool Upscaled; u32 TexWord; u8 AlphaClass; } want[] =
    {
        // each of the smallest textures has a tile, and between solid and clear texels there can be partial ones
        {true, 0x1200, both}, {true, 0, both}, {true, 1, both}, {true, 2, both},
        // the shader decodes it, as it is too large for the heap too
        {false, 0x1200, both}, {false, 0x1200, both},
    };
    CHECK_EQ(full, (int)scan->AlphaClass(a3i5 | 0x1200));
    for (u32 i = 0; i < std::size(want); i++)
    {
        const VkScenePolygon& polygon = scene.Polygons[i];
        CHECK_EQ(want[i].Upscaled, (polygon.RenderKey & kVkRenderKeyTexUpscaled) != 0);
        CHECK(!(polygon.RenderKey & kVkRenderKeyTexPlane));
        CHECK_EQ((int)want[i].TexWord, (int)polygon.TexWord);
        CHECK_EQ((int)want[i].AlphaClass, (int)polygon.AlphaClass);
    }
}

TEST(VulkanScene, positionsAtAScale)
{
    MadeScene made;
    made.Add({{2, 3}, {8, 0}, {8, 8}}, OPAQUE_ATTR);
    // at 1x the DS's own pixel, whatever the hi-res position says
    CHECK_EQ(std::pair(2, 3), made.Position(47, 63));
    made.Input.Scale = 3;
    CHECK_EQ(std::pair(6, 9), made.Position(35, 48));
    CHECK_EQ(576, made.Scene->Height);
    made.Input.Seams = 1;
    CHECK_EQ(std::pair(105, 144), made.Position(35, 48));
    CHECK(made.Scene->PosFrac == 4 && made.Scene->Config.PosScale == 1.0f / 16);
    // skirts alone: the fraction bits are there, but the positions are still whole target pixels
    made.Input.Seams = 2;
    CHECK_EQ(std::pair(96, 144), made.Position(35, 48));
    CHECK(made.Scene->PosGrow);
    // less than 4 fraction bits round
    made.Input.Seams = 1;
    made.Input.Scale = 16;
    CHECK_EQ(std::pair(280, 384), made.Position(35, 48));
    CHECK_EQ(3, made.Scene->PosFrac);
    // what doesn't fit ends at the last position
    made.Input.Scale = 1;
    made.List[0]->Vertices[0]->FinalPosition[0] = -1;
    CHECK_EQ(std::pair(0xFFFF, 48), made.Position(0, 0));
}

TEST(VulkanScene, positionsInAWideViewWithMarginAndShift)
{
    MadeScene made;
    made.Add({{2, 3}, {8, 0}, {8, 8}}, OPAQUE_ATTR);
    made.Input.Scale = 2;
    made.Input.RenderViewWidth = 342;
    made.Input.RenderViewMargin = 16;
    made.Input.RenderViewShiftX = 2;
    made.Input.RenderViewShiftY = 1;
    made.Input.TargetWidth = 460;
    made.Input.TargetMargin = 32;
    made.Input.TargetShiftX = 8;
    made.Input.TargetShiftY = -4;
    // 65 columns and 11 rows of the target are before the polygons' first
    CHECK_EQ(std::pair(150, 62), made.Position(160, 320));
    CHECK_EQ(std::pair(0, 0), made.Position(-2000, -177));
    const VkScene& scene = *made.Scene;
    CHECK(scene.Width == 920 && scene.Height == 512);
    CHECK(scene.WideFrameY && scene.FrameMargin == 16 && scene.FrameTop == 17 && scene.TargetTop == 28);

    made.Input.Scale = 8;
    made.Input.Seams = 1;
    CHECK_EQ(std::pair(600 * 4, 248 * 4), made.Position(160, 320));
    CHECK_EQ(2, scene.PosFrac);

    // a native target can still get polygons of a wide view, at 1x from the hi-res position too
    made.Input.TargetWidth = 256;
    made.Input.TargetMargin = made.Input.TargetShiftX = made.Input.TargetShiftY = made.Input.Seams = 0;
    made.Input.Scale = 1;
    CHECK_EQ(std::pair(15, 3), made.Position(60 * 16, 20 * 16));
}

TEST(VulkanScene, edgeAndFogPasses)
{
    MadeScene made;
    Polygon& polygon = made.Add({{0, 0}, {8, 0}, {8, 8}}, OPAQUE_ATTR);
    const VkScene& scene = made.Build();
    CHECK(!scene.EdgeMark && !scene.EdgePass && !scene.FogPass);
    made.Input.DispCnt = 1<<5 | 1<<7;
    made.Build();
    CHECK(scene.EdgeMark && scene.EdgePass && scene.FogPass);
    // a translucent polygon with alpha 31 is drawn opaque too, one with less can't set the flag
    polygon.Translucent = true;
    made.Build();
    CHECK(scene.EdgeMark);
    polygon.Attr = HALF_ATTR;
    made.Build();
    CHECK(!scene.EdgeMark && !scene.EdgePass);
    made.Input.EdgeSkip = false;
    made.Build();
    CHECK(!scene.EdgeMark && scene.EdgePass);
    polygon.Attr = OPAQUE_ATTR;
    polygon.IsShadowMask = true;
    made.Input.EdgeSkip = true;
    made.Build();
    CHECK(!scene.EdgeMark);
}

TEST(VulkanScene, emptySceneIsTheClearPlane)
{
    MadeScene made;
    made.Input.DispCnt = 1<<5 | 1<<7 | 1<<14;
    made.Input.ClearAttr1 = 0x3F000000 | 31 << 16 | 1<<15 | 31;
    made.Input.ClearAttr2 = 0x0205FFFF;
    made.Input.TargetWidth = 276;
    made.Input.TargetMargin = 4;
    made.Input.FogColor = 5 << 16 | 31 << 10 | 10;
    made.FogDensity[33] = 127;
    const VkScene& scene = made.Build();
    CHECK(!scene.HasPolygons && !scene.WBuffer && !scene.EdgeMark && !scene.EdgePass && !scene.FogPass);
    CHECK(scene.ClearBitmap && !scene.Clear0 && scene.FirstTranslucent == -1);
    CHECK(scene.NumPolygons == 0 && scene.NumVertices == 0 && scene.NumEdges == 0 && scene.NumIndices == 0 && scene.NumSkirtIndices == 0);
    CHECK(scene.ClearColor[0] == 0 && scene.ClearColor[1] == 0 && scene.ClearColor[2] == 1 && scene.ClearColor[3] == 1);
    CHECK(scene.ClearAttr[0] == 1 && scene.ClearAttr[1] == 0 && scene.ClearAttr[2] == 1 && scene.ClearAttr[3] == 0);
    CHECK(scene.ClearDepth == 16777215.0f / 16777216.0f);
    // the bitmap's scroll of 5 and 2, 10 columns and 4 rows into the target
    CHECK(scene.Push.OffsetX == 251 && scene.Push.OffsetY == 254 && scene.Push.PolyID == 63 && scene.Push.DepthBias == 0);
    CHECK(scene.Config.FogColor[0] == (float)(10 / 31.0) && scene.Config.FogColor[2] == 1 && scene.Config.FogColor[3] == (float)(5 / 31.0));
    CHECK(scene.Config.FogDensity[33][0] == 1 && scene.Config.FogDensity[33][1] == 0 && scene.Config.PosScale == 1);

    made.Input.ClearAttr1 = 0;
    made.Build();
    CHECK(scene.Clear0);
}

// every index is of a vertex, and the polygons' ranges follow each other
static bool InBounds(const VkScene& scene)
{
    u32 next = 0;
    for (u32 i = 0; i < scene.NumPolygons; i++)
    {
        if (scene.Polygons[i].FirstIndex != next) return false;
        next += scene.Polygons[i].NumIndices;
    }
    return scene.NumVertices <= kVkMaxVertices && scene.NumEdges <= kVkMaxEdges && scene.NumIndices <= kVkMaxIndices
        && next + scene.NumSkirtIndices == scene.NumIndices
        && std::all_of(scene.Indices, scene.Indices + scene.NumIndices, [&scene](u16 index) { return index < scene.NumVertices; });
}

TEST(VulkanScene, theMostPolygonsAndCornersFit)
{
    MadeScene made;
    const Polygon& polygon = made.Add({{4, 0}, {8, 0}, {12, 2}, {14, 5}, {14, 9}, {12, 12}, {8, 14}, {4, 14}, {1, 10}, {1, 4}}, OPAQUE_ATTR);
    // one too many
    made.List.assign(PolygonRAMSize + 1, &polygon);
    made.Input.DispCnt = 1<<5;
    const VkScene& scene = made.Build();
    CHECK_EQ((int)PolygonRAMSize, (int)scene.NumPolygons);
    CHECK_EQ((int)kVkMaxVertices, (int)scene.NumVertices);
    CHECK_EQ((int)PolygonRAMSize * 24, (int)scene.NumIndices);
    CHECK(InBounds(scene));
}

// a damaged savestate can hold any count
TEST(VulkanScene, moreCornersThanAPolygonHoldsAreLeftOut)
{
    MadeScene made;
    const std::initializer_list<std::pair<int, int>> corners = {{4, 0}, {8, 0}, {12, 2}, {14, 5}, {14, 9}, {12, 12}, {8, 14}, {4, 14}, {1, 10}, {1, 4}};
    Polygon& polygon = made.Add(corners, OPAQUE_ATTR);
    made.Add({{0, 0}, {8, 0}, {8, 8}}, OPAQUE_ATTR);
    made.Input.DispCnt = 1<<5;
    made.Input.Seams = 3;
    for (u32 count : {11u, 0x7FFFFFFFu, 0xFFFFFFFFu})
    {
        polygon.NumVertices = count;
        polygon.Type = 0;
        const VkScene& scene = made.Build();
        CHECK(InBounds(scene));
        CHECK_EQ(24, (int)scene.Polygons[0].NumIndices);
        CHECK_EQ(3, (int)scene.Polygons[1].NumIndices);
        polygon.Type = 1;
        made.Build();
        CHECK(InBounds(scene));
        CHECK_EQ(2, (int)scene.Polygons[0].NumIndices);
    }
}

TEST(VulkanScene, polygonsWithoutRoomDrawNothing)
{
    MadeScene made;
    const Polygon& polygon = made.Add({{4, 0}, {8, 0}, {12, 4}, {12, 6}, {8, 8}, {4, 8}, {0, 4}}, OPAQUE_ATTR);
    made.List.assign(PolygonRAMSize, &polygon);
    made.Input.DispCnt = 1<<5;
    made.Input.Seams = 3;
    const VkScene& scene = made.Build();
    CHECK(InBounds(scene));
    // with 7 corners each, the first skirts take the last polygons' room
    bool full = false;
    for (u32 i = 0; i < scene.NumPolygons; i++)
    {
        full |= scene.Polygons[i].NumIndices == 0;
        CHECK_EQ(full ? 0 : 15, (int)scene.Polygons[i].NumIndices);
    }
    CHECK_EQ(scene.NumSkirtIndices != 0, full);
    CHECK(!full || scene.NumVertices + 7 > kVkMaxVertices);
}

TEST(VulkanScene, aLineOnOnePixelWithoutRoomDrawsNothing)
{
    MadeScene made;
    const Polygon& polygon = made.Add({{4, 0}, {8, 0}, {12, 4}, {12, 6}, {8, 8}, {4, 8}, {0, 4}}, OPAQUE_ATTR);
    Polygon& pixel = made.Add({{7, 8}, {7, 8}, {7, 8}}, OPAQUE_ATTR);
    pixel.Type = 1;
    // as many skirts as fit, then polygons without one, 7 vertices each, which leave room for 3
    constexpr u32 skirts = kVkMaxSkirtIndices / (7 * 6);
    constexpr u32 count = kVkMaxVertices / 7 - skirts;
    static_assert(kVkMaxVertices % 7 == 3 && count < PolygonRAMSize);
    made.List.assign(count, &polygon);
    made.List.push_back(&pixel);
    made.Input.Seams = 3;
    const VkScene& scene = made.Build();
    CHECK_EQ((int)kVkMaxVertices - 3, (int)scene.NumVertices);
    CHECK_EQ(0, (int)scene.Polygons[count].NumIndices);
}

}
