// The core's Vulkan draw list (GPU3D_Vulkan_DrawList.cpp) against OpenGL's passes: hand-made scenes, random ones and scene dumps
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <random>
#include <set>

#include "GPU3D_Vulkan_DrawList.h"
#include "GPU3D_Vulkan_Scene.h"
#include "SceneDumpInput.h"
#include "Test.h"

namespace Tests
{

using namespace melonDS;

// ---- a draw as the GL state it needs

struct GLState
{
    u32 Program = VkProgram_Scene, WBuffer = 0, Mode = 0, EdgeMark = 0;
    bool Lines = false;
    u32 First = 0, Count = 0;
    float DepthBias = 0;
    u32 DepthFunc = 0, DepthMask = 0;
    u32 StencilFunc = 0, StencilRef = 0, StencilRead = 0, Fail = 0, DepthFail = 0, Pass = 0, StencilWrite = 0;
    u32 Blend = 0, SrcColor = 0, DstColor = 0, SrcAlpha = 0, DstAlpha = 0, AlphaOp = 0;
    u32 ColorMask = 0, AttrMask = 0;
    int Top = 0, Bottom = 0;
};

static const char* CompareName(u32 compare)
{
    static const char* const NAMES[] = {"NEVER", "LESS", "EQUAL", "LEQUAL", "GREATER", "NOTEQUAL", "GEQUAL", "ALWAYS"};
    return NAMES[compare & 7];
}

static const char* StencilOpName(u32 op)
{
    static const char* const NAMES[] = {"KEEP", "ZERO", "REPLACE", "INCR", "DECR", "INVERT", "INCR_WRAP", "DECR_WRAP"};
    return NAMES[op & 7];
}

// program, first index + count, depth bias and rows; depth; stencil func ref/read, ops >write; blending; write masks
static std::string Describe(const GLState& s)
{
    static const char* const PROGRAMS[] = {"scene", "bitmap", "clear", "edge", "fog", "resolve", "?", "?"};
    static const char* const MODES[] = {"opaque", "trans", "mask", "?"};
    char draw[96], state[128], blend[64] = "replace", masks[32];
    if (s.Program == VkProgram_Scene)
        std::snprintf(draw, sizeof(draw), "%s%s%s%s %u+%u bias %g", MODES[s.Mode & 3], s.WBuffer ? " W" : "", s.EdgeMark ? " edge" : "",
            s.Lines ? " lines" : "", s.First, s.Count, s.DepthBias);
    else
        std::snprintf(draw, sizeof(draw), "%s", PROGRAMS[s.Program & 7]);
    std::snprintf(state, sizeof(state), " rows %d-%d; %s%s; %s %02X/%02X %s %s %s >%02X; ", s.Top, s.Bottom, CompareName(s.DepthFunc),
        s.DepthMask ? " write" : "", CompareName(s.StencilFunc), s.StencilRef, s.StencilRead, StencilOpName(s.Fail),
        StencilOpName(s.DepthFail), StencilOpName(s.Pass), s.StencilWrite);
    if (s.Blend)
        std::snprintf(blend, sizeof(blend), "blend %u %u %u %u op %u", s.SrcColor, s.DstColor, s.SrcAlpha, s.DstAlpha, s.AlphaOp);
    std::snprintf(masks, sizeof(masks), "; color %X attr %X", s.ColorMask, s.AttrMask);
    return std::string(draw) + state + blend + masks;
}

static GLState StateOf(const VkDraw& draw)
{
    const VkPipelineKey& key = draw.Key;
    const VkStencilState& stencil = kVkStencilStates[key.Stencil];
    const VkBlendState& blend = kVkBlendStates[key.Blend];
    GLState s;
    s.Program = key.Program; s.WBuffer = key.WBuffer; s.Mode = key.Mode; s.EdgeMark = key.EdgeMark;
    s.Lines = key.Lines;
    s.First = draw.FirstIndex; s.Count = draw.IndexCount;
    s.DepthBias = draw.DepthBias;
    s.DepthFunc = key.DepthCompare; s.DepthMask = key.DepthWrite;
    s.StencilFunc = stencil.Compare; s.StencilRef = draw.StencilRef; s.StencilRead = draw.StencilReadMask;
    s.Fail = stencil.Fail; s.DepthFail = stencil.DepthFail; s.Pass = stencil.Pass; s.StencilWrite = draw.StencilWriteMask;
    s.Blend = key.Blend != VkBlend_Off;
    s.SrcColor = blend.SrcColor; s.DstColor = blend.DstColor;
    s.SrcAlpha = blend.SrcAlpha; s.DstAlpha = blend.DstAlpha; s.AlphaOp = blend.AlphaOp;
    s.ColorMask = key.ColorWrite ? 0xF : 0; s.AttrMask = key.AttrMask;
    s.Top = draw.RowTop; s.Bottom = draw.RowBottom;
    return s;
}

static const VkDrawList& BuildList(const VkScene& scene)
{
    static VkDrawList list;
    BuildVkDrawList(scene, list);
    return list;
}

static std::vector<std::string> DescribeAll(const VkScene& scene)
{
    const VkDrawList& list = BuildList(scene);
    std::vector<std::string> draws;
    for (u32 i = 0; i < list.NumDraws; i++)
        draws.push_back(Describe(StateOf(list.Draws[i])));
    return draws;
}

// Fails the running test at the first line that differs.
static bool Same(const std::vector<std::string>& expected, const std::vector<std::string>& actual, const std::string& what, int line)
{
    for (size_t i = 0; i < std::max(expected.size(), actual.size()); i++)
    {
        const std::string want = i < expected.size() ? expected[i] : "nothing";
        const std::string got = i < actual.size() ? actual[i] : "nothing";
        if (want == got) continue;
        Fail(__FILE__, line, what + " " + std::to_string(i) + "\n    expected " + want + "\n    got      " + got);
        return false;
    }
    return true;
}

#define CHECK_DRAWS(scene, ...) \
    do \
    { \
        if (!Same(std::vector<std::string> __VA_ARGS__, DescribeAll(scene), "draw", __LINE__)) return; \
    } while (0)

static std::vector<VkPipelineKey> AllListedKeys()
{
    std::vector<VkPipelineKey> keys(ListVkPipelineKeys(nullptr, 0));
    ListVkPipelineKeys(keys.data(), (u32)keys.size());
    return keys;
}

static std::set<u32> ListedKeys()
{
    std::set<u32> packed;
    for (const VkPipelineKey& key : AllListedKeys())
        packed.insert(key.Packed());
    return packed;
}

// ---- hand-made scenes

constexpr u32 ALPHA_31 = 31u << 16, ALPHA_16 = 16u << 16;
constexpr u32 WRITE = 1u << 11, EQUAL = 1u << 14, NO_FOG = 1u << 15;
constexpr u32 BLENDING = 1u << 3, FOG = 1u << 7;

enum Kind { Kind_Opaque, Kind_Trans, Kind_Mask, Kind_Shadow };

// GLRenderer::SetupPolygon's
static u32 RenderKeyOf(const Polygon& polygon)
{
    const u32 attr = polygon.Attr;
    u32 key = (attr >> 14) & 0x1;
    if (polygon.IsShadowMask) return key | 0x30000;
    key |= (attr & 0x3F000000) >> 16;
    if (!polygon.Translucent) return key | ((attr & 0x001F0000) == 0 ? 0x2 : 0);
    key |= polygon.IsShadow ? 0x20000 : 0x10000;
    key |= ((attr >> 10) & 0x2) | ((attr >> 13) & 0x4);
    return key | ((attr & 0x001F0000) == 0x001F0000 ? 0x4000 : 0);
}

// Polygon n has the ten indices from 10 * n.
struct TestScene
{
    std::unique_ptr<VkScene> Scene = std::make_unique<VkScene>();
    std::unique_ptr<Polygon[]> Polygons = std::make_unique<Polygon[]>(PolygonRAMSize);

    explicit TestScene(u32 dispCnt = BLENDING, u32 clearAlpha = 31)
    {
        Scene->Config.DispCnt = dispCnt;
        Scene->Push.PolyID = 63;
        Scene->Width = 256;
        Scene->Height = 192;
        Scene->Scale = 1;
        Scene->HasPolygons = true;
        Scene->Clear0 = clearAlpha == 0;
        Scene->FirstTranslucent = -1;
    }

    TestScene& Add(Kind kind, u32 id, u32 attr, bool lines = false, int top = 0, int bottom = 192)
    {
        const u32 n = Scene->NumPolygons++;
        Polygon& polygon = Polygons[n];
        polygon.Attr = attr | id << 24;
        polygon.Translucent = kind != Kind_Opaque;
        polygon.IsShadowMask = kind == Kind_Mask;
        polygon.IsShadow = kind == Kind_Shadow;
        polygon.YTop = top;
        polygon.YBottom = bottom;
        if (polygon.Translucent && Scene->FirstTranslucent < 0)
            Scene->FirstTranslucent = (int)n;
        Scene->Polygons[n] = {&polygon, n * 10, 10, 0, 0, RenderKeyOf(polygon), 0, lines, false, false, VkAlphaClass_Full | VkAlphaClass_Partial};
        return *this;
    }
};

static const std::string CLEAR_ALL = "clear rows 0-192; ALWAYS; ALWAYS 00/FF REPLACE REPLACE REPLACE >80; replace; color 0 attr 0";

TEST(VulkanDrawList, opaquePolygonsJoinWhileTheirStateIsTheSame)
{
    TestScene s(BLENDING | FOG);
    s.Scene->EdgeMark = true;
    s.Add(Kind_Opaque, 1, ALPHA_31).Add(Kind_Opaque, 1, ALPHA_31 | NO_FOG).Add(Kind_Opaque, 2, ALPHA_31);
    s.Add(Kind_Opaque, 2, ALPHA_31, true).Add(Kind_Opaque, 2, ALPHA_31 | EQUAL);
    // wireframe
    s.Add(Kind_Opaque, 2, 0).Add(Kind_Opaque, 2, 0);
    CHECK_DRAWS(*s.Scene, ({
        "opaque edge 0+20 bias 0 rows 0-192; LESS write; ALWAYS 01/FF KEEP KEEP REPLACE >FF; replace; color F attr 7",
        "opaque edge 20+10 bias 0 rows 0-192; LESS write; ALWAYS 02/FF KEEP KEEP REPLACE >FF; replace; color F attr 7",
        "opaque edge lines 30+10 bias 0 rows 0-192; LESS write; ALWAYS 02/FF KEEP KEEP REPLACE >FF; replace; color F attr 7",
        "opaque edge 40+10 bias -512 rows 0-192; LEQUAL write; ALWAYS 02/FF KEEP KEEP REPLACE >FF; replace; color F attr 7",
        "opaque edge 50+20 bias 0 rows 0-192; LESS write; ALWAYS 02/FF KEEP KEEP REPLACE >FF; replace; color F attr 7",
    }));
}

TEST(VulkanDrawList, skirtsComeAfterAllOpaquePolygonsAndOnlyOnTheClearPlane)
{
    TestScene s;
    s.Scene->PosGrow = true;
    s.Add(Kind_Opaque, 1, ALPHA_31).Add(Kind_Opaque, 1, ALPHA_31).Add(Kind_Opaque, 2, ALPHA_31).Add(Kind_Opaque, 3, ALPHA_31);
    const u32 first[4] = {100, 124, 148, 148}, count[4] = {24, 24, 0, 24};
    for (u32 i = 0; i < 4; i++)
    {
        s.Scene->Polygons[i].FirstSkirtIndex = first[i];
        s.Scene->Polygons[i].NumSkirtIndices = count[i];
    }
    CHECK_DRAWS(*s.Scene, ({
        "opaque 0+20 bias 0 rows 0-192; LESS write; ALWAYS 01/FF KEEP KEEP REPLACE >FF; replace; color F attr 3",
        "opaque 20+10 bias 0 rows 0-192; LESS write; ALWAYS 02/FF KEEP KEEP REPLACE >FF; replace; color F attr 3",
        "opaque 30+10 bias 0 rows 0-192; LESS write; ALWAYS 03/FF KEEP KEEP REPLACE >FF; replace; color F attr 3",
        "opaque 100+48 bias 0 rows 0-192; LESS write; LESS 01/80 KEEP KEEP REPLACE >FF; replace; color F attr 3",
        "opaque 148+24 bias 0 rows 0-192; LESS write; LESS 03/80 KEEP KEEP REPLACE >FF; replace; color F attr 3",
    }));
}

TEST(VulkanDrawList, shadowOverAnOpaquePolygon)
{
    TestScene s(BLENDING | FOG);
    s.Add(Kind_Opaque, 5, ALPHA_31).Add(Kind_Mask, 0, ALPHA_16).Add(Kind_Shadow, 7, ALPHA_16);
    CHECK_DRAWS(*s.Scene, ({
        "opaque 0+10 bias 0 rows 0-192; LESS write; ALWAYS 05/FF KEEP KEEP REPLACE >FF; replace; color F attr 7",
        CLEAR_ALL,
        "mask 10+10 bias 0 rows 0-192; LESS; ALWAYS 80/80 KEEP REPLACE KEEP >80; replace; color 0 attr 0",
        "trans 20+10 bias 0 rows 0-192; LESS; EQUAL 07/3F KEEP KEEP ZERO >80; replace; color 0 attr 0",
        "trans 20+10 bias 0 rows 0-192; LESS; EQUAL C7/80 KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 4",
    }));
}

TEST(VulkanDrawList, shadowsOverTranslucentPolygonsStayInOrder)
{
    TestScene s;
    s.Scene->WBuffer = true;
    s.Add(Kind_Trans, 4, ALPHA_16).Add(Kind_Trans, 4, ALPHA_16).Add(Kind_Mask, 0, ALPHA_16).Add(Kind_Shadow, 7, ALPHA_16 | WRITE);
    s.Add(Kind_Shadow, 7, ALPHA_16 | WRITE).Add(Kind_Trans, 7, ALPHA_16 | WRITE);
    CHECK_DRAWS(*s.Scene, ({
        "trans W 0+20 bias 0 rows 0-192; LESS; NOTEQUAL 44/7F KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0",
        CLEAR_ALL,
        "mask W 20+10 bias 0 rows 0-192; LESS; ALWAYS 80/80 KEEP REPLACE KEEP >80; replace; color 0 attr 0",
        "trans W 30+10 bias 0 rows 0-192; LESS; EQUAL 07/3F KEEP KEEP ZERO >80; replace; color 0 attr 0",
        "trans W 30+10 bias 0 rows 0-192; LESS write; EQUAL C7/80 KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0",
        "trans W 40+10 bias 0 rows 0-192; LESS; EQUAL 07/3F KEEP KEEP ZERO >80; replace; color 0 attr 0",
        "trans W 40+10 bias 0 rows 0-192; LESS write; EQUAL C7/80 KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0",
        "trans W 50+10 bias 0 rows 0-192; LESS write; NOTEQUAL 47/7F KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0",
    }));
}

TEST(VulkanDrawList, depthEqualMasksMarkInFrontAndBehind)
{
    TestScene s;
    s.Add(Kind_Mask, 0, ALPHA_16 | EQUAL).Add(Kind_Shadow, 7, ALPHA_16 | EQUAL);
    CHECK_DRAWS(*s.Scene, ({
        CLEAR_ALL,
        "mask 0+10 bias 512 rows 0-192; LESS; ALWAYS 80/80 KEEP KEEP REPLACE >80; replace; color 0 attr 0",
        "mask 0+10 bias -512 rows 0-192; GREATER; ALWAYS 80/80 KEEP KEEP REPLACE >80; replace; color 0 attr 0",
        "trans 10+10 bias -512 rows 0-192; LEQUAL; EQUAL 07/3F KEEP KEEP ZERO >80; replace; color 0 attr 0",
        "trans 10+10 bias -512 rows 0-192; LEQUAL; EQUAL C7/80 KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0",
    }));
    s.Scene->WBuffer = true;
    CHECK_DRAWS(*s.Scene, ({
        CLEAR_ALL,
        "mask W 0+10 bias 255 rows 0-192; LESS; ALWAYS 80/80 KEEP KEEP REPLACE >80; replace; color 0 attr 0",
        "mask W 0+10 bias -255 rows 0-192; GREATER; ALWAYS 80/80 KEEP KEEP REPLACE >80; replace; color 0 attr 0",
        "trans W 10+10 bias -255 rows 0-192; LEQUAL; EQUAL 07/3F KEEP KEEP ZERO >80; replace; color 0 attr 0",
        "trans W 10+10 bias -255 rows 0-192; LEQUAL; EQUAL C7/80 KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0",
    }));
}

TEST(VulkanDrawList, polygonsWithOpaqueAndTranslucentTexelsDrawTwiceAndAlone)
{
    TestScene s(FOG);
    s.Scene->EdgeMark = true;
    s.Add(Kind_Trans, 4, ALPHA_31).Add(Kind_Trans, 4, ALPHA_31).Add(Kind_Shadow, 5, ALPHA_31 | NO_FOG);
    CHECK_DRAWS(*s.Scene, ({
        "opaque edge 0+10 bias 0 rows 0-192; LESS write; ALWAYS 04/FF KEEP KEEP REPLACE >FF; replace; color F attr 7",
        "trans 0+10 bias 0 rows 0-192; LESS; NOTEQUAL 44/7F KEEP KEEP REPLACE >7F; blend 1 0 1 1 op 4; color F attr 4",
        "opaque edge 10+10 bias 0 rows 0-192; LESS write; ALWAYS 04/FF KEEP KEEP REPLACE >FF; replace; color F attr 7",
        "trans 10+10 bias 0 rows 0-192; LESS; NOTEQUAL 44/7F KEEP KEEP REPLACE >7F; blend 1 0 1 1 op 4; color F attr 4",
        "opaque edge 20+10 bias 0 rows 0-192; LESS write; ALWAYS 05/FF KEEP KEEP REPLACE >FF; replace; color F attr 7",
        "trans 20+10 bias 0 rows 0-192; LESS; EQUAL 05/3F KEEP KEEP ZERO >80; replace; color 0 attr 0",
        "trans 20+10 bias 0 rows 0-192; LESS; EQUAL C5/80 KEEP KEEP REPLACE >7F; blend 1 0 1 1 op 4; color F attr 0",
    }));
}

// The draws of a need-opaque polygon with ID 4, over a clear plane with alpha 31 and with 0; what stays doesn't change.
TEST(VulkanDrawList, drawsThatNoTexelPassesAreLeftOut)
{
    const std::string opaque = "opaque 0+10 bias 0 rows 0-192; LESS write; ALWAYS 04/FF KEEP KEEP REPLACE >FF; replace; color F attr 3";
    const std::string clear0Trans = "trans 0+10 bias 0 rows 0-192; LESS; EQUAL FF/FE KEEP KEEP INVERT >BB; replace; color F attr 0";
    const std::string trans = "trans 0+10 bias 0 rows 0-192; LESS; NOTEQUAL 44/7F KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0";
    for (u32 clearAlpha : {31u, 0u})
        for (u8 alphaClass = 0; alphaClass < 4; alphaClass++)
        {
            TestScene s(BLENDING, clearAlpha);
            s.Add(Kind_Trans, 4, ALPHA_31);
            s.Scene->Polygons[0].AlphaClass = alphaClass;
            std::vector<std::string> expected;
            for (int pass = clearAlpha ? 1 : 0; pass < 2; pass++)
            {
                if (alphaClass & VkAlphaClass_Full) expected.push_back(opaque);
                if (alphaClass & VkAlphaClass_Partial) expected.push_back(pass ? trans : clear0Trans);
            }
            if (!Same(expected, DescribeAll(*s.Scene), "draw", __LINE__)) return;
        }

    // the class only counts for need-opaque polygons
    TestScene s;
    s.Add(Kind_Trans, 4, ALPHA_16);
    s.Scene->Polygons[0].AlphaClass = 0;
    CHECK_DRAWS(*s.Scene, ({trans}));
}

TEST(VulkanDrawList, shadowsKeepTheirStencilDraws)
{
    TestScene s;
    s.Add(Kind_Shadow, 5, ALPHA_31);
    s.Scene->Polygons[0].AlphaClass = VkAlphaClass_Full;
    const std::string opaque = "opaque 0+10 bias 0 rows 0-192; LESS write; ALWAYS 05/FF KEEP KEEP REPLACE >FF; replace; color F attr 3";
    const std::string cut = "trans 0+10 bias 0 rows 0-192; LESS; EQUAL 05/3F KEEP KEEP ZERO >80; replace; color 0 attr 0";
    const std::string shadow = "trans 0+10 bias 0 rows 0-192; LESS; EQUAL C5/80 KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0";
    CHECK_DRAWS(*s.Scene, ({opaque, cut, shadow}));
    s.Scene->Polygons[0].AlphaClass = 0;
    CHECK_DRAWS(*s.Scene, ({cut, shadow}));
}

TEST(VulkanDrawList, theOpaquePartIsDrawnOnceOverAClearPlaneWithAlpha0)
{
    // depth-equal polygons pass the test against themselves, so they still draw it again
    for (u32 attr : {ALPHA_31, ALPHA_31 | EQUAL})
        for (u32 clearAlpha : {31u, 0u})
        {
            TestScene s(BLENDING, clearAlpha);
            s.Scene->SkipRedrawn = true;
            s.Add(Kind_Trans, 4, attr);
            const VkDrawList& list = BuildList(*s.Scene);
            std::vector<std::string> modes;
            for (u32 i = 0; i < list.NumDraws; i++)
                modes.push_back(list.Draws[i].Key.Mode == VkRenderMode_Opaque ? "opaque" : "trans");
            const std::vector<std::string> pass = {"opaque", "trans"};
            std::vector<std::string> expected = pass;
            if (!clearAlpha) expected.insert(expected.end(), pass.begin() + (attr & EQUAL ? 0 : 1), pass.end());
            if (!Same(expected, modes, "draw", __LINE__)) return;
        }
}

TEST(VulkanDrawList, aLeftOutOpaquePartStillTurnsBlendingOff)
{
    // the shadow with the clear plane's ID turns it on for the translucent draws after it
    TestScene s(BLENDING, 0);
    s.Add(Kind_Shadow, 63, ALPHA_16).Add(Kind_Trans, 4, ALPHA_31).Add(Kind_Trans, 5, ALPHA_16);
    for (u8 alphaClass = 0; alphaClass < 4; alphaClass++)
    {
        s.Scene->Polygons[1].AlphaClass = alphaClass;
        const VkDrawList& list = BuildList(*s.Scene);
        for (u32 i = 0; i < list.NumDraws; i++)
            if (list.Draws[i].Key.Stencil == VkStencil_Clear0Trans) CHECK(list.Draws[i].Key.Blend == VkBlend_Off);
    }
}

// The rows the clears before the masks cover.
static std::vector<std::string> ClearedRows(const VkScene& scene)
{
    const VkDrawList& list = BuildList(scene);
    std::vector<std::string> rows;
    for (u32 i = 0; i < list.NumDraws; i++)
        if (list.Draws[i].Key.Program == VkProgram_StencilClear)
            rows.push_back(std::to_string(list.Draws[i].RowTop) + "-" + std::to_string(list.Draws[i].RowBottom));
    return rows;
}

TEST(VulkanDrawList, laterMasksClearOnlyTheLinesWhereAnotherPolygonCameBetween)
{
    TestScene s;
    s.Scene->Scale = 2;
    s.Scene->Height = 384;
    s.Add(Kind_Mask, 0, ALPHA_16, false, 10, 100).Add(Kind_Mask, 0, ALPHA_16, false, 20, 100);
    s.Add(Kind_Shadow, 7, ALPHA_16, false, 30, 40).Add(Kind_Opaque, 1, ALPHA_31, false, 60, 60);
    s.Add(Kind_Mask, 0, ALPHA_16, false, -5, 90).Add(Kind_Mask, 0, ALPHA_16, false, 95, 250);
    CHECK(Same({"0-384", "0-20", "60-80", "120-122", "200-384"}, ClearedRows(*s.Scene), "clear", __LINE__));

    // the 192 lines cover a view of 256 rows, whose first 16 are above the target
    s.Scene->WideFrameY = true;
    s.Scene->FrameMargin = 32;
    s.Scene->FrameTop = 48;
    s.Scene->TargetTop = 32;
    s.Scene->Height = 512;
    CHECK(Same({"0-512", "48-74", "128-130", "234-480"}, ClearedRows(*s.Scene), "clear", __LINE__));
}

TEST(VulkanDrawList, onAClearPlaneWithAlpha0TranslucentPolygonsDrawFirstWithoutBlending)
{
    TestScene s(BLENDING | FOG, 0);
    s.Add(Kind_Trans, 4, ALPHA_16 | NO_FOG).Add(Kind_Trans, 4, ALPHA_16 | WRITE);
    CHECK_DRAWS(*s.Scene, ({
        "trans 0+10 bias 0 rows 0-192; LESS; EQUAL FF/FE KEEP KEEP INVERT >BB; replace; color F attr 0",
        "trans 10+10 bias 0 rows 0-192; LESS write; EQUAL FF/FE KEEP KEEP INVERT >BB; replace; color F attr 4",
        "trans 0+10 bias 0 rows 0-192; LESS; NOTEQUAL 44/7F KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0",
        "trans 10+10 bias 0 rows 0-192; LESS write; NOTEQUAL 44/7F KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 4",
    }));
}

TEST(VulkanDrawList, aShadowOnAClearPlaneWithAlpha0LeavesBlendingOn)
{
    TestScene s(BLENDING, 0);
    s.Scene->Push.PolyID = 9;
    // a shadow with another ID than the clear plane's draws nothing and changes nothing
    s.Add(Kind_Mask, 0, ALPHA_16 | EQUAL).Add(Kind_Shadow, 7, ALPHA_16).Add(Kind_Trans, 1, ALPHA_16);
    s.Add(Kind_Shadow, 9, ALPHA_16 | EQUAL).Add(Kind_Shadow, 9, ALPHA_16 | EQUAL).Add(Kind_Shadow, 7, ALPHA_16).Add(Kind_Trans, 2, ALPHA_16);
    // an opaque draw and a mask turn it off again
    s.Add(Kind_Trans, 3, ALPHA_31).Add(Kind_Shadow, 9, ALPHA_16).Add(Kind_Mask, 0, ALPHA_16).Add(Kind_Trans, 2, ALPHA_16);
    std::vector<std::string> draws = DescribeAll(*s.Scene);
    draws.resize(9);
    CHECK(Same({
        "mask 0+10 bias 0 rows 0-192; LESS; EQUAL FF/FF KEEP INVERT KEEP >01; replace; color 0 attr 0",
        "trans 20+10 bias 0 rows 0-192; LESS; EQUAL FF/FE KEEP KEEP INVERT >BE; replace; color F attr 0",
        "trans 30+20 bias -512 rows 0-192; LEQUAL; EQUAL FE/FF KEEP KEEP INVERT >B6; blend 6 7 1 1 op 4; color F attr 0",
        "trans 60+10 bias 0 rows 0-192; LESS; EQUAL FF/FE KEEP KEEP INVERT >BD; blend 6 7 1 1 op 4; color F attr 0",
        "opaque 70+10 bias 0 rows 0-192; LESS write; ALWAYS 03/FF KEEP KEEP REPLACE >FF; replace; color F attr 3",
        "trans 70+10 bias 0 rows 0-192; LESS; EQUAL FF/FE KEEP KEEP INVERT >BC; replace; color F attr 0",
        "trans 80+10 bias 0 rows 0-192; LESS; EQUAL FE/FF KEEP KEEP INVERT >B6; blend 6 7 1 1 op 4; color F attr 0",
        "mask 90+10 bias 0 rows 0-192; LESS; EQUAL FF/FF KEEP INVERT KEEP >01; replace; color 0 attr 0",
        "trans 100+10 bias 0 rows 0-192; LESS; EQUAL FF/FE KEEP KEEP INVERT >BD; replace; color F attr 0",
    }, draws, "draw", __LINE__));
}

TEST(VulkanDrawList, aShadowWithoutIndicesStillTurnsBlendingOn)
{
    TestScene s(BLENDING, 0);
    s.Add(Kind_Shadow, 63, ALPHA_16).Add(Kind_Trans, 1, ALPHA_16);
    s.Scene->Polygons[0].NumIndices = 0;
    CHECK_DRAWS(*s.Scene, ({
        "trans 10+10 bias 0 rows 0-192; LESS; EQUAL FF/FE KEEP KEEP INVERT >BE; blend 6 7 1 1 op 4; color F attr 0",
        "trans 10+10 bias 0 rows 0-192; LESS; NOTEQUAL 41/7F KEEP KEEP REPLACE >7F; blend 6 7 1 1 op 4; color F attr 0",
    }));
}

TEST(VulkanDrawList, aFrameWithoutTranslucentPolygonsDrawsNoShadowMasks)
{
    TestScene s(BLENDING, 0);
    s.Add(Kind_Mask, 0, ALPHA_31).Add(Kind_Opaque, 1, ALPHA_31);
    s.Polygons[0].Translucent = false;
    s.Scene->FirstTranslucent = -1;
    CHECK_DRAWS(*s.Scene, ({
        "opaque 10+10 bias 0 rows 0-192; LESS write; ALWAYS 01/FF KEEP KEEP REPLACE >FF; replace; color F attr 3",
    }));
}

TEST(VulkanDrawList, theClearBitmapIsFirstAndAllThereIsWithoutPolygons)
{
    TestScene s;
    CHECK(DescribeAll(*s.Scene).empty());
    s.Scene->ClearBitmap = true;
    CHECK_DRAWS(*s.Scene, ({
        "bitmap rows 0-192; ALWAYS write; ALWAYS FF/FF REPLACE REPLACE REPLACE >FF; replace; color F attr F",
    }));
}

// ---- random scenes, against GLRenderer's passes call by call with the switches the Vulkan renderer copies

class GLPasses
{
public:
    std::vector<std::string> Draws;

    explicit GLPasses(const VkScene& scene) : Scene(scene), NumPolygons(scene.NumPolygons), Fog((scene.Config.DispCnt & FOG) != 0), Tag(scene.DepthTags ? 8 : 0)
    {
        S.Bottom = scene.Height;
        if (scene.ClearBitmap) ClearBitmap();
        Opaque(false);
        if (scene.PosGrow) Opaque(true);
        if (scene.FirstTranslucent < 0) return;
        if (scene.Clear0) Clear0();
        // glEnable(GL_BLEND) after both
        S.Blend = 1;
        Translucent();
    }

private:
    const VkScene& Scene;
    const u32 NumPolygons;
    const bool Fog;
    // the tag's mask while depth is wanted
    const u32 Tag;
    GLState S;

    void StencilFunc(u32 func, u32 ref, u32 mask) { S.StencilFunc = func; S.StencilRef = ref; S.StencilRead = mask; }
    void StencilOp(u32 fail, u32 depthFail, u32 pass) { S.Fail = fail; S.DepthFail = depthFail; S.Pass = pass; }
    void ColorMask(u32 color, u32 attr) { S.ColorMask = color; S.AttrMask = attr; }

    void Draw(u32 first, u32 count, bool lines)
    {
        if (!count) return;
        GLState s = S;
        s.First = first;
        s.Count = count;
        s.Lines = lines;
        s.WBuffer = Scene.WBuffer;
        s.EdgeMark = Scene.EdgeMark && s.Mode == VkRenderMode_Opaque;
        const bool blends = (Scene.Config.DispCnt & BLENDING) != 0;
        s.SrcColor = blends ? 6 : 1; s.DstColor = blends ? 7 : 0;
        s.SrcAlpha = s.DstAlpha = 1; s.AlphaOp = 4;
        Draws.push_back(Describe(s));
    }

    void ClearBitmap()
    {
        GLState s;
        s.Program = VkProgram_ClearBitmap;
        s.DepthFunc = s.StencilFunc = 7; s.DepthMask = 1;
        s.StencilRef = s.StencilRead = s.StencilWrite = 0xFF;
        s.Fail = s.DepthFail = s.Pass = 2;
        s.ColorMask = s.AttrMask = 0xF;
        s.Bottom = Scene.Height;
        Draws.push_back(Describe(s));
    }

    void ClearStencil(int top, int bottom)
    {
        if (top >= bottom) return;
        GLState s;
        s.Program = VkProgram_StencilClear;
        s.DepthFunc = s.StencilFunc = 7;
        s.StencilRead = 0xFF; s.StencilWrite = 0x80;
        s.Fail = s.DepthFail = s.Pass = 2;
        s.Top = top; s.Bottom = bottom;
        Draws.push_back(Describe(s));
    }

    u32 Single(u32 i)
    {
        Draw(Scene.Polygons[i].FirstIndex, Scene.Polygons[i].NumIndices, Scene.Polygons[i].Lines);
        return 1;
    }

    u32 Batch(u32 i, bool skirts = false)
    {
        const VkScenePolygon& rp = Scene.Polygons[i];
        u32 n = 0, count = 0;
        for (u32 j = i; j < NumPolygons && Scene.Polygons[j].Lines == rp.Lines && Scene.Polygons[j].RenderKey == rp.RenderKey; j++, n++)
            count += skirts ? Scene.Polygons[j].NumSkirtIndices : Scene.Polygons[j].NumIndices;
        Draw(skirts ? rp.FirstSkirtIndex : rp.FirstIndex, count, rp.Lines && !skirts);
        return n;
    }

    void PolygonDepth(u32 attr)
    {
        S.DepthFunc = attr & EQUAL ? 3 : 1;
        S.DepthBias = attr & EQUAL ? (Scene.WBuffer ? -255.0f : -512.0f) : 0.0f;
    }

    void Opaque(bool skirts)
    {
        S.Mode = VkRenderMode_Opaque;
        ColorMask(0xF, (Fog ? 7 : 3) | Tag);
        S.DepthMask = 1;
        for (u32 i = 0; i < NumPolygons; )
        {
            const Polygon& poly = *Scene.Polygons[i].PolyData;
            if (poly.IsShadowMask || poly.Translucent) { i++; continue; }
            PolygonDepth(poly.Attr);
            StencilFunc(skirts ? 1 : 7, (poly.Attr >> 24) & 0x3F, skirts ? 0x80 : 0xFF);
            StencilOp(0, 0, 2);
            S.StencilWrite = 0xFF;
            i += Batch(i, skirts);
        }
    }

    // GLRenderer::NeedsDraws, whose class is only looked at for need-opaque polygons
    void NeedsDraws(u32 i, bool needopaque, bool redrawn, bool& drawopaque, bool& drawtrans) const
    {
        const VkScenePolygon& rp = Scene.Polygons[i];
        drawopaque = needopaque && !redrawn && (rp.AlphaClass & VkAlphaClass_Full);
        drawtrans = !needopaque || (rp.AlphaClass & VkAlphaClass_Partial) || rp.PolyData->IsShadow;
    }

    void OpaquePart(u32 i, u32 polyid)
    {
        S.Mode = VkRenderMode_Opaque;
        S.Blend = 0;
        ColorMask(0xF, (Fog ? 7 : 3) | Tag);
        StencilFunc(7, polyid, 0xFF);
        StencilOp(0, 0, 2);
        S.StencilWrite = 0xFF;
        S.DepthMask = 1;
        Single(i);
    }

    void Clear0()
    {
        S.Blend = 0;
        for (u32 i = 0; i < NumPolygons; )
        {
            const Polygon& poly = *Scene.Polygons[i].PolyData;
            const u32 attr = poly.Attr, polyid = (attr >> 24) & 0x3F;
            if (poly.IsShadowMask)
            {
                S.Mode = VkRenderMode_ShadowMask;
                S.Blend = 0;
                ColorMask(0, 0);
                S.DepthMask = 0;
                S.DepthFunc = 1;
                StencilFunc(2, 0xFF, 0xFF);
                StencilOp(0, 5, 0);
                S.StencilWrite = 0x01;
                S.DepthBias = 0;
                i += Batch(i);
                continue;
            }
            if (!poly.Translucent) { i++; continue; }

            const bool needopaque = (attr & ALPHA_31) == ALPHA_31;
            PolygonDepth(attr);
            bool drawopaque, drawtrans;
            NeedsDraws(i, needopaque, false, drawopaque, drawtrans);
            if (drawopaque) OpaquePart(i, polyid);
            else if (needopaque) S.Blend = 0;
            if (!drawtrans) { i++; continue; }
            S.Mode = VkRenderMode_Translucent;
            if (poly.IsShadow)
            {
                if ((s32)polyid != Scene.Push.PolyID) { i++; continue; }
                S.Blend = 1;
                StencilFunc(2, 0xFE, 0xFF);
            }
            else
                StencilFunc(2, 0xFF, 0xFE);
            ColorMask(0xF, (Fog && !(attr & NO_FOG) ? 4 : 0) | (attr & WRITE ? Tag : 0));
            StencilOp(0, 0, 5);
            S.StencilWrite = 0xFF & ~(0x40 | polyid);
            S.DepthMask = (attr & WRITE) != 0;
            i += needopaque ? Single(i) : Batch(i);
        }
    }

    static bool Covers(const Polygon& poly, int line)
    {
        return line >= poly.YTop && line < (poly.YBottom == poly.YTop ? poly.YTop + 1 : poly.YBottom);
    }

    // Whether the last polygon before i on the line was a mask.
    bool LastWasMask(u32 i, int line) const
    {
        while (i-- > 0)
            if (Covers(*Scene.Polygons[i].PolyData, line)) return Scene.Polygons[i].PolyData->IsShadowMask;
        return false;
    }

    int Row(int line) const
    {
        if (!Scene.WideFrameY) return line * Scene.Scale;
        return std::clamp(line * (192 + 2 * Scene.FrameMargin) * Scene.Scale / 192 + (Scene.TargetTop - Scene.FrameTop) * Scene.Scale,
            0, Scene.Height);
    }

    void ClearMaskLines(u32 i)
    {
        int start = -1;
        for (int line = 0; line <= 192; line++)
        {
            const bool clears = line < 192 && Covers(*Scene.Polygons[i].PolyData, line) && !LastWasMask(i, line);
            if (clears && start < 0) start = line;
            if (clears || start < 0) continue;
            ClearStencil(Row(start), Row(line));
            start = -1;
        }
    }

    void Translucent()
    {
        bool cleared = false;
        for (u32 i = 0; i < NumPolygons; )
        {
            const Polygon& poly = *Scene.Polygons[i].PolyData;
            const u32 attr = poly.Attr, polyid = (attr >> 24) & 0x3F;
            if (poly.IsShadowMask)
            {
                if (cleared) ClearMaskLines(i);
                else         ClearStencil(0, Scene.Height);
                cleared = true;

                S.Mode = VkRenderMode_ShadowMask;
                S.Blend = 0;
                ColorMask(0, 0);
                S.DepthMask = 0;
                StencilFunc(7, 0x80, 0x80);
                S.StencilWrite = 0x80;
                if (attr & EQUAL)
                {
                    const float margin = Scene.WBuffer ? 255.0f : 512.0f;
                    StencilOp(0, 0, 2);
                    S.DepthFunc = 1; S.DepthBias = margin;
                    Single(i);
                    S.DepthFunc = 4; S.DepthBias = -margin;
                }
                else
                {
                    S.DepthFunc = 1; S.DepthBias = 0;
                    StencilOp(0, 2, 0);
                }
                i += Single(i);
                continue;
            }
            if (!poly.Translucent) { i++; continue; }

            const bool needopaque = (attr & ALPHA_31) == ALPHA_31;
            PolygonDepth(attr);
            const bool redrawn = needopaque && Scene.Clear0 && Scene.SkipRedrawn && !(attr & EQUAL);
            bool drawopaque, drawtrans;
            NeedsDraws(i, needopaque, redrawn, drawopaque, drawtrans);
            if (drawopaque) OpaquePart(i, polyid);
            if (!drawtrans) { i++; continue; }
            S.Mode = VkRenderMode_Translucent;
            if (poly.IsShadow)
            {
                S.Blend = 0;
                ColorMask(0, 0);
                S.DepthMask = 0;
                StencilFunc(2, polyid, 0x3F);
                StencilOp(0, 0, 1);
                S.StencilWrite = 0x80;
                Single(i);
                StencilFunc(2, 0xC0 | polyid, 0x80);
            }
            else
                StencilFunc(5, 0x40 | polyid, 0x7F);
            S.Blend = 1;
            ColorMask(0xF, (Fog && !(attr & NO_FOG) ? 4 : 0) | (attr & WRITE ? Tag : 0));
            StencilOp(0, 0, 2);
            S.StencilWrite = 0x7F;
            S.DepthMask = (attr & WRITE) != 0;
            i += needopaque || poly.IsShadow ? Single(i) : Batch(i);
        }
    }
};

// Few IDs and attributes, so that polygons join and shadows meet the clear plane's ID.
static void FillRandom(TestScene& s, std::mt19937& random, u32 numPolygons)
{
    const auto pick = [&random](u32 n) { return (u32)(random() % n); };
    VkScene& scene = *s.Scene;
    scene.WBuffer = pick(2);
    scene.EdgeMark = pick(2);
    scene.DepthTags = pick(2);
    scene.ClearBitmap = pick(4) == 0;
    scene.PosGrow = pick(2);
    scene.SkipRedrawn = pick(2);
    scene.Push.PolyID = 1 + (s32)pick(2);
    scene.Scale = 1 + (int)pick(3);
    scene.WideFrameY = pick(2);
    scene.FrameMargin = 32;
    scene.FrameTop = (int)pick(65);
    scene.TargetTop = (int)pick(65);
    scene.Height = (scene.WideFrameY ? 256 : 192) * scene.Scale;
    u32 skirtIndex = numPolygons * 10;
    while (scene.NumPolygons < numPolygons)
    {
        const u32 alphas[] = {0, ALPHA_16, ALPHA_31};
        const u32 attr = alphas[pick(3)] | (pick(3) ? 0 : EQUAL) | (pick(3) ? 0 : WRITE) | (pick(3) ? 0 : NO_FOG);
        const Kind kind = (Kind)pick(4);
        const u32 id = kind == Kind_Mask ? 0 : 1 + pick(2);
        const int top = (int)pick(230) - 20;
        const bool lines = pick(3) == 0;
        const u32 copies = 1 + pick(3);
        for (u32 i = 0; i < copies && scene.NumPolygons < numPolygons; i++)
        {
            s.Add(kind, id, attr, lines, top, top + (int)pick(100));
            VkScenePolygon& polygon = scene.Polygons[scene.NumPolygons - 1];
            if (pick(16) == 0) polygon.NumIndices = 0;
            if (pick(2)) polygon.AlphaClass = (u8)pick(4);
            // as BuildVkScene sets them
            if (kind == Kind_Opaque && !scene.WBuffer && pick(2)) polygon.RenderKey |= kVkRenderKeyNoDiscard;
            if (kind != Kind_Mask && !scene.WBuffer && pick(2)) polygon.RenderKey |= kVkRenderKeyTexPlane;
            polygon.FirstSkirtIndex = skirtIndex;
            if (kind == Kind_Opaque && !lines && !(attr & EQUAL) && pick(2)) polygon.NumSkirtIndices = 24;
            skirtIndex += polygon.NumSkirtIndices;
        }
    }
}

TEST(VulkanDrawList, randomScenesDrawLikeOpenGLWithListedKeys)
{
    const std::set<u32> listed = ListedKeys();
    CHECK_EQ((int)ListVkPipelineKeys(nullptr, 0), (int)listed.size());
    std::set<u32> made;
    std::mt19937 random(1);
    for (int n = 0; n < 4000; n++)
    {
        TestScene s(random() & (BLENDING | FOG), random() % 2 * 31);
        FillRandom(s, random, 1 + random() % 150);
        if (!Same(GLPasses(*s.Scene).Draws, DescribeAll(*s.Scene), "scene " + std::to_string(n) + " draw", __LINE__)) return;
        const VkDrawList& list = BuildList(*s.Scene);
        for (u32 i = 0; i < list.NumDraws; i++)
            made.insert(list.Draws[i].Key.Packed());
    }
    // both ways: none is missing, and none is listed that no scene needs; frames with depth need the tagged twins too
    std::set<u32> withTags = listed;
    for (const VkPipelineKey& key : AllListedKeys())
        withTags.insert(VkTagKey(key).Packed());
    CHECK(withTags.size() > listed.size());
    CHECK(made == withTags);
}

TEST(VulkanDrawList, upscaledTexturesHaveDrawsOfTheirOwn)
{
    TestScene s;
    s.Add(Kind_Opaque, 1, ALPHA_31).Add(Kind_Opaque, 1, ALPHA_31).Add(Kind_Opaque, 1, ALPHA_31).Add(Kind_Trans, 2, ALPHA_16);
    for (u32 i : {1, 2, 3})
        s.Scene->Polygons[i].RenderKey |= kVkRenderKeyTexUpscaled;
    const VkDrawList& list = BuildList(*s.Scene);
    CHECK_EQ(3, (int)list.NumDraws);
    CHECK(!list.Draws[0].Key.TexUpscaled && list.Draws[1].Key.TexUpscaled && list.Draws[2].Key.TexUpscaled);
    CHECK_EQ(20, (int)list.Draws[1].IndexCount);
}

TEST(VulkanDrawList, theListedKeysStartWithTheLikelyOnes)
{
    VkPipelineKey few[8] {};
    const u32 count = ListVkPipelineKeys(few, 8);
    CHECK(count > 8);
    std::vector<VkPipelineKey> all(count);
    CHECK(ListVkPipelineKeys(all.data(), count) == count);
    for (u32 i = 0; i < 8; i++)
        CHECK(few[i] == all[i] && !few[i].Lines);
    CHECK(all[count - 1].Lines);
}

TEST(VulkanDrawList, theListHoldsTheMostDrawsAFrameCanHave)
{
    std::mt19937 random(2);
    for (int kind = 0; kind < 3; kind++)
    {
        TestScene s(BLENDING, 0);
        for (u32 i = 0; i < PolygonRAMSize; i++)
        {
            const u32 line = random() % 192;
            // shadows with five draws; masks between single lines, which leave the most rows to clear; both
            if (kind == 0 || (kind == 2 && i % 2)) s.Add(Kind_Shadow, 63, ALPHA_31, false, (int)line, (int)line + 1);
            else if (i % 97 == 96 || kind == 2) s.Add(Kind_Mask, 0, ALPHA_16 | EQUAL, false, 0, 192);
            else s.Add(Kind_Trans, i & 1, ALPHA_31, false, (int)(i % 97) * 2, (int)(i % 97) * 2 + 1);
        }
        CHECK(BuildList(*s.Scene).NumDraws < VkDrawList::MaxDraws);
        if (kind == 0) CHECK(BuildList(*s.Scene).NumDraws == PolygonRAMSize * 5);
    }
}

// ---- scene dumps, whose folder MELONADE_SCENE_DUMPS names; they hold game data, so there are none here

static std::vector<std::string> DumpPaths(const char* folder)
{
    std::vector<std::string> paths;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(folder, error))
        if (entry.path().extension() == ".scn") paths.push_back(entry.path().string());
    std::sort(paths.begin(), paths.end());
    return paths;
}

// The scene as OpenGL built it: only what the draw list reads.
static bool FillFromDump(const SceneDump::Reader& dump, const SceneDumpInput& input, VkScene& scene)
{
    size_t configSize, count;
    const auto* config = dump.Get<VkSceneConfig>(SceneDump::Tag_GLConfig, configSize);
    const auto* view = dump.GetOne<SceneDump::View>(SceneDump::Tag_View);
    const auto* switches = dump.GetOne<SceneDump::Switches>(SceneDump::Tag_Switches);
    const auto* polygons = dump.Get<SceneDump::DrawPolygon>(SceneDump::Tag_DrawPolygons, count);
    if (!config || !view || !switches || count > PolygonRAMSize) return false;

    scene.Config = *config;
    scene.Push.PolyID = (input.Input.ClearAttr1 >> 24) & 0x3F;
    scene.Width = view->ScreenW;
    scene.Height = view->ScreenH;
    scene.Scale = view->Scale;
    scene.HasPolygons = !input.List.empty();
    scene.WBuffer = scene.HasPolygons && input.List[0]->WBuffer;
    scene.ClearBitmap = (input.Input.DispCnt & (1 << 14)) != 0;
    scene.Clear0 = (input.Input.ClearAttr1 & 0x001F0000) == 0;
    scene.EdgeMark = switches->EdgeMarkUsed != 0;
    scene.PosGrow = view->PosGrow != 0;
    scene.WideFrameY = view->WideFrameY != 0;
    scene.FrameMargin = view->FrameMargin;
    scene.FrameTop = view->FrameTop;
    scene.TargetTop = view->TargetTop;
    scene.FirstTranslucent = -1;
    scene.NumPolygons = (u32)count;
    for (u32 i = 0; i < count; i++)
    {
        const SceneDump::DrawPolygon& from = polygons[i];
        if (from.Polygon >= input.List.size()) return false;
        scene.Polygons[i] = {input.List[from.Polygon], from.FirstIndex, from.NumIndices, from.FirstSkirtIndex, from.NumSkirtIndices,
            from.RenderKey, from.TexWord, from.Topology == SceneDump::Topology_Lines, false, false, VkAlphaClass_Full | VkAlphaClass_Partial};
        if (scene.FirstTranslucent < 0 && input.List[from.Polygon]->Translucent) scene.FirstTranslucent = (int)i;
    }
    return true;
}

// Where OpenGL has the one index of a line on a single pixel, which BuildVkScene leaves out on purpose.
static std::vector<u32> StrayIndices(const SceneDump::Reader& dump)
{
    size_t count;
    const auto* polygons = dump.Get<SceneDump::DrawPolygon>(SceneDump::Tag_DrawPolygons, count);
    std::vector<u32> strays;
    for (size_t i = 0; i < count; i++)
        if (polygons[i].Topology == SceneDump::Topology_Lines && polygons[i].NumIndices == 1) strays.push_back(polygons[i].FirstIndex);
    return strays;
}

// The scene pass's draws as GL's own state had them, without the indices in strays; ok is false for one that isn't like any here.
static std::vector<std::string> DumpDraws(const SceneDump::Reader& dump, const std::vector<u32>& strays, bool& ok)
{
    const auto straysBefore = [&strays](u32 index) { return (u32)(std::lower_bound(strays.begin(), strays.end(), index) - strays.begin()); };
    size_t count;
    const auto* draws = dump.Get<SceneDump::Draw>(SceneDump::Tag_Draws, count);
    const auto* view = dump.GetOne<SceneDump::View>(SceneDump::Tag_View);
    std::vector<std::string> texts;
    ok = draws && view;
    for (size_t i = 0; i < count && ok; i++)
    {
        const SceneDump::Draw& d = draws[i];
        const bool bitmap = d.Program == SceneDump::Program_ClearBitmap;
        if ((d.Pass == SceneDump::Pass_Clear && !bitmap) || d.Pass == SceneDump::Pass_Edge || d.Pass == SceneDump::Pass_Fog) continue;

        GLState s;
        s.Top = d.ScissorTest ? d.Scissor[1] : 0;
        s.Bottom = d.ScissorTest ? d.Scissor[1] + d.Scissor[3] : view->ScreenH;
        ok = d.Viewport[0] == 0 && d.Viewport[1] == 0 && d.Viewport[2] == view->ScreenW && d.Viewport[3] == view->ScreenH && !d.CullFace
            && (!d.ScissorTest || (d.Scissor[0] == 0 && d.Scissor[2] == view->ScreenW));
        if (d.Kind == SceneDump::Draw_ClearStencil)
        {
            // glClear writes the value whatever the tests are; the drawn one replaces with the same through the same mask
            ok = ok && d.ClearStencil == 0;
            s.Program = VkProgram_StencilClear;
            s.DepthFunc = s.StencilFunc = VkCompare_Always;
            s.StencilRead = 0xFF; s.StencilWrite = d.StencilWriteMask;
            s.Fail = s.DepthFail = s.Pass = VkStencilAction_Replace;
            if (s.Bottom > s.Top) texts.push_back(Describe(s));
            continue;
        }

        // the attributes never blend: off, or on with the source as it is
        const SceneDump::TargetBlend& attr = d.Blend[1];
        ok = ok && d.DepthTest && d.StencilTest && (d.Program == SceneDump::Program_Scene || bitmap) && !d.NoDiscard && !d.FullTwin
            && (!attr.Enable || (attr.SrcColor == 1 && attr.DstColor == 0 && attr.ColorOp == 0
                && attr.SrcAlpha == 1 && attr.DstAlpha == 0 && attr.AlphaOp == 0));
        ok = ok && (!d.Blend[0].Enable || d.Blend[0].ColorOp == 0);
        s.Program = bitmap ? VkProgram_ClearBitmap : VkProgram_Scene;
        if (!bitmap)
        {
            s.WBuffer = d.WBuffer; s.Mode = d.RenderMode; s.EdgeMark = d.EdgeVariant;
            s.Lines = d.Topology == SceneDump::Topology_Lines;
            s.First = d.First - straysBefore(d.First);
            s.Count = d.Count - (straysBefore(d.First + d.Count) - straysBefore(d.First));
            s.DepthBias = d.DepthBias;
        }
        s.DepthFunc = d.DepthCompare; s.DepthMask = d.DepthWrite;
        s.StencilFunc = d.StencilCompare; s.StencilRef = d.StencilRef; s.StencilRead = d.StencilReadMask;
        s.Fail = d.StencilFail; s.DepthFail = d.StencilDepthFail; s.Pass = d.StencilPass; s.StencilWrite = d.StencilWriteMask;
        s.Blend = d.Blend[0].Enable;
        s.SrcColor = d.Blend[0].SrcColor; s.DstColor = d.Blend[0].DstColor;
        s.SrcAlpha = d.Blend[0].SrcAlpha; s.DstAlpha = d.Blend[0].DstAlpha; s.AlphaOp = d.Blend[0].AlphaOp;
        s.ColorMask = d.Blend[0].WriteMask; s.AttrMask = d.Blend[1].WriteMask;
        if (bitmap || s.Count) texts.push_back(Describe(s));
    }
    return texts;
}

// Every dump's draws; build makes the scene, with OpenGL's stray indices or without, or gives false when it can't.
static void CheckDumps(bool (*build)(const SceneDump::Reader&, const SceneDumpInput&, VkScene&), bool withStrays, int line)
{
    const char* folder = std::getenv("MELONADE_SCENE_DUMPS");
    if (!folder) return;
    const std::vector<std::string> paths = DumpPaths(folder);
    if (paths.empty()) Fail(__FILE__, line, "no scene dumps in the folder");
    const std::set<u32> listed = ListedKeys();
    size_t draws = 0;
    for (const std::string& path : paths)
    {
        SceneDump::Reader dump;
        SceneDumpInput input;
        const auto scene = std::make_unique<VkScene>();
        bool ok = dump.Load(path) && input.Load(dump) && build(dump, input, *scene);
        const std::vector<std::string> expected = ok ? DumpDraws(dump, withStrays ? std::vector<u32>() : StrayIndices(dump), ok) : std::vector<std::string>();
        if (!ok) { Fail(__FILE__, line, "can't use " + path); continue; }

        Same(expected, DescribeAll(*scene), path + " draw", line);
        draws += expected.size();
        const VkDrawList& list = BuildList(*scene);
        for (u32 i = 0; i < list.NumDraws; i++)
            if (!listed.count(list.Draws[i].Key.Packed())) Fail(__FILE__, line, path + ": a key that isn't listed");
    }
    std::printf("%zu scene dumps, %zu draws\n", paths.size(), draws);
}

TEST(VulkanDrawList, dumpsDrawLikeOpenGL)
{
    CheckDumps(FillFromDump, true, __LINE__);
}

TEST(VulkanDrawList, dumpsDrawLikeOpenGLThroughBuildVkScene)
{
    const auto build = [](const SceneDump::Reader&, const SceneDumpInput& input, VkScene& scene)
    {
        BuildVkScene(input.Input, scene);
        return true;
    };
    CheckDumps(build, false, __LINE__);
}

}
