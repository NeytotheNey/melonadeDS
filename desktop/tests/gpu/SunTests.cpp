// The core's sun shadows for Vulkan (GPU3D_Vulkan_Sun.cpp) against OpenGL's own, vertex for vertex; it needs no GPU, only the core's OpenGL
// renderer, whose private functions it calls (-fno-access-control) on zeroed memory, as a real one needs a context
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

#include "GPU.h"
#include "GPU3D_OpenGL.h"
#include "GPU3D_Vulkan_Scene.h"
#include "Test.h"
#include "WideMelon.h"

// Copies, as linking the ones in GPU3D_OpenGL.cpp takes the whole emulator and its frontend.
namespace melonDS
{

u32 GLRenderer::HiresToPos(s32 scaled) const
{
    if (PosSub)
        return (((u32)scaled << PosFrac) + (8u >> PosFrac)) >> 4;
    return ((u32)scaled >> 4) << PosFrac;
}

u32 GLRenderer::WideVertexX(s32 hiresx) const
{
    return HiresToPos(std::max(hiresx + WideXAdjust, 0) * ScaleFactor);
}

u32 GLRenderer::WideVertexY(s32 hiresy) const
{
    return HiresToPos(std::max(hiresy + WideYAdjust, 0) * ScaleFactor);
}

// only for the drawing
void GLRenderer::SetDepthBias(float) {}

}

namespace Tests
{

namespace
{

using namespace melonDS;

struct Free
{
    void operator()(void* memory) const { std::free(memory); }
};
template <class T>
using Zeroed = std::unique_ptr<T, Free>;
template <class T>
Zeroed<T> MakeZeroed() { return Zeroed<T>((T*)std::calloc(1, sizeof(T))); }

// A frame of polygons under a few cameras, random but mostly sprites that stand in front of the camera.
struct RandomScene
{
    std::mt19937 Random;
    std::vector<Vertex> Vertices;
    std::vector<Polygon> Polygons;
    std::vector<const Polygon*> List;
    std::vector<u8> Texture = std::vector<u8>(512*1024 + 1);
    u16 Toon[32] {}, Edge[8] {};
    u8 FogDensity[34] {};
    SunShadows Sun;
    GPU3D::SceneCamera Camera;
    GPU3D::CameraTable Cameras;
    VkSceneInput Input;

    explicit RandomScene(u32 seed) : Random(seed) {}

    int Int(int from, int to) { return std::uniform_int_distribution<int>(from, to)(Random); }
    double Real(double from, double to) { return std::uniform_real_distribution<double>(from, to)(Random); }

    void SetView()
    {
        const bool wide = Int(0, 1);
        Input.RenderViewWidth = wide ? 256 + 2 * Int(0, 128) : 256;
        Input.RenderViewMargin = wide ? Int(0, 40) : 0;
        Input.RenderViewShiftX = wide ? Int(-20, 20) : 0;
        Input.RenderViewShiftY = Input.RenderViewMargin ? Int(-10, 10) : 0;
        const bool same = Int(0, 3) != 0;
        Input.TargetWidth = same || !wide ? Input.RenderViewWidth : 256 + 2 * Int(0, 128);
        Input.TargetMargin = same || !wide ? Input.RenderViewMargin : Int(0, 40);
        Input.TargetShiftX = same || !wide ? Input.RenderViewShiftX : Int(-20, 20);
        Input.TargetShiftY = same || !wide ? Input.RenderViewShiftY : 0;
        Input.Scale = Int(1, 8);
        Input.Seams = Int(0, 3);
    }

    void SetCameras()
    {
        Cameras.Count = 4;
        for (u32 i = 0; i < Cameras.Count; i++)
        {
            GPU3D::CameraCount& camera = Cameras.Cameras[i];
            camera = {};
            const double focal = Real(1.0, 3.0), near = Real(1.0, 8.0), far = Real(200.0, 800.0);
            camera.Proj[0] = (s32)(focal * 0.75 * 4096);
            camera.Proj[5] = (s32)(focal * 4096);
            camera.Proj[10] = (s32)(-(far + near) / (far - near) * 4096);
            camera.Proj[11] = -4096;
            camera.Proj[14] = (s32)(-2 * far * near / (far - near) * 4096);
            const u32 viewport[6] = {0, 191, 255, 0, 256, 192};
            std::copy_n(viewport, 6, camera.Viewport);
        }
        // one that can't be used
        if (Int(0, 1))
            Cameras.Cameras[3].Viewport[4] = 128;
        else
            Cameras.Cameras[3].Proj[11] = 0;
        std::copy_n(Cameras.Cameras[0].Proj, 16, Camera.Proj);
        std::copy_n(Cameras.Cameras[0].Viewport, 6, Camera.Viewport);
        Camera.Index = 0;
        Camera.Valid = true;
    }

    void AddPolygon(int index, bool crowded)
    {
        Polygon& polygon = Polygons[index];
        polygon = {};
        polygon.NumVertices = crowded ? 10 : Int(0, 5) ? 4 : Int(3, 10);
        polygon.Camera = (u8)Int(0, 4);
        polygon.Type = Int(0, 30) == 0;
        polygon.Translucent = Int(0, 2) == 0;
        polygon.IsShadowMask = Int(0, 30) == 0;
        polygon.IsShadow = Int(0, 30) == 0;
        polygon.FacingView = Int(0, 1);
        polygon.PreciseDepth = Int(0, 1);
        polygon.Attr = (u32)Int(0, 0x7FFFFFFF);
        if (Int(0, 1))
            polygon.Attr |= 31 << 16;
        polygon.TexParam = (u32)Random();
        // small textures, whose feet get looked for
        if (Int(0, 3))
            polygon.TexParam &= ~((4u << 20) | (4u << 23));
        polygon.TexPalette = (u32)Int(0, 0x1FFF);

        const GPU3D::CameraCount& camera = Cameras.Cameras[std::min<u32>(polygon.Camera, Cameras.Count - 1)];
        const double x = Real(-60, 60), y = Real(-60, 60), z = Real(-150, Int(0, 5) ? -10 : 10);
        const double width = Real(0, 40), height = Real(0, 40), lean = Real(-1, 1);
        for (u32 j = 0; j < polygon.NumVertices; j++)
        {
            Vertex& vertex = Vertices[index * 10 + j];
            vertex = {};
            const double angle = (j + 0.5) * 2 * std::numbers::pi / polygon.NumVertices, across = std::cos(angle), up = std::sin(angle);
            const double view[4] = {x + across * width, y + up * height, z + up * height * lean, 1};
            double clip[4] {};
            for (int c = 0; c < 4; c++)
                for (int r = 0; r < 4; r++)
                    clip[c] += view[r] * camera.Proj[r * 4 + c];
            vertex.Position[0] = WideMelon::ProjectX((s32)clip[0], (s32)clip[3], Input.RenderViewWidth, Input.RenderViewShiftX);
            vertex.Position[1] = (s32)(clip[1] * 192 / (192 + 2 * Input.RenderViewMargin));
            vertex.Position[2] = (s32)clip[2];
            vertex.Position[3] = (s32)clip[3];
            vertex.Clipped = Int(0, 5) == 0;
            for (s32& color : vertex.FinalColor)
                color = Int(0, 0x1FF);
            vertex.TexCoords[0] = (s16)(across * 8 * TextureWidth(polygon.TexParam) + Int(-20, 600));
            vertex.TexCoords[1] = (s16)(-up * 8 * TextureHeight(polygon.TexParam) + Int(-20, 600));
            vertex.HiresPosition[0] = Int(0, 0xFFF);
            vertex.HiresPosition[1] = Int(0, 0xBFF);
            polygon.Vertices[j] = &vertex;
            polygon.FinalZ[j] = Int(0, 0xFFFFFF);
            polygon.FinalW[j] = Int(1, 0xFFFF);
        }
        List[index] = &polygon;
    }

    void Build(int numPolygons, bool crowded)
    {
        SetView();
        SetCameras();
        Vertices.resize(numPolygons * 10);
        Polygons.resize(numPolygons);
        List.resize(numPolygons);
        // mostly see-through, so that a sprite's lowest rows can be empty
        for (u8& texel : Texture)
            texel = Int(0, 15) ? 0 : (u8)Random();
        for (int i = 0; i < numPolygons; i++)
            AddPolygon(i, crowded);

        Sun.On = true;
        Sun.Direction = {(float)Real(-1, 1), (float)Real(-0.1, 1), (float)Real(-1, 1)};
        Sun.Up = {(float)Real(-0.2, 0.2), 1, (float)Real(-0.5, 0.5)};
        Input.Polygons = List.data();
        Input.NumPolygons = (u32)numPolygons;
        Input.DispCnt = Int(0, 5) ? 1 : 0;
        Input.ToonTable = Toon;
        Input.EdgeTable = Edge;
        Input.FogDensityTable = FogDensity;
        Input.DepthWanted = true;
        Input.TagCamera = 0;
        Input.Camera = &Camera;
        Input.Cameras = &Cameras;
        Input.TextureMemory = Texture.data();
    }
};

// What GLRenderer::RenderFrame has set when it builds the sun shadows; scene is without them.
void SetUpOpenGL(GLRenderer& gl, GPU& gpu, RandomScene& random, const VkScene& scene)
{
    const VkSceneInput& input = random.Input;
    GPU3D& gpu3d = gpu.GPU3D;
    gpu3d.RenderCamera = random.Camera;
    gpu3d.RenderCameras = random.Cameras;
    gpu3d.RenderDispCnt = input.DispCnt;
    gpu3d.RenderViewWidth = input.RenderViewWidth;
    gpu3d.RenderViewMargin = input.RenderViewMargin;
    gpu3d.RenderViewShiftX = input.RenderViewShiftX;
    gpu3d.RenderViewShiftY = input.RenderViewShiftY;
    std::copy_n(random.Texture.data(), sizeof(gpu.VRAMFlat_Texture), gpu.VRAMFlat_Texture);

    gl.Sun = random.Sun;
    gl.TagCamera = input.TagCamera;
    gl.TargetWidth = input.TargetWidth;
    gl.TargetMargin = input.TargetMargin;
    gl.TargetShiftX = input.TargetShiftX;
    gl.TargetShiftY = input.TargetShiftY;
    gl.ScaleFactor = input.Scale;
    // as GLRenderer::FillShaderConfig
    gl.WideFrame = gl.TargetWidth != 256 || input.RenderViewWidth != 256;
    gl.WideXAdjust = (gl.TargetLeft() - ((input.RenderViewWidth - 256) / 2 + input.RenderViewShiftX)) * 16;
    gl.WideFrameY = gl.TargetMargin != 0 || input.RenderViewMargin != 0;
    gl.FrameMargin = input.RenderViewMargin;
    gl.FrameTop = gl.FrameMargin + input.RenderViewShiftY;
    gl.WideYAdjust = (gl.TargetTop() - gl.FrameTop) * 16;
    gl.PosSub = (input.Seams & 1) != 0;
    gl.PosFrac = scene.PosFrac;

    for (u32 i = 0; i < scene.NumPolygons; i++)
    {
        gl.PolygonList[i].PolyData = const_cast<Polygon*>(scene.Polygons[i].PolyData);
        gl.PolygonList[i].TexWord = scene.Polygons[i].TexWord;
    }
    gl.NumVertices = scene.NumVertices;
    gl.NumIndices = scene.NumIndices;
}

// Whether each mode draws the same indices, each once.
bool SameDraws(const GLRenderer& gl, const VkScene& scene)
{
    std::vector<u8> expected[2] {std::vector<u8>(kVkMaxIndices), std::vector<u8>(kVkMaxIndices)}, drawn[2] = {expected[0], expected[1]};
    for (int i = 0; i < gl.NumSunShadows; i++)
    {
        const GLRenderer::SunShadow& shadow = gl.SunShadowList[i];
        std::fill_n(&expected[0][shadow.IndicesOffset], shadow.NumIndices, shadow.Opaque);
        std::fill_n(&expected[1][shadow.IndicesOffset], shadow.NumIndices, shadow.Trans);
    }
    for (u32 i = 0; i < scene.NumSunDraws; i++)
        for (u32 j = 0; j < scene.SunDraws[i].NumIndices; j++)
            drawn[scene.SunDraws[i].Mode == VkRenderMode_Translucent][scene.SunDraws[i].FirstIndex + j]++;
    return expected[0] == drawn[0] && expected[1] == drawn[1];
}

// Whether both make the same of a random frame; adds up its shadows, and the frames whose vertices ran out.
bool SameAsOpenGL(GLRenderer& gl, GPU& gpu, u32 seed, bool crowded, int& shadows, int& full)
{
    RandomScene random(seed);
    random.Build(crowded ? PolygonRAMSize : 60, crowded);
    static const auto plain = std::make_unique<VkScene>(), scene = std::make_unique<VkScene>();
    BuildVkScene(random.Input, *plain);
    SetUpOpenGL(gl, gpu, random, *plain);
    gl.BuildSunShadows(gpu, (int)plain->NumPolygons);
    random.Input.Sun = &random.Sun;
    BuildVkScene(random.Input, *scene);

    shadows += gl.NumSunShadows;
    full += scene->NumVertices > kVkMaxVertices - 16;
    const u32 first = plain->NumVertices, firstIndex = plain->NumIndices;
    const bool same = gl.NumVertices == scene->NumVertices && gl.NumIndices == scene->NumIndices
        && memcmp(&gl.VertexBuffer[first * 7], &scene->Vertices[first], (scene->NumVertices - first) * sizeof(VkSceneVertex)) == 0
        && std::equal(&scene->Indices[firstIndex], &scene->Indices[scene->NumIndices], &gl.IndexBuffer[firstIndex])
        && memcmp(plain->Vertices, scene->Vertices, first * sizeof(VkSceneVertex)) == 0 && SameDraws(gl, *scene);
    if (!same)
        std::printf("seed %u: %u and %u vertices, %u and %u indices\n", seed, gl.NumVertices, scene->NumVertices, gl.NumIndices, scene->NumIndices);
    return same;
}

}

TEST(VulkanSun, IsOpenGLs)
{
    const auto gl = MakeZeroed<GLRenderer>();
    const auto gpu = MakeZeroed<GPU>();
    int shadows = 0, full = 0;
    for (u32 seed = 0; seed < 2000; seed++)
        CHECK(SameAsOpenGL(*gl, *gpu, seed, false, shadows, full));
    CHECK(shadows > 2000 && !full);
    // more vertices than there is room for
    int crowded = 0;
    for (u32 seed = 0; seed < 20; seed++)
        CHECK(SameAsOpenGL(*gl, *gpu, seed, true, crowded, full));
    CHECK(full > 0);
    std::printf("sun shadows: %d in small frames, %d in crowded ones, %d of them full\n", shadows, crowded, full);
}

}
