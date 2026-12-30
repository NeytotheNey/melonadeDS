// vkreplay: draws dumped 3D frames (SceneDumpFormat.h) with the core's Vulkan renderer parts and compares all they make with OpenGL's
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <utility>

#include "Compare.h"
#include "GPU3D_Vulkan_DrawList.h"
#include "GPU3D_Vulkan_Scene.h"
#include "GPU3D_Vulkan_TexScan.h"
#include "GPU3D_Vulkan_TexelHeap.h"
#include "GpuReplay.h"
#include "SceneDumpInput.h"

using namespace melonDS;
namespace SD = SceneDump;

// the core's parts that share images with OpenGL ask for it, but nothing here does that
void* PcGl_GetProcAddress(const char* name)
{
    return nullptr;
}

namespace
{

constexpr const char* STAGE_NAMES[SD::Stage_Count] = {"clear", "opaque", "clear0", "translucent", "edge", "final"};
constexpr const char* KIND_NAMES[SD::Image_Count] = {"color", "attributes", "depth", "stencil"};
constexpr const char* USAGE = R"(usage: vkreplay [options] FILE|FOLDER...
Draws dumped 3D frames with Vulkan and compares every step with OpenGL's. MELONADE_VK_GPU picks the GPU by its number,
MELONADE_VK_DEPTH_RANGE the best VulkanDepthRange to use, also by its number.
  --color N, --attr N, --depth N, --stencil N
                   the difference a pixel may have: of 255 for colors and attributes, of 2^24 for depth (default 0)
  --pixels N       how many pixels of an image may differ by more (default 0)
  --images FOLDER  writes each image that differs there: OpenGL's, Vulkan's and the difference side by side
  --cpu            compares only the scene and the draw list, which needs no GPU
  --own            draws with Vulkan's own scene and draws even where they differ from OpenGL's
  --repeat N       draws each scene N times as the renderer would, up to each stage, and prints the times of a frame, comparing nothing
  --pixel X,Y      compares nothing and prints each draw that changes the pixel, with what an opaque one leaves there on its own
  --self-test      checks the comparison itself with the dump's own images, unchanged and with one thing changed
Exits with 0 when all is within the tolerance, 1 when something isn't, and 2 when something couldn't be compared.
)";

enum Exit { Exit_Same, Exit_Different, Exit_Failed };

struct Options
{
    uint32_t Tolerance[SD::Image_Count] {};
    size_t AllowedPixels = 0;
    std::string ImageFolder;
    bool CpuOnly = false, Own = false, SelfTest = false;
    int Repeat = 0;
    int PixelX = -1, PixelY = -1;
    std::vector<std::filesystem::path> Files;
};

// A dump with OpenGL's scene and what the Vulkan renderer's CPU parts make of it.
struct Scene
{
    std::string Name;
    SD::Reader Dump;
    SceneDumpInput Input;
    std::unique_ptr<GLScene> GL = std::make_unique<GLScene>();
    std::unique_ptr<VkScene> Own = std::make_unique<VkScene>();
    std::unique_ptr<VkDrawList> OwnDraws = std::make_unique<VkDrawList>();

    // Returns what is wrong with the file, empty when nothing is.
    std::string Load(const std::filesystem::path& path)
    {
        Name = path.stem().string();
        if (!Dump.Load(path.string()))
            return Dump.Error;
        if (!Input.Load(Dump))
            return "the dump lacks a part of the renderer's input";
        return ReadGLScene(Dump, Input, *GL);
    }

    bool HasStage(uint32_t stage) const { return Dump.Has(SD::Tag_Image, SD::ImageIndex(stage, SD::Image_Color)); }
};

// Compares one scene, prints what differs, and keeps a row for the table at the end.
class SceneCheck
{
public:
    SceneCheck(const Options& options, const Scene& scene, bool quiet) : Settings(options), Data(scene), Quiet(quiet) {}

    void CheckParts(const VkScene& scene, const VkDrawList& draws)
    {
        const auto gl = std::make_unique<GLScene>(*Data.GL);
        StrayIndices = DropStrayIndices(*gl);
        const std::vector<PartDifference> sceneDifferences = CompareScenes(gl->Scene, scene);
        const std::vector<PartDifference> drawDifferences = CompareDraws(gl->Draws, draws);
        SceneSame = sceneDifferences.empty();
        DrawsSame = drawDifferences.empty();
        for (const std::vector<PartDifference>* list : {&sceneDifferences, &drawDifferences})
            for (const PartDifference& difference : *list)
                Fail(difference.File, "  " + std::string(difference.File) + ": " + difference.Text);
    }

    // images is indexed by SceneDump::ImageKind.
    void CheckStage(uint32_t stage, const Pixels (&images)[SD::Image_Count])
    {
        const VkScene& scene = Data.GL->Scene;
        for (uint32_t kind = 0; kind < SD::Image_Count; kind++)
        {
            const std::string what = std::string(STAGE_NAMES[stage]) + " " + KIND_NAMES[kind];
            Pixels gl;
            if (!ReadImage(Data.Dump, stage, kind, gl) || images[kind].size() != gl.size())
            {
                Problem("there is no image of " + what);
                continue;
            }
            const ImageDifference d = CompareImages(gl, images[kind], scene.Width, scene.Height, kind, Settings.Tolerance[kind]);
            Counts[stage][kind] = d.Count;
            Report(what, StageFile(stage), d, gl, images[kind], scene.Width, scene.Height, kind);
        }
        Compared[stage] = true;
    }

    void CheckCapture(const Pixels& capture)
    {
        Pixels gl;
        if (!ReadCapture(Data.Dump, gl) || capture.size() != gl.size())
            return Problem("there is no display capture picture");
        // six bits a color, so a quarter of the tolerance
        const ImageDifference d = CompareImages(gl, capture, 256, 192, SD::Image_Color, (Settings.Tolerance[SD::Image_Color] + 3) / 4);
        Report("capture", "GPU3D_Vulkan_Readback.cpp", d, gl, capture, 256, 192, SD::Image_Color);
        CaptureCount = d.Count;
        CaptureCompared = true;
    }

    // The renderer's shortcuts may not change a bit of the picture.
    void CheckShortcuts(const Pixels (&plain)[SD::Image_Count], const Pixels (&fast)[SD::Image_Count], int frame, const std::string& what)
    {
        for (uint32_t kind = 0; kind < SD::Image_Count; kind++)
        {
            size_t count = 0;
            for (size_t i = 0; i < plain[kind].size(); i++)
                count += plain[kind][i] != fast[kind][i];
            if (count)
                Fail("GPU3D_Vulkan_TexelHeap.cpp or GPU3D_Vulkan_TexScan.cpp",
                     "  frame " + std::to_string(frame) + " with " + what + ": " + std::to_string(count) + " pixels of " + KIND_NAMES[kind] + " differ");
        }
    }

    void Problem(const std::string& text)
    {
        if (!Quiet)
            std::printf("  not compared: %s\n", text.c_str());
        Result = Exit_Failed;
    }

    static void PrintHeader()
    {
        std::printf("\nPixels that differ at all, as color/attributes/depth/stencil, and the first file to look at\n%-34s %-7s %-7s", "", "scene", "draws");
        for (const char* name : STAGE_NAMES)
            std::printf(" %-19s", name);
        std::printf(" %-8s result\n", "capture");
    }

    void PrintRow() const
    {
        std::printf("%-34s %-7s %-7s", Data.Name.c_str(), SceneSame ? "same" : "DIFFERS", DrawsSame ? "same" : "DIFFERS");
        for (uint32_t stage = 0; stage < SD::Stage_Count; stage++)
        {
            char text[64] = "-";
            const size_t (&c)[SD::Image_Count] = Counts[stage];
            if (Compared[stage] && !(c[0] | c[1] | c[2] | c[3]))
                snprintf(text, sizeof(text), "same");
            else if (Compared[stage])
                snprintf(text, sizeof(text), "%zu/%zu/%zu/%zu", c[0], c[1], c[2], c[3]);
            std::printf(" %-19s", text);
        }
        const std::string capture = !CaptureCompared ? "-" : CaptureCount ? std::to_string(CaptureCount) : "same";
        constexpr const char* RESULTS[] = {"ok", "DIFFERS", "NOT COMPARED"};
        std::printf(" %-8s %s%s%s\n", capture.c_str(), RESULTS[Result], File ? ": " : "", File ? File : "");
    }

    bool SceneSame = false, DrawsSame = false;
    uint32_t StrayIndices = 0;
    Exit Result = Exit_Same;

private:
    // What makes a stage's picture out of the one before it.
    const char* StageFile(uint32_t stage) const
    {
        const VkScene& scene = Data.GL->Scene;
        switch (stage)
        {
        case SD::Stage_Clear: return scene.ClearBitmap ? "ClearBitmap.frag" : "GPU3D_Vulkan_Record.cpp, the clear";
        case SD::Stage_Edge: return "Edge.frag";
        case SD::Stage_Final: return scene.FogPass ? "Fog.frag" : scene.EdgePass ? "Edge.frag" : "GPU3D_Vulkan_Record.cpp";
        default: return "RenderFrag.glsl, RenderVert.glsl or the pipelines";
        }
    }

    void Fail(const char* file, const std::string& text)
    {
        if (!Quiet)
            std::printf("%s\n", text.c_str());
        if (!File)
            File = file;
        if (Result == Exit_Same)
            Result = Exit_Different;
    }

    void Report(const std::string& what, const char* file, const ImageDifference& d, const Pixels& gl, const Pixels& vulkan, int width, int height,
                uint32_t kind)
    {
        if (!d.Count)
            return;
        char text[400];
        snprintf(text, sizeof(text), "  %s: %zu pixels (%.3f%%), %zu over the tolerance, largest %u; first %d,%d: OpenGL 0x%x, Vulkan 0x%x; in %d,%d to %d,%d",
                 what.c_str(), d.Count, 100.0 * (double)d.Count / (double)gl.size(), d.Over, d.Max, d.FirstX, d.FirstY, d.FirstGL, d.FirstVulkan,
                 d.Left, d.Top, d.Right, d.Bottom);
        if (d.Over > Settings.AllowedPixels)
            Fail(file, text);
        else if (!Quiet)
            std::printf("%s (within the tolerance)\n", text);
        if (Settings.ImageFolder.empty())
            return;
        std::string name = Data.Name + "-" + what + ".png";
        std::replace(name.begin(), name.end(), ' ', '-');
        if (!WriteDifferencePng((std::filesystem::path(Settings.ImageFolder) / name).string(), gl, vulkan, width, height, kind))
            Problem("writing " + name + " failed");
    }

    const Options& Settings;
    const Scene& Data;
    const bool Quiet;
    const char* File = nullptr;
    size_t Counts[SD::Stage_Count][SD::Image_Count] {};
    bool Compared[SD::Stage_Count] {};
    size_t CaptureCount = 0;
    bool CaptureCompared = false;
};

// The scene drawn once more for each stage in the dump, up to the stage's last draw.
void DrawStages(const Options& options, Scene& scene, GpuReplay& gpu, SceneCheck& check)
{
    // with OpenGL's stray indices the picture is only the same with its indices and draws
    const bool same = !check.StrayIndices;
    const bool ownScene = (same && check.SceneSame) || options.Own, ownDraws = (same && check.DrawsSame) || options.Own;
    if (!ownScene || !ownDraws)
        std::printf("  drawn with OpenGL's %s\n", ownScene ? "draws" : ownDraws ? "scene" : same ? "scene and draws" : "scene and draws, for its stray line indices");
    VkScene& from = ownScene ? *scene.Own : scene.GL->Scene;
    VkDrawList& draws = ownDraws ? *scene.OwnDraws : scene.GL->Draws;
    if (!gpu.Resize(from.Width, from.Height, true))
        return check.Problem(gpu.Device->GetErrorPlace());

    const bool edgePass = from.EdgePass, fogPass = from.FogPass;
    const u32 numDraws = draws.NumDraws;
    for (uint32_t stage = 0; stage < SD::Stage_Count; stage++)
    {
        // other draws than OpenGL's have no stages to compare but the last
        if (!scene.HasStage(stage) || (stage != SD::Stage_Final && ownDraws && !check.DrawsSame))
            continue;
        draws.NumDraws = stage == SD::Stage_Final ? numDraws : scene.GL->StageDraws[stage];
        from.EdgePass = edgePass && stage >= SD::Stage_Edge;
        from.FogPass = fogPass && stage == SD::Stage_Final;
        Pixels images[SD::Image_Count], capture;
        if (!gpu.Draw(scene.Input, from, draws, images, capture))
        {
            check.Problem(gpu.Device->GetErrorPlace());
            break;
        }
        check.CheckStage(stage, images);
        if (stage == SD::Stage_Final)
            check.CheckCapture(capture);
    }
    draws.NumDraws = numDraws;
    from.EdgePass = edgePass;
    from.FogPass = fogPass;
}

// How many polygons the shortcuts reach; without any the two pictures match for nothing.
std::string CountShortcuts(const VkScene& scene)
{
    u32 noDiscard = 0, textured = 0, plane = 0, records = 0;
    for (u32 i = 0; i < scene.NumPolygons; i++)
    {
        const VkScenePolygon& polygon = scene.Polygons[i];
        noDiscard += (polygon.RenderKey & kVkRenderKeyNoDiscard) != 0;
        textured += (scene.Config.DispCnt & 1) && !polygon.PolyData->IsShadowMask && TextureFormat(polygon.PolyData->TexParam) != 0;
        plane += (polygon.TexWord & kVkTexWordHeap) && (polygon.TexWord & kVkTexWordColor);
        records += (polygon.TexWord & kVkTexWordHeap) && !(polygon.TexWord & kVkTexWordColor);
    }
    char text[200];
    snprintf(text, sizeof(text), "%u polygons, %u without a discard, %u textured, of those %u from the color plane, %u from records, %u decoded in the shader",
             scene.NumPolygons, noDiscard, textured, plane, records, textured - plane - records);
    return text;
}

// The scene as the app draws it against the plain way, a few frames long, as the heap decodes only so many texels in one.
void DrawShortcuts(Scene& scene, GpuReplay& gpu, SceneCheck& check)
{
    VkSceneInput& input = scene.Input.Input;
    Pixels plain[SD::Image_Count], fast[SD::Image_Count], capture;
    if (!gpu.Resize(scene.Own->Width, scene.Own->Height, true) || !gpu.Draw(scene.Input, *scene.Own, *scene.OwnDraws, plain, capture))
        return check.Problem(gpu.Device->GetErrorPlace());

    // new for each scene, as the heap leaves textures and palettes alone for a while that change from dump to dump
    const auto scan = std::make_unique<VkTextureScan>();
    const auto heap = std::make_unique<VkTexelHeap>();
    input.NoDiscard = 3;
    input.TransSkip = 3;
    input.Scan = scan.get();
    input.Heap = heap.get();
    for (int frame = 0; frame < 3; frame++)
    {
        const VkTextureDirty dirty = frame ? VkTextureDirty {} : GpuReplay::AllDirty();
        scan->BeginFrame(scene.Input.Texture, dirty);
        heap->BeginFrame(scene.Input.Texture, scene.Input.Palette, dirty);
        BuildVkScene(input, *scene.Own);
        BuildVkDrawList(*scene.Own, *scene.OwnDraws);
        const std::string what = CountShortcuts(*scene.Own);
        if (!gpu.Draw(scene.Input, *scene.Own, *scene.OwnDraws, fast, capture))
            return check.Problem(gpu.Device->GetErrorPlace());
        check.CheckShortcuts(plain, fast, frame, what);
        std::printf("  frame %d with %s\n", frame, what.c_str());
    }
    input.NoDiscard = 0;
    input.TransSkip = 0;
    input.Scan = nullptr;
    input.Heap = nullptr;
}

// The draws one more at a time; an opaque one alone too, for the depth of those that lose.
Exit TracePixel(const Options& options, Scene& scene, GpuReplay& gpu)
{
    VkScene& from = scene.GL->Scene;
    VkDrawList& draws = scene.GL->Draws;
    std::printf("%s, pixel %d,%d\n", scene.Name.c_str(), options.PixelX, options.PixelY);
    if (options.PixelX >= from.Width || options.PixelY >= from.Height || !gpu.Resize(from.Width, from.Height, true))
        return Exit_Failed;
    const size_t at = (size_t)options.PixelY * from.Width + options.PixelX;
    Pixels images[SD::Image_Count], capture;
    const auto print = [&](const char* what) {
        std::printf("  %-12s color %08x attributes %08x depth %06x stencil %02x\n", what, images[0][at], images[1][at], images[2][at], images[3][at]);
    };
    for (uint32_t stage = 0; stage < SD::Stage_Count; stage++)
    {
        bool found = scene.HasStage(stage);
        for (uint32_t kind = 0; found && kind < SD::Image_Count; kind++)
            found = ReadImage(scene.Dump, stage, kind, images[kind]);
        if (found)
            print((std::string("GL ") + STAGE_NAMES[stage]).c_str());
    }

    from.EdgePass = from.FogPass = false;
    const u32 numDraws = std::exchange(draws.NumDraws, 0);
    if (!gpu.Draw(scene.Input, from, draws, images, capture))
        return Exit_Failed;
    print("cleared");
    const auto pixel = [&] { return std::array {images[0][at], images[1][at], images[2][at], images[3][at]}; };
    const auto cleared = pixel();
    auto last = cleared;
    for (u32 i = 0; i < numDraws; i++)
    {
        draws.NumDraws = i + 1;
        if (!gpu.Draw(scene.Input, from, draws, images, capture))
            return Exit_Failed;
        const bool changed = pixel() != last;
        last = pixel();
        if (changed)
            print(("draw " + std::to_string(i)).c_str());
        if (draws.Draws[i].Key.Stencil != VkStencil_Opaque)
            continue;
        const VkDraw first = std::exchange(draws.Draws[0], draws.Draws[i]);
        draws.NumDraws = 1;
        const bool drawn = gpu.Draw(scene.Input, from, draws, images, capture);
        draws.Draws[0] = first;
        if (!drawn)
            return Exit_Failed;
        if (pixel() != cleared)
            print(("  " + std::to_string(i) + " alone").c_str());
    }
    return Exit_Same;
}

double Median(std::vector<double> values)
{
    if (values.empty())
        return -1;
    std::nth_element(values.begin(), values.begin() + (ptrdiff_t)(values.size() / 2), values.end());
    return values[values.size() / 2];
}

// The times in ms of the frames of one measurement.
struct FrameTimes
{
    std::vector<double> Gpu, Cpu, Build, List, Upload, Record, Submit;
};

// Makes count frames up to a stage, less the sharing with OpenGL, after some for the pipelines, the caches and the GPU's clock.
bool TimeFrames(Scene& scene, GpuReplay& gpu, uint32_t stage, int count, FrameTimes& out)
{
    for (int i = -std::max(count / 10, 10); i < count; i++)
    {
        GpuReplay::Clock::time_point start = GpuReplay::Clock::now();
        BuildVkScene(scene.Input.Input, *scene.Own);
        const double build = GpuReplay::Step(start);
        BuildVkDrawList(*scene.Own, *scene.OwnDraws);
        const double list = GpuReplay::Step(start);
        if (stage != SD::Stage_Final)
        {
            scene.OwnDraws->NumDraws = std::min(scene.OwnDraws->NumDraws, scene.GL->StageDraws[stage]);
            scene.Own->FogPass = false;
            scene.Own->EdgePass &= stage == SD::Stage_Edge;
        }

        GpuReplay::StepTimes times;
        double gpuMs = -1;
        if (!gpu.Resize(scene.Own->Width, scene.Own->Height, false)
            || !gpu.DrawFrame(scene.Input, i < 0 ? GpuReplay::AllDirty() : scene.Input.Dirty, *scene.Own, *scene.OwnDraws, false, times, gpuMs))
            return false;
        if (i < 0)
            continue;
        // the first ones are of the warm-up's last frames
        if (gpuMs >= 0 && i >= (int)kVkFrames)
            out.Gpu.push_back(gpuMs);
        out.Build.push_back(build);
        out.List.push_back(list);
        out.Upload.push_back(times.Upload);
        out.Record.push_back(times.Record);
        out.Submit.push_back(times.Submit);
        out.Cpu.push_back(build + list + times.Upload + times.Record + times.Submit);
    }
    return true;
}

void PrintTimesHeader()
{
    std::printf("Median ms of a frame: the CPU's steps, and the GPU's whole frame up to each stage\n%-34s", "");
    for (const char* name : {"CPU", "scene", "draws", "upload", "record", "submit"})
        std::printf(" %8s", name);
    std::printf(" |");
    for (const char* name : STAGE_NAMES)
        std::printf(" %11s", name);
    std::printf("\n");
}

Exit RepeatScene(const Options& options, Scene& scene, GpuReplay& gpu)
{
    DropStrayIndices(*scene.GL);
    double gpuMs[SD::Stage_Count];
    FrameTimes whole;
    for (uint32_t stage = 0; stage < SD::Stage_Count; stage++)
    {
        FrameTimes times;
        if (scene.HasStage(stage) && !TimeFrames(scene, gpu, stage, options.Repeat, times))
        {
            std::printf("%-34s failed: %s\n", scene.Name.c_str(), gpu.Device->GetErrorPlace());
            return Exit_Failed;
        }
        gpuMs[stage] = Median(times.Gpu);
        whole = std::move(times);
    }
    std::printf("%-34s", scene.Name.c_str());
    for (const std::vector<double>* times : {&whole.Cpu, &whole.Build, &whole.List, &whole.Upload, &whole.Record, &whole.Submit})
        std::printf(" %8.3f", Median(*times));
    std::printf(" |");
    for (uint32_t stage = 0; stage < SD::Stage_Count; stage++)
    {
        if (scene.HasStage(stage))
            std::printf(" %11.3f", gpuMs[stage]);
        else
            std::printf(" %11s", "-");
    }
    std::printf("\n");
    return Exit_Same;
}

// ---- the comparison's own check

using StageImages = Pixels[SD::Stage_Count][SD::Image_Count];

// Compares the dump with its own content after change, on the way a drawn scene takes; false when the result isn't expected.
template <class Change>
bool Expect(const Scene& scene, const Options& options, const std::string& what, Exit expected, Change&& change)
{
    const auto gl = std::make_unique<GLScene>(*scene.GL);
    DropStrayIndices(*gl);
    StageImages images;
    Pixels capture;
    for (uint32_t stage = 0; stage < SD::Stage_Count; stage++)
        for (uint32_t kind = 0; kind < SD::Image_Count; kind++)
            (void)ReadImage(scene.Dump, stage, kind, images[stage][kind]);
    (void)ReadCapture(scene.Dump, capture);
    change(*gl, images, capture);

    SceneCheck check(options, scene, true);
    check.CheckParts(gl->Scene, gl->Draws);
    for (uint32_t stage = 0; stage < SD::Stage_Count; stage++)
        if (scene.HasStage(stage))
            check.CheckStage(stage, images[stage]);
    check.CheckCapture(capture);
    std::printf("  %-40s %s\n", what.c_str(), check.Result == expected ? "ok" : "WRONG");
    return check.Result == expected;
}

bool TestImages(const Scene& scene)
{
    const Options exact;
    Options loose;
    loose.Tolerance[SD::Image_Depth] = 1;
    bool ok = Expect(scene, exact, "unchanged", Exit_Same, [](GLScene&, StageImages&, Pixels&) {});
    for (uint32_t stage = 0; stage < SD::Stage_Count; stage++)
        for (uint32_t kind = 0; scene.HasStage(stage) && kind < SD::Image_Count; kind++)
            ok &= Expect(scene, exact, std::string("one pixel of ") + STAGE_NAMES[stage] + " " + KIND_NAMES[kind], Exit_Different,
                         [&](GLScene&, StageImages& images, Pixels&) { images[stage][kind].back() ^= 1; });
    ok &= Expect(scene, exact, "one pixel of the capture", Exit_Different, [](GLScene&, StageImages&, Pixels& capture) { capture.back() ^= 1; });
    ok &= Expect(scene, exact, "an image missing", Exit_Failed,
                 [](GLScene&, StageImages& images, Pixels&) { images[SD::Stage_Final][SD::Image_Color].clear(); });
    ok &= Expect(scene, loose, "a depth off by the tolerance", Exit_Same,
                 [](GLScene&, StageImages& images, Pixels&) { images[SD::Stage_Final][SD::Image_Depth][0]++; });
    ok &= Expect(scene, loose, "a depth off by more", Exit_Different,
                 [](GLScene&, StageImages& images, Pixels&) { images[SD::Stage_Final][SD::Image_Depth][0] += 2; });
    return ok;
}

bool TestParts(const Scene& scene)
{
    const Options exact;
    const auto differs = [&](const char* what, void (*change)(VkScene& scene, VkDrawList& draws)) {
        return Expect(scene, exact, what, Exit_Different, [&](GLScene& gl, StageImages&, Pixels&) { change(gl.Scene, gl.Draws); });
    };
    bool ok = differs("one bit of the config", [](VkScene& s, VkDrawList&) { s.Config.DispCnt ^= 1; });
    if (scene.GL->Scene.NumVertices)
    {
        ok &= differs("one bit of a vertex", [](VkScene& s, VkDrawList&) { s.Vertices[s.NumVertices - 1].Position[2] ^= 1; });
        ok &= differs("a vertex less", [](VkScene& s, VkDrawList&) { s.NumVertices--; });
        ok &= differs("another index", [](VkScene& s, VkDrawList&) { s.Indices[s.NumIndices - 1] ^= 1; });
    }
    if (scene.GL->Scene.NumEdges)
    {
        ok &= differs("the smallest step of an edge", [](VkScene& s, VkDrawList&) { s.Edges[0].Offset = std::nextafter(s.Edges[0].Offset, 1e9f); });
        ok &= differs("one bit of an edge info", [](VkScene& s, VkDrawList&) { s.EdgeInfo[0] ^= 1; });
    }
    if (scene.GL->Draws.NumDraws)
    {
        ok &= differs("a draw less", [](VkScene&, VkDrawList& d) { d.NumDraws--; });
        ok &= differs("a draw's depth compare", [](VkScene&, VkDrawList& d) { d.Draws[d.NumDraws - 1].Key.DepthCompare ^= 2; });
        ok &= differs("a draw's stencil reference", [](VkScene&, VkDrawList& d) { d.Draws[0].StencilRef ^= 1; });
        ok &= differs("a draw's first index", [](VkScene&, VkDrawList& d) { d.Draws[0].FirstIndex += 3; });
        ok &= differs("a draw's scissor", [](VkScene&, VkDrawList& d) { d.Draws[0].RowTop++; });
    }
    return ok;
}

Exit TestComparison(const Scene& scene)
{
    std::printf("%s\n", scene.Name.c_str());
    const bool images = TestImages(scene), parts = TestParts(scene);
    return images && parts ? Exit_Same : Exit_Different;
}

// ---- the command line

void AddFiles(const std::filesystem::path& path, std::vector<std::filesystem::path>& files)
{
    std::error_code ec;
    if (!std::filesystem::is_directory(path, ec))
    {
        files.push_back(path);
        return;
    }
    const size_t first = files.size();
    for (std::filesystem::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".scn")
            files.push_back(it->path());
    std::sort(files.begin() + (ptrdiff_t)first, files.end());
}

bool ParseNumber(const char* text, unsigned long& number)
{
    char* end = nullptr;
    number = text ? std::strtoul(text, &end, 10) : 0;
    return text && *text && !*end && number <= 1000000000;
}

bool ParseOptions(int argc, char** argv, Options& options)
{
    for (int i = 1; i < argc; i++)
    {
        const std::string arg = argv[i];
        unsigned long number = 0;
        if (arg == "--cpu") options.CpuOnly = true;
        else if (arg == "--own") options.Own = true;
        else if (arg == "--self-test") options.SelfTest = true;
        else if (arg.rfind("--", 0) != 0) AddFiles(arg, options.Files);
        else if (++i >= argc) return false;
        else if (arg == "--images") options.ImageFolder = argv[i];
        else if (arg == "--pixel")
        {
            if (sscanf(argv[i], "%d,%d", &options.PixelX, &options.PixelY) != 2 || options.PixelX < 0 || options.PixelY < 0)
                return false;
        }
        else if (!ParseNumber(argv[i], number)) return false;
        else if (arg == "--color") options.Tolerance[SD::Image_Color] = (uint32_t)number;
        else if (arg == "--attr") options.Tolerance[SD::Image_Attr] = (uint32_t)number;
        else if (arg == "--depth") options.Tolerance[SD::Image_Depth] = (uint32_t)number;
        else if (arg == "--stencil") options.Tolerance[SD::Image_Stencil] = (uint32_t)number;
        else if (arg == "--pixels") options.AllowedPixels = number;
        else if (arg == "--repeat" && number) options.Repeat = (int)number;
        else return false;
    }
    std::error_code ec;
    if (!options.ImageFolder.empty())
        std::filesystem::create_directories(options.ImageFolder, ec);
    return !options.Files.empty() && (options.ImageFolder.empty() || std::filesystem::is_directory(options.ImageFolder, ec));
}

Exit CompareAll(const Options& options, GpuReplay* gpu)
{
    Exit result = Exit_Same;
    std::vector<std::unique_ptr<Scene>> scenes;
    std::vector<SceneCheck> checks;
    for (const std::filesystem::path& file : options.Files)
    {
        auto scene = std::make_unique<Scene>();
        const std::string problem = scene->Load(file);
        std::printf("%s%s%s\n", file.stem().string().c_str(), problem.empty() ? "" : ": ", problem.c_str());
        if (!problem.empty())
        {
            result = Exit_Failed;
            continue;
        }
        SceneCheck check(options, *scene, false);
        BuildVkScene(scene->Input.Input, *scene->Own);
        BuildVkDrawList(*scene->Own, *scene->OwnDraws);
        check.CheckParts(*scene->Own, *scene->OwnDraws);
        if (gpu)
        {
            DrawStages(options, *scene, *gpu, check);
            DrawShortcuts(*scene, *gpu, check);
        }
        result = std::max(result, check.Result);
        checks.push_back(check);
        // hundreds of MB at large scales, and the table only needs the name
        scene->Dump = {};
        scenes.push_back(std::move(scene));
    }
    SceneCheck::PrintHeader();
    for (const SceneCheck& check : checks)
        check.PrintRow();
    return result;
}

template <class Run>
Exit ForEachScene(const Options& options, Run&& run)
{
    Exit result = Exit_Same;
    for (const std::filesystem::path& file : options.Files)
    {
        Scene scene;
        const std::string problem = scene.Load(file);
        if (!problem.empty())
            std::printf("%s: %s\n", file.stem().string().c_str(), problem.c_str());
        result = std::max(result, problem.empty() ? run(scene) : Exit_Failed);
    }
    return result;
}

Exit RunOnGpu(const Options& options)
{
    const char* number = std::getenv("MELONADE_VK_GPU");
    GpuReplay gpu;
    if (!gpu.Open(number ? (u32)std::strtoul(number, nullptr, 10) : 0, !options.Repeat))
    {
        std::printf("the GPU's part didn't start: %s\n", gpu.Device ? gpu.Device->GetErrorPlace() : "no Vulkan device");
        return Exit_Failed;
    }
    std::printf("%s\n", gpu.Device->Caps.Name);
    Exit result;
    if (options.Repeat)
    {
        PrintTimesHeader();
        result = ForEachScene(options, [&](Scene& scene) { return RepeatScene(options, scene, gpu); });
    }
    else if (options.PixelX >= 0)
        result = ForEachScene(options, [&](Scene& scene) { return TracePixel(options, scene, gpu); });
    else
        result = CompareAll(options, &gpu);
    if (gpu.Device->ValidationErrors)
    {
        std::printf("%u errors from the validation layer\n", gpu.Device->ValidationErrors);
        result = Exit_Failed;
    }
    return result;
}

}

int main(int argc, char** argv)
{
    Options options;
    if (!ParseOptions(argc, argv, options))
    {
        std::printf("%s", USAGE);
        return Exit_Failed;
    }
    if (options.SelfTest)
        return ForEachScene(options, TestComparison);
    return options.CpuOnly ? CompareAll(options, nullptr) : RunOnGpu(options);
}
