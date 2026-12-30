#include "Compare.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace melonDS;
namespace SD = SceneDump;

namespace
{

constexpr const char* SCENE_FILE = "GPU3D_Vulkan_Scene.cpp";
constexpr const char* EDGES_FILE = "GPU3D_Vulkan_Edges.cpp";
constexpr const char* DRAWS_FILE = "GPU3D_Vulkan_DrawList.cpp";

[[gnu::format(gnu_printf, 1, 2)]] std::string Format(const char* format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return text;
}

template <class T>
bool SameBytes(const T& a, const T& b)
{
    return memcmp(&a, &b, sizeof(T)) == 0;
}

// ---- PNG, uncompressed, as this tool links no zlib

void PutBig(std::vector<uint8_t>& out, uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back((uint8_t)(value >> shift));
}

uint32_t Crc(const uint8_t* data, size_t size)
{
    uint32_t crc = ~0u;
    for (size_t i = 0; i < size; i++)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0 - (crc & 1)));
    }
    return ~crc;
}

void PutChunk(std::vector<uint8_t>& png, const char* type, const std::vector<uint8_t>& data)
{
    PutBig(png, (uint32_t)data.size());
    const size_t start = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), data.begin(), data.end());
    PutBig(png, Crc(&png[start], png.size() - start));
}

// The rows as a zlib stream of stored blocks.
std::vector<uint8_t> Store(const std::vector<uint8_t>& rows)
{
    std::vector<uint8_t> out = {0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (size_t at = 0; at < rows.size(); )
    {
        const size_t size = std::min<size_t>(rows.size() - at, 0xFFFF);
        const bool last = at + size == rows.size();
        out.insert(out.end(), {(uint8_t)last, (uint8_t)size, (uint8_t)(size >> 8), (uint8_t)~size, (uint8_t)(~size >> 8)});
        out.insert(out.end(), rows.begin() + (ptrdiff_t)at, rows.begin() + (ptrdiff_t)(at + size));
        for (size_t i = at; i < at + size; i++)
        {
            a = (a + rows[i]) % 65521;
            b = (b + a) % 65521;
        }
        at += size;
    }
    PutBig(out, b << 16 | a);
    return out;
}

// A pixel as a picture shows it: colors with red and blue put right, numbers as gray.
void PutPixel(std::vector<uint8_t>& row, uint32_t kind, uint32_t value)
{
    const uint8_t bytes[3] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16)};
    if (kind == SD::Image_Color)
        row.insert(row.end(), {bytes[2], bytes[1], bytes[0]});
    else if (kind == SD::Image_Attr)
        row.insert(row.end(), bytes, bytes + 3);
    else
        row.insert(row.end(), 3, kind == SD::Image_Depth ? bytes[2] : bytes[0]);
}

// ---- OpenGL's scene

void ReadConstants(const SceneDumpInput& input, const std::vector<SD::Draw>& draws, VkScene& scene)
{
    const VkSceneInput& in = input.Input;
    const u32 depth = (in.ClearAttr2 & 0x7FFF) * 0x200 + 0x1FF;
    scene.Push.Scale = in.Scale;
    scene.Push.PolyID = (s32)((in.ClearAttr1 >> 24) & 0x3F);
    scene.Push.DepthUnbias = (scene.WBuffer ? 255.0f : 512.0f) / 16777216.0f;
    scene.Push.ClearDepth = (float)depth / 16777216.0f;
    scene.Push.WBuffer = scene.WBuffer;
    for (const SD::Draw& draw : draws)
    {
        if (draw.Kind == SD::Draw_ClearTargets)
        {
            std::copy(std::begin(draw.ClearColor), std::end(draw.ClearColor), scene.ClearColor);
            std::copy(std::begin(draw.ClearAttr), std::end(draw.ClearAttr), scene.ClearAttr);
            scene.ClearDepth = draw.ClearDepth;
        }
        else if (draw.Program == SD::Program_ClearBitmap)
        {
            scene.Push.OffsetX = draw.BitmapOffset[0];
            scene.Push.OffsetY = draw.BitmapOffset[1];
        }
        else if (draw.Program == SD::Program_Edge)
        {
            scene.Push.PolyID = draw.EdgeClearPolyID;
            scene.Push.DepthUnbias = draw.EdgeDepthUnbias;
            scene.Push.ClearDepth = draw.EdgeClearDepth;
        }
    }
}

void ReadView(const SceneDumpInput& input, const SD::View& view, const SD::Switches& switches, const std::vector<SD::Draw>& draws, VkScene& scene)
{
    const VkSceneInput& in = input.Input;
    const auto uses = [&](uint32_t program) {
        return std::any_of(draws.begin(), draws.end(), [&](const SD::Draw& draw) { return draw.Program == program; });
    };
    scene.Width = view.ScreenW;
    scene.Height = view.ScreenH;
    scene.Scale = view.Scale;
    scene.HasPolygons = in.NumPolygons != 0;
    scene.WBuffer = scene.HasPolygons && in.Polygons[0]->WBuffer;
    scene.ClearBitmap = uses(SD::Program_ClearBitmap);
    scene.Clear0 = (in.ClearAttr1 & 0x1F0000) == 0;
    scene.EdgeMark = scene.HasPolygons && switches.EdgeMarkUsed != 0;
    scene.EdgePass = uses(SD::Program_Edge);
    scene.FogPass = uses(SD::Program_Fog);
    scene.PosFrac = view.PosFrac;
    scene.PosGrow = view.PosGrow != 0;
    scene.WideFrameY = view.WideFrameY != 0;
    scene.FrameMargin = view.FrameMargin;
    scene.FrameTop = view.FrameTop;
    scene.TargetTop = view.TargetTop;
}

// The chunk's elements into a scene's array, none when the dump lacks it; false when they don't fit.
template <class T, size_t N>
bool ReadArray(const SD::Reader& dump, uint32_t tag, T (&to)[N], u32& count)
{
    size_t size;
    const T* from = dump.Get<T>(tag, size);
    count = (u32)size;
    for (const SD::Reader::Entry& entry : dump.Chunks)
        if (entry.Header.Tag == tag && (entry.Header.Count != size || size > N))
            return false;
    if (from)
        std::copy_n(from, size, to);
    return true;
}

bool ReadPolygons(const SD::Reader& dump, const SceneDumpInput& input, VkScene& scene)
{
    size_t count;
    const auto* polygons = dump.Get<SD::DrawPolygon>(SD::Tag_DrawPolygons, count);
    if (count > std::size(scene.Polygons))
        return false;
    scene.NumPolygons = (u32)count;
    scene.FirstTranslucent = -1;
    for (u32 i = 0; i < count; i++)
    {
        const SD::DrawPolygon& from = polygons[i];
        if (from.Polygon >= input.List.size())
            return false;
        scene.Polygons[i] = {input.List[from.Polygon], from.FirstIndex, from.NumIndices, from.FirstSkirtIndex, from.NumSkirtIndices,
                             from.RenderKey, from.TexWord, from.Topology == SD::Topology_Lines, false, false,
                             VkAlphaClass_Full | VkAlphaClass_Partial};
        if (scene.FirstTranslucent < 0 && scene.Polygons[i].PolyData->Translucent)
            scene.FirstTranslucent = (int)i;
    }
    return true;
}

// ---- OpenGL's draws

bool FindBlend(const SD::TargetBlend& blend, u32& preset)
{
    if (!blend.Enable)
    {
        preset = VkBlend_Off;
        return true;
    }
    for (preset = VkBlend_Trans; preset < VkBlend_Count; preset++)
    {
        const VkBlendState& state = kVkBlendStates[preset];
        if (blend.SrcColor == state.SrcColor && blend.DstColor == state.DstColor && blend.ColorOp == SD::BlendOp_Add
            && blend.SrcAlpha == state.SrcAlpha && blend.DstAlpha == state.DstAlpha && blend.AlphaOp == state.AlphaOp)
            return true;
    }
    return false;
}

bool Replaces(const SD::TargetBlend& blend)
{
    return !blend.Enable || (blend.SrcColor == SD::Blend_One && blend.DstColor == SD::Blend_Zero && blend.ColorOp == SD::BlendOp_Add
        && blend.SrcAlpha == SD::Blend_One && blend.DstAlpha == SD::Blend_Zero && blend.AlphaOp == SD::BlendOp_Add);
}

bool FindStencil(const SD::Draw& draw, u32 polyID, u32& preset)
{
    for (preset = VkStencil_Opaque; preset <= VkStencil_Trans; preset++)
    {
        const VkStencilState& state = kVkStencilStates[preset];
        if (draw.StencilCompare == state.Compare && draw.StencilFail == state.Fail && draw.StencilDepthFail == state.DepthFail
            && draw.StencilPass == state.Pass && draw.StencilReadMask == state.ReadMask
            && draw.StencilRef == VkStencilRef((VkStencil)preset, polyID)
            && draw.StencilWriteMask == VkStencilWriteMask((VkStencil)preset, polyID))
            return true;
    }
    return false;
}

void SetStencil(VkDraw& to, VkStencil preset, u32 polyID)
{
    to.Key.Stencil = preset;
    to.StencilRef = VkStencilRef(preset, polyID);
    to.StencilReadMask = kVkStencilStates[preset].ReadMask;
    to.StencilWriteMask = VkStencilWriteMask(preset, polyID);
}

const char* ReadSceneDraw(const SD::Draw& draw, const VkScene& scene, VkDraw& to)
{
    if (draw.FirstPolygon < 0 || (u32)draw.FirstPolygon >= scene.NumPolygons || (u64)draw.First + draw.Count > scene.NumIndices)
        return "its polygon or indices aren't in the dump";
    if (!draw.DepthTest || !draw.StencilTest || draw.CullFace || draw.NoDiscard || draw.FullTwin || draw.EdgeVariant > 1)
        return "a test is off or its shader isn't in the Vulkan renderer";

    const u32 polyID = (scene.Polygons[draw.FirstPolygon].PolyData->Attr >> 24) & 0x3F;
    u32 blend, stencil;
    if (!FindBlend(draw.Blend[0], blend) || !Replaces(draw.Blend[1]))
        return "no preset has its blend state";
    if (!FindStencil(draw, polyID, stencil))
        return "no preset has its stencil state";
    if (draw.Blend[0].WriteMask != 0 && draw.Blend[0].WriteMask != 0xF)
        return "a part of the color is masked off";

    to.Key.Program = VkProgram_Scene;
    to.Key.WBuffer = draw.WBuffer;
    to.Key.Mode = draw.RenderMode;
    to.Key.EdgeMark = draw.EdgeVariant;
    to.Key.Lines = draw.Topology == SD::Topology_Lines;
    to.Key.DepthCompare = draw.DepthCompare;
    to.Key.DepthWrite = draw.DepthWrite;
    to.Key.Blend = blend;
    to.Key.ColorWrite = draw.Blend[0].WriteMask != 0;
    to.Key.AttrMask = draw.Blend[1].WriteMask;
    SetStencil(to, (VkStencil)stencil, polyID);
    to.FirstIndex = draw.First;
    to.IndexCount = draw.Count;
    to.DepthBias = draw.DepthBias;
    return nullptr;
}

const char* ReadDraw(const SD::Draw& draw, const VkScene& scene, VkDraw& to)
{
    to = {};
    to.RowTop = draw.ScissorTest ? draw.Scissor[1] : 0;
    to.RowBottom = draw.ScissorTest ? draw.Scissor[1] + draw.Scissor[3] : scene.Height;
    if (draw.Program == SD::Program_Scene)
        return ReadSceneDraw(draw, scene, to);

    to.Key.DepthCompare = VkCompare_Always;
    if (draw.Program == SD::Program_ClearBitmap)
    {
        to.Key.Program = VkProgram_ClearBitmap;
        to.Key.DepthWrite = 1;
        to.Key.ColorWrite = 1;
        to.Key.AttrMask = draw.Blend[1].WriteMask;
        SetStencil(to, VkStencil_ClearBitmap, 0);
        return nullptr;
    }
    if (draw.Kind == SD::Draw_ClearStencil && draw.ClearStencil == 0 && draw.StencilWriteMask == 0x80)
    {
        to.Key.Program = VkProgram_StencilClear;
        SetStencil(to, VkStencil_MaskClear, 0);
        return nullptr;
    }
    return "the Vulkan renderer has no such clear";
}

// Whether the draw belongs in the draw list and does anything; the plain clear plane and the final pass aren't in it.
bool IsListed(const SD::Draw& draw)
{
    if (draw.Kind == SD::Draw_ClearTargets || draw.Program == SD::Program_Edge || draw.Program == SD::Program_Fog)
        return false;
    if (draw.ScissorTest && draw.Scissor[3] <= 0)
        return false;
    return draw.Kind != SD::Draw_Indexed || draw.Count != 0;
}

std::string ReadDraws(const std::vector<SD::Draw>& draws, GLScene& gl)
{
    constexpr uint32_t LAST_PASS[SD::Stage_Count] =
        {SD::Pass_Clear, SD::Pass_Skirt, SD::Pass_Clear0, SD::Pass_Translucent, SD::Pass_Translucent, SD::Pass_Translucent};
    gl.Draws.NumDraws = 0;
    std::fill(std::begin(gl.StageDraws), std::end(gl.StageDraws), 0);
    for (size_t i = 0; i < draws.size(); i++)
    {
        if (!IsListed(draws[i]))
            continue;
        if (gl.Draws.NumDraws >= VkDrawList::MaxDraws)
            return "OpenGL made more draws than a VkDrawList holds";
        if (const char* problem = ReadDraw(draws[i], gl.Scene, gl.Draws.Draws[gl.Draws.NumDraws]))
            return Format("OpenGL's draw %zu: %s", i, problem);
        gl.Draws.NumDraws++;
        for (uint32_t stage = 0; stage < SD::Stage_Count; stage++)
            if (draws[i].Pass <= LAST_PASS[stage])
                gl.StageDraws[stage] = gl.Draws.NumDraws;
    }
    return {};
}

// ---- comparing the parts

struct Field
{
    const char* Name;
    size_t Offset, Size;
};

constexpr Field VERTEX_FIELDS[] =
{
    {"x", 0, 2}, {"y", 2, 2}, {"z", 4, 2}, {"w", 6, 2}, {"color", 8, 4}, {"texture s", 12, 2}, {"texture t", 14, 2},
    {"attributes", 16, 4}, {"texture word", 20, 4}, {"texture attributes", 24, 4},
};

constexpr Field CONFIG_FIELDS[] =
{
    {"screen size", 0, 8}, {"DISP3DCNT", 8, 4}, {"toon colors", 16, 512}, {"edge colors", 528, 128}, {"fog color", 656, 16},
    {"fog densities", 672, 544}, {"fog offset", 1216, 4}, {"fog shift", 1220, 4}, {"position scale", 1224, 4},
};

uint32_t Read(const void* data, size_t offset, size_t size)
{
    uint32_t value = 0;
    memcpy(&value, (const uint8_t*)data + offset, std::min<size_t>(size, 4));
    return value;
}

// The first drawn polygon whose own or skirt's triangles use the vertex, -1 for none.
int PolygonOf(const VkScene& gl, u32 vertex, bool& skirt)
{
    const auto uses = [&](u64 first, u32 count) {
        if (first + count > gl.NumIndices)
            return false;
        const u16* end = gl.Indices + first + count;
        return std::find(gl.Indices + first, end, (u16)vertex) != end;
    };
    for (int pass = 0; pass < 2; pass++)
    {
        skirt = pass == 1;
        for (u32 i = 0; i < gl.NumPolygons; i++)
        {
            const VkScenePolygon& polygon = gl.Polygons[i];
            if (skirt ? uses(polygon.FirstSkirtIndex, polygon.NumSkirtIndices) : uses(polygon.FirstIndex, polygon.NumIndices))
                return (int)i;
        }
    }
    return -1;
}

void CompareVertices(const VkScene& gl, const VkScene& vulkan, std::vector<PartDifference>& out)
{
    size_t different[2] {};
    std::string first[2];
    for (u32 i = 0; i < std::min(gl.NumVertices, vulkan.NumVertices); i++)
    {
        const VkSceneVertex& a = gl.Vertices[i];
        const VkSceneVertex& b = vulkan.Vertices[i];
        if (SameBytes(a, b))
            continue;
        bool skirt;
        const int polygon = PolygonOf(gl, i, skirt);
        if (different[skirt]++)
            continue;
        first[skirt] = Format("vertex %u of polygon %d", i, polygon);
        for (const Field& field : VERTEX_FIELDS)
            if (const u32 x = Read(&a, field.Offset, field.Size), y = Read(&b, field.Offset, field.Size); x != y)
                first[skirt] += Format(", %s 0x%x, not 0x%x", field.Name, y, x);
    }
    if (different[0])
        out.push_back({SCENE_FILE, Format("%zu vertices differ: ", different[0]) + first[0]});
    if (different[1])
        out.push_back({EDGES_FILE, Format("%zu skirt vertices differ: ", different[1]) + first[1]});
    if (gl.NumVertices != vulkan.NumVertices)
        out.push_back({gl.PosGrow ? EDGES_FILE : SCENE_FILE, Format("%u vertices, not %u", vulkan.NumVertices, gl.NumVertices)});
}

void CompareIndices(const VkScene& gl, const VkScene& vulkan, std::vector<PartDifference>& out)
{
    u32 polygonIndices = 0;
    for (u32 i = 0; i < gl.NumPolygons; i++)
        polygonIndices += gl.Polygons[i].NumIndices;
    if (gl.NumIndices != vulkan.NumIndices)
        out.push_back({gl.PosGrow ? EDGES_FILE : SCENE_FILE, Format("%u indices, not %u", vulkan.NumIndices, gl.NumIndices)});
    for (u32 i = 0; i < std::min(gl.NumIndices, vulkan.NumIndices); i++)
    {
        if (gl.Indices[i] == vulkan.Indices[i])
            continue;
        out.push_back({i < polygonIndices ? SCENE_FILE : EDGES_FILE, Format("index %u is %u, not %u", i, vulkan.Indices[i], gl.Indices[i])});
        break;
    }
}

void CompareEdges(const VkScene& gl, const VkScene& vulkan, std::vector<PartDifference>& out)
{
    if (!gl.EdgeMark)
        return;
    for (u32 i = 0; i < std::min(gl.NumVertices, vulkan.NumVertices); i++)
    {
        if (gl.EdgeInfo[i] == vulkan.EdgeInfo[i])
            continue;
        bool skirt;
        const int polygon = PolygonOf(gl, i, skirt);
        out.push_back({EDGES_FILE, Format("vertex %u of polygon %d%s has edge info 0x%x, not 0x%x", i, polygon, skirt ? "'s skirt" : "",
                                          vulkan.EdgeInfo[i], gl.EdgeInfo[i])});
        break;
    }
    if (gl.NumEdges != vulkan.NumEdges)
        out.push_back({EDGES_FILE, Format("%u edges, not %u", vulkan.NumEdges, gl.NumEdges)});
    for (u32 i = 0; i < std::min(gl.NumEdges, vulkan.NumEdges); i++)
    {
        const VkSceneEdge& a = gl.Edges[i];
        const VkSceneEdge& b = vulkan.Edges[i];
        if (SameBytes(a, b))
            continue;
        out.push_back({EDGES_FILE, Format("edge %u is %.9g %.9g %.9g %.9g, not %.9g %.9g %.9g %.9g", i, b.X, b.Y, b.Offset, b.Pad,
                                          a.X, a.Y, a.Offset, a.Pad)});
        break;
    }
}

void ComparePolygons(const VkScene& gl, const VkScene& vulkan, std::vector<PartDifference>& out)
{
    if (gl.NumPolygons != vulkan.NumPolygons)
        out.push_back({SCENE_FILE, Format("%u polygons to draw, not %u", vulkan.NumPolygons, gl.NumPolygons)});
    for (u32 i = 0; i < std::min(gl.NumPolygons, vulkan.NumPolygons); i++)
    {
        const VkScenePolygon& a = gl.Polygons[i];
        const VkScenePolygon& b = vulkan.Polygons[i];
        if (a.PolyData != b.PolyData || a.FirstIndex != b.FirstIndex || a.NumIndices != b.NumIndices || a.RenderKey != b.RenderKey
            || a.TexWord != b.TexWord || a.Lines != b.Lines)
        {
            out.push_back({SCENE_FILE, Format("polygon %u%s: indices %u + %u, key 0x%x, texture word 0x%x, lines %d, not %u + %u, 0x%x, 0x%x, %d", i,
                                              a.PolyData == b.PolyData ? "" : " is another one", b.FirstIndex, b.NumIndices, b.RenderKey, b.TexWord,
                                              b.Lines, a.FirstIndex, a.NumIndices, a.RenderKey, a.TexWord, a.Lines)});
            break;
        }
        if (a.NumSkirtIndices != b.NumSkirtIndices || (a.NumSkirtIndices && a.FirstSkirtIndex != b.FirstSkirtIndex))
        {
            out.push_back({EDGES_FILE, Format("polygon %u: skirt indices %u + %u, not %u + %u", i, b.FirstSkirtIndex, b.NumSkirtIndices,
                                              a.FirstSkirtIndex, a.NumSkirtIndices)});
            break;
        }
    }
}

void CompareConstants(const VkScene& gl, const VkScene& vulkan, std::vector<PartDifference>& out)
{
    for (const Field& field : CONFIG_FIELDS)
    {
        for (size_t at = field.Offset; at < field.Offset + field.Size; at += 4)
        {
            const u32 a = Read(&gl.Config, at, 4), b = Read(&vulkan.Config, at, 4);
            if (a == b)
                continue;
            out.push_back({SCENE_FILE, Format("config: %s, byte %zu, is 0x%08x, not 0x%08x", field.Name, at, b, a)});
            break;
        }
    }

    const auto number = [&](const char* name, double a, double b) {
        if (a != b)
            out.push_back({SCENE_FILE, Format("%s is %.10g, not %.10g", name, b, a)});
    };
    number("Push.Scale", gl.Push.Scale, vulkan.Push.Scale);
    number("Push.PolyID", gl.Push.PolyID, vulkan.Push.PolyID);
    if (gl.EdgePass)
    {
        number("Push.DepthUnbias", gl.Push.DepthUnbias, vulkan.Push.DepthUnbias);
        number("Push.ClearDepth", gl.Push.ClearDepth, vulkan.Push.ClearDepth);
    }
    if (gl.ClearBitmap)
    {
        number("Push.OffsetX", gl.Push.OffsetX, vulkan.Push.OffsetX);
        number("Push.OffsetY", gl.Push.OffsetY, vulkan.Push.OffsetY);
        return;
    }
    for (int i = 0; i < 4; i++)
    {
        number("ClearColor", gl.ClearColor[i], vulkan.ClearColor[i]);
        number("ClearAttr", gl.ClearAttr[i], vulkan.ClearAttr[i]);
    }
    number("ClearDepth", gl.ClearDepth, vulkan.ClearDepth);
}

void CompareFlags(const VkScene& gl, const VkScene& vulkan, std::vector<PartDifference>& out)
{
    const auto number = [&](const char* name, int a, int b) {
        if (a != b)
            out.push_back({SCENE_FILE, Format("%s is %d, not %d", name, b, a)});
    };
    number("Width", gl.Width, vulkan.Width);
    number("Height", gl.Height, vulkan.Height);
    number("Scale", gl.Scale, vulkan.Scale);
    number("HasPolygons", gl.HasPolygons, vulkan.HasPolygons);
    number("ClearBitmap", gl.ClearBitmap, vulkan.ClearBitmap);
    number("Clear0", gl.Clear0, vulkan.Clear0);
    // without polygons nothing reads the rest
    if (!gl.HasPolygons)
        return;
    number("WBuffer", gl.WBuffer, vulkan.WBuffer);
    number("EdgeMark", gl.EdgeMark, vulkan.EdgeMark);
    number("EdgePass", gl.EdgePass, vulkan.EdgePass);
    number("FogPass", gl.FogPass, vulkan.FogPass);
    number("PosFrac", gl.PosFrac, vulkan.PosFrac);
    number("PosGrow", gl.PosGrow, vulkan.PosGrow);
    number("WideFrameY", gl.WideFrameY, vulkan.WideFrameY);
    number("FrameMargin", gl.FrameMargin, vulkan.FrameMargin);
    number("FrameTop", gl.FrameTop, vulkan.FrameTop);
    number("TargetTop", gl.TargetTop, vulkan.TargetTop);
    number("FirstTranslucent", gl.FirstTranslucent, vulkan.FirstTranslucent);
}

// All of a draw as text, to compare and print, less what can't matter.
std::string DrawText(const VkDraw& draw)
{
    const VkPipelineKey& key = draw.Key;
    // attribute A is reserved, and the clear plane's is 0 written or not
    const u32 attrMask = key.Program == VkProgram_ClearBitmap ? key.AttrMask & ~VkAttrMask_Tag : key.AttrMask;
    return Format("program %u, rows %d to %d, stencil preset %u ref 0x%x read 0x%x write 0x%x", key.Program, draw.RowTop, draw.RowBottom,
                  key.Stencil, draw.StencilRef, draw.StencilReadMask, draw.StencilWriteMask)
        + Format(", depth compare %u write %u, blend %u, color write %u, attribute mask 0x%x", key.DepthCompare, key.DepthWrite, key.Blend,
                 key.ColorWrite, attrMask)
        + Format(", W-buffer %u, mode %u, edge marking %u, no discard %u, lines %u, unused %u", key.WBuffer, key.Mode, key.EdgeMark, key.NoDiscard,
                 key.Lines, key.Unused)
        + Format(", indices %u + %u, bias %g", draw.FirstIndex, draw.IndexCount, draw.DepthBias);
}

}

uint32_t PixelDistance(uint32_t kind, uint32_t a, uint32_t b)
{
    if (kind == SD::Image_Depth || kind == SD::Image_Stencil)
        return a > b ? a - b : b - a;
    int distance = 0;
    for (int shift = 0; shift < 32; shift += 8)
        distance = std::max(distance, std::abs((int)(a >> shift & 0xFF) - (int)(b >> shift & 0xFF)));
    return (uint32_t)distance;
}

ImageDifference CompareImages(const Pixels& gl, const Pixels& vulkan, int width, int height, uint32_t kind, uint32_t tolerance)
{
    ImageDifference d;
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            const size_t at = (size_t)y * width + x;
            if (gl[at] == vulkan[at])
                continue;
            if (!d.Count)
            {
                d.FirstX = d.Left = d.Right = x;
                d.FirstY = d.Top = y;
                d.FirstGL = gl[at];
                d.FirstVulkan = vulkan[at];
            }
            const uint32_t distance = PixelDistance(kind, gl[at], vulkan[at]);
            d.Count++;
            d.Over += distance > tolerance;
            d.Max = std::max(d.Max, distance);
            d.Left = std::min(d.Left, x);
            d.Right = std::max(d.Right, x);
            d.Bottom = y;
        }
    }
    return d;
}

bool ReadImage(const SD::Reader& dump, uint32_t stage, uint32_t kind, Pixels& pixels)
{
    const auto* view = dump.GetOne<SD::View>(SD::Tag_View);
    const size_t count = view ? (size_t)view->ScreenW * (size_t)view->ScreenH : 0;
    const auto convert = [&](const auto* image, auto&& toNumber) {
        if (!image)
            return false;
        pixels.resize(count);
        std::transform(image, image + count, pixels.begin(), toNumber);
        return true;
    };
    if (kind == SD::Image_Depth)
        return convert(dump.GetImage<float>(stage, kind), SD::Depth24);
    if (kind == SD::Image_Stencil)
        return convert(dump.GetImage<uint8_t>(stage, kind), [](uint8_t value) { return (uint32_t)value; });
    return convert(dump.GetImage<uint32_t>(stage, kind), [](uint32_t color) { return color; });
}

bool ReadCapture(const SD::Reader& dump, Pixels& pixels)
{
    size_t count;
    const uint32_t* capture = dump.Get<uint32_t>(SD::Tag_Capture, count);
    if (count != 256 * 192)
        return false;
    pixels.resize(count);
    std::transform(capture, capture + count, pixels.begin(), [](uint32_t c) {
        return ((c & 0xFC) << 16 | (c & 0xFC00) | (c & 0xFC0000) >> 16) >> 2 | (c & 0xF8000000) >> 3;
    });
    return true;
}

bool WriteDifferencePng(const std::string& path, const Pixels& gl, const Pixels& vulkan, int width, int height, uint32_t kind)
{
    std::vector<uint8_t> rows;
    rows.reserve((size_t)height * ((size_t)width * 9 + 1));
    for (int y = 0; y < height; y++)
    {
        const size_t row = (size_t)y * width;
        rows.push_back(0);
        for (int x = 0; x < width; x++)
            PutPixel(rows, kind, gl[row + x]);
        for (int x = 0; x < width; x++)
            PutPixel(rows, kind, vulkan[row + x]);
        for (int x = 0; x < width; x++)
        {
            const uint32_t distance = PixelDistance(kind, gl[row + x], vulkan[row + x]);
            rows.insert(rows.end(), 3, distance ? (uint8_t)std::min(127 + distance, 255u) : 0);
        }
    }

    std::vector<uint8_t> header;
    PutBig(header, (uint32_t)width * 3);
    PutBig(header, (uint32_t)height);
    header.insert(header.end(), {8, 2, 0, 0, 0});
    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    PutChunk(png, "IHDR", header);
    PutChunk(png, "IDAT", Store(rows));
    PutChunk(png, "IEND", {});

    FILE* file = fopen(path.c_str(), "wb");
    if (!file)
        return false;
    const bool written = fwrite(png.data(), 1, png.size(), file) == png.size();
    return fclose(file) == 0 && written;
}

std::string ReadGLScene(const SD::Reader& dump, const SceneDumpInput& input, GLScene& gl)
{
    const auto* view = dump.GetOne<SD::View>(SD::Tag_View);
    const auto* switches = dump.GetOne<SD::Switches>(SD::Tag_Switches);
    const auto* config = dump.GetOne<VkSceneConfig>(SD::Tag_GLConfig);
    size_t numDraws;
    const auto* drawChunk = dump.Get<SD::Draw>(SD::Tag_Draws, numDraws);
    if (!view || !switches || !config || !drawChunk)
        return "the dump lacks a part of OpenGL's scene";
    const std::vector<SD::Draw> draws(drawChunk, drawChunk + numDraws);

    VkScene& scene = gl.Scene;
    memset((void*)&scene, 0, sizeof(scene));
    scene.Config = *config;
    ReadView(input, *view, *switches, draws, scene);
    ReadConstants(input, draws, scene);
    u32 numEdgeInfo;
    if (!ReadPolygons(dump, input, scene) || !ReadArray(dump, SD::Tag_GLVertices, scene.Vertices, scene.NumVertices)
        || !ReadArray(dump, SD::Tag_GLEdgeInfo, scene.EdgeInfo, numEdgeInfo) || !ReadArray(dump, SD::Tag_GLEdges, scene.Edges, scene.NumEdges)
        || !ReadArray(dump, SD::Tag_GLIndices, scene.Indices, scene.NumIndices) || (scene.EdgeMark && numEdgeInfo != scene.NumVertices))
        return "OpenGL's scene in the dump doesn't fit a VkScene";
    if (std::any_of(scene.Indices, scene.Indices + scene.NumIndices, [&](u16 index) { return index >= scene.NumVertices; }))
        return "an index in the dump goes past the vertices";
    return ReadDraws(draws, gl);
}

uint32_t DropStrayIndices(GLScene& gl)
{
    VkScene& scene = gl.Scene;
    // how many indices before each one go
    std::vector<u32> gone(scene.NumIndices + 1);
    for (u32 i = 0; i < scene.NumPolygons; i++)
    {
        VkScenePolygon& polygon = scene.Polygons[i];
        if (!polygon.Lines || polygon.NumIndices != 1 || polygon.FirstIndex >= scene.NumIndices)
            continue;
        gone[polygon.FirstIndex + 1] = 1;
        polygon.NumIndices = 0;
    }
    for (u32 i = 0; i < scene.NumIndices; i++)
    {
        const bool stray = gone[i + 1] != 0;
        gone[i + 1] = gone[i] + stray;
        if (!stray)
            scene.Indices[i - gone[i]] = scene.Indices[i];
    }
    const u32 count = gone[scene.NumIndices];
    const auto before = [&](u32 index) { return gone[std::min(index, scene.NumIndices)]; };
    for (u32 i = 0; i < scene.NumPolygons; i++)
    {
        scene.Polygons[i].FirstIndex -= before(scene.Polygons[i].FirstIndex);
        scene.Polygons[i].FirstSkirtIndex -= before(scene.Polygons[i].FirstSkirtIndex);
    }
    // a draw of nothing but such lines goes too
    u32 kept = 0;
    std::vector<u32> keptBefore(gl.Draws.NumDraws + 1);
    for (u32 i = 0; i < gl.Draws.NumDraws; i++)
    {
        VkDraw draw = gl.Draws.Draws[i];
        const u32 end = draw.FirstIndex + draw.IndexCount;
        draw.FirstIndex -= before(draw.FirstIndex);
        draw.IndexCount = end - before(end) - draw.FirstIndex;
        if (draw.IndexCount || !gl.Draws.Draws[i].IndexCount)
            gl.Draws.Draws[kept++] = draw;
        keptBefore[i + 1] = kept;
    }
    for (uint32_t& end : gl.StageDraws)
        end = keptBefore[end];
    gl.Draws.NumDraws = kept;
    scene.NumIndices -= count;
    return count;
}

std::vector<PartDifference> CompareScenes(const VkScene& gl, const VkScene& vulkan)
{
    std::vector<PartDifference> out;
    CompareFlags(gl, vulkan, out);
    CompareConstants(gl, vulkan, out);
    ComparePolygons(gl, vulkan, out);
    CompareVertices(gl, vulkan, out);
    CompareIndices(gl, vulkan, out);
    CompareEdges(gl, vulkan, out);
    return out;
}

std::vector<PartDifference> CompareDraws(const VkDrawList& gl, const VkDrawList& vulkan)
{
    std::vector<PartDifference> out;
    if (gl.NumDraws != vulkan.NumDraws)
        out.push_back({DRAWS_FILE, Format("%u draws, not %u", vulkan.NumDraws, gl.NumDraws)});
    size_t different = 0;
    std::string first;
    for (u32 i = 0; i < std::min(gl.NumDraws, vulkan.NumDraws); i++)
    {
        const std::string a = DrawText(gl.Draws[i]), b = DrawText(vulkan.Draws[i]);
        if (a != b && !different++)
            first = Format("draw %u\n      Vulkan ", i) + b + "\n      OpenGL " + a;
    }
    if (different)
        out.push_back({DRAWS_FILE, Format("%zu draws differ, the first is ", different) + first});
    return out;
}
