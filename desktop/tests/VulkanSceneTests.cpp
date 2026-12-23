// The core's vertices, keys and constants for the Vulkan renderer (GPU3D_Vulkan_Scene.cpp)
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>

#include "GPU3D_Vulkan_Scene.h"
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

}
