// VulkanRenderer's calls in the orders the core makes them, on a console without a game, whose scenes are a clear color and at most one polygon

// before Test.h, whose TEST the JIT's emitter has a function of
#include "NDS.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "GPU3D_Soft.h"
#include "GPU3D_Vulkan_Internal.h"
#include "GpuTest.h"
#include "PlatformOGL.h"

using namespace melonDS;

namespace Tests
{

namespace
{

class Console
{
public:
    ~Console() { glDeleteFramebuffers(1, &Framebuffer); }

    bool Create(int scale)
    {
        if (!HasContext())
            return false;
        std::unique_ptr<VulkanRenderer> renderer = VulkanRenderer::New(false);
        if (!renderer)
            return false;
        glGenFramebuffers(1, &Framebuffer);
        Nds = std::make_unique<NDS>();
        Gpu = &Nds->GPU;
        Renderer = renderer.get();
        Gpu->SetRenderer3D(std::move(renderer));
        Nds->Reset();
        Renderer->SetRenderSettings(scale);
        for (int current = 0, count = 0; Renderer->NeedsShaderCompile();)
            Renderer->ShaderCompileStep(current, count);
        return !Renderer->HasFailed();
    }

    // The render at line 215, or a redraw at line 0; scenes differ in the clear color, and the same one again is identical.
    void Render(int scene, int line = 215)
    {
        Gpu->VCount = line;
        Gpu->GPU3D.RenderFrameIdentical = scene == LastScene;
        Gpu->GPU3D.RenderClearAttr1 = ClearColor(scene);
        LastScene = scene;
        Renderer->RenderFrame(*Gpu);
    }

    // The picture a Blit now reads, 4 bytes a pixel.
    std::vector<u8> ReadPicture(int& width, int& height)
    {
        glActiveTexture(GL_TEXTURE1);
        Renderer->SetupAccelFrame();
        GLint texture = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
        glBindFramebuffer(GL_FRAMEBUFFER, Framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, (GLuint)texture, 0);
        std::vector<u8> pixels((size_t)width * height * 4);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        return pixels;
    }

    // Whether a Blit now reads all of scene, at this size.
    bool Shows(int scene, int width, int height)
    {
        int w = 0, h = 0;
        const std::vector<u8> pixels = ReadPicture(w, h);
        if (w != width || h != height)
            return false;
        const u32 want = ClearColor(scene);
        for (size_t i = 0; i < pixels.size(); i += 4)
        {
            // red and blue are swapped in the image; the renderer widens 5 bits to 6 its own way
            if (pixels[i + 2] >> 3 != (want & 0x1F) || pixels[i + 1] >> 3 != (want >> 5 & 0x1F) || pixels[i] >> 3 != (want >> 10 & 0x1F))
                return false;
        }
        return true;
    }

    // Whether display capture gets scene, all lines of it.
    bool Captures(int scene)
    {
        const u32 want = ClearColor(scene);
        for (int y = 0; y < 192; y++)
        {
            const u32* line = Renderer->GetLine(y);
            for (int x = 0; x < 256; x++)
            {
                // 6 bits a color and 5 of alpha
                if ((line[x] >> 1 & 0x1F) != (want & 0x1F) || (line[x] >> 9 & 0x1F) != (want >> 5 & 0x1F)
                    || (line[x] >> 17 & 0x1F) != (want >> 10 & 0x1F) || line[x] >> 24 != 31)
                    return false;
            }
        }
        return true;
    }

    // The number of the render a Blit's depth is of, and its texture; 0 for no depth.
    int Depth(GLint& texture)
    {
        DepthCamera camera;
        glActiveTexture(GL_TEXTURE1);
        if (!Renderer->SetupAccelDepth(camera))
            return 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        return (int)camera.Focus.Scene;
    }

    // The texture a Blit now reads, another one after each drawn render.
    GLint Picture()
    {
        GLint texture = 0;
        glActiveTexture(GL_TEXTURE1);
        Renderer->SetupAccelFrame();
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        return texture;
    }

    // Asks for depth and renders the last scene again until a Blit gets it: the number of renders, 0 when it doesn't come.
    int WaitForDepth(GLuint output)
    {
        Renderer->SetOutputDepthTexture(0, output);
        GLint texture = 0;
        for (int renders = 1; renders < 10; renders++)
        {
            Render(LastScene);
            if (Depth(texture))
                return renders;
            Renderer->S->Pipelines.JoinDepth();
        }
        return 0;
    }

    std::unique_ptr<NDS> Nds;
    GPU* Gpu = nullptr;
    VulkanRenderer* Renderer = nullptr;

private:
    // opaque, never two scenes of 31 after each other the same
    static u32 ClearColor(int scene)
    {
        return (u32)(scene % 31 | (scene * 7 % 29) << 5 | (scene * 3 % 23) << 10 | 31 << 16);
    }

    int LastScene = -1;
    GLuint Framebuffer = 0;
};

}

// KeepFrameForBlit in every order of calls the core can make
TEST(VulkanRenderer, KeepsThePictureForTheBlitAfterARender)
{
    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    const GPU& gpu = *console.Gpu;
    CHECK(renderer.SupportsBlitAfterRender());
    console.Render(1);
    CHECK(console.Shows(1, 512, 384));

    // capture frame after capture frame
    for (int scene = 2; scene < 8; scene++)
    {
        CHECK(renderer.KeepFrameForBlit(gpu));
        console.Render(scene);
        CHECK(console.Shows(scene - 1, 512, 384));
        renderer.Blit(gpu);
        CHECK(console.Shows(scene, 512, 384));
    }
    // a render left out as identical, then one that isn't
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(7);
    CHECK(console.Shows(7, 512, 384));
    renderer.Blit(gpu);
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(8);
    CHECK(console.Shows(7, 512, 384));
    renderer.Blit(gpu);
    // a redraw at line 0 goes into the image the Blit just read
    console.Render(9, 0);
    CHECK(console.Shows(9, 512, 384));
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(10);
    CHECK(console.Shows(9, 512, 384));
    renderer.Blit(gpu);
    // a savestate load comes between frames
    renderer.SavestateLoaded();
    CHECK(console.Shows(10, 512, 384));
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(11);
    CHECK(console.Shows(10, 512, 384));
    renderer.Blit(gpu);

    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

// The first capture after a while without one reads the picture late, the ones after it get theirs with the render.
TEST(VulkanRenderer, CapturesGetTheLastRender)
{
    Console console;
    CHECK(console.Create(3));
    VulkanRenderer& renderer = *console.Renderer;
    const GPU& gpu = *console.Gpu;
    int scene = 1;
    for (int round = 0; round < 3; round++)
    {
        // more than the renders that still get a readback
        for (int i = 0; i < 70; i++)
        {
            console.Render(++scene);
            renderer.Blit(gpu);
        }
        CHECK(!renderer.TakeEarlyCaptureFrame(true));
        CHECK(console.Captures(scene));
        // the same picture again, and a render that is left out
        CHECK(console.Captures(scene));
        console.Render(scene);
        CHECK(console.Captures(scene));
        for (int i = 0; i < 5; i++)
        {
            // a capture before each Blit, with the picture kept for it as BlitAfterReadback does
            CHECK(renderer.KeepFrameForBlit(gpu));
            console.Render(++scene);
            CHECK(console.Shows(scene - 1, 768, 576));
            renderer.Blit(gpu);
            CHECK(renderer.TakeEarlyCaptureFrame(true) && !renderer.TakeEarlyCaptureFrame(false));
            CHECK(console.Captures(scene));
        }
        // a redraw at line 0, right before the capture
        console.Render(++scene, 0);
        CHECK(console.Captures(scene));
    }
    // a new size, whose first render has no readback
    for (int i = 0; i < 70; i++)
        console.Render(++scene);
    renderer.SetRenderSettings(2);
    console.Render(++scene);
    CHECK(console.Captures(scene));
    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

// GPU::Adaptive3D: every other changed scene is drawn, but the ones a capture, a kept picture or new targets need
TEST(VulkanRenderer, AdaptiveLeavesScenesOut)
{
    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    GPU& gpu = *console.Gpu;
    gpu.Adaptive3D = 2;
    int scene = 0;
    // new targets, then the cadence
    console.Render(++scene);
    CHECK(console.Shows(scene, 512, 384) && !renderer.NeedsCaptureRedraw());
    for (int i = 0; i < 6; i++)
    {
        console.Render(++scene);
        CHECK(console.Shows(scene - 1, 512, 384) && renderer.NeedsCaptureRedraw());
        renderer.Blit(gpu);
        console.Render(++scene);
        CHECK(console.Shows(scene, 512, 384) && !renderer.NeedsCaptureRedraw());
        renderer.Blit(gpu);
    }
    CHECK_EQ(6, (int)gpu.Adaptive3DCount.Skipped);
    CHECK_EQ(0, (int)gpu.Adaptive3DCount.Refused);

    // left out, then a capture at line 0 wants it after all; the next one is drawn, as line 0 captured
    console.Render(++scene);
    CHECK(console.Shows(scene - 1, 512, 384));
    renderer.RedrawSkippedFrame(gpu);
    CHECK(!renderer.NeedsCaptureRedraw());
    CHECK(!renderer.TakeEarlyCaptureFrame(true) && console.Captures(scene));
    console.Render(++scene);
    CHECK(console.Shows(scene, 512, 384));
    CHECK(renderer.TakeEarlyCaptureFrame(true) && console.Captures(scene));
    console.Render(++scene);
    CHECK(console.Shows(scene, 512, 384));
    CHECK_EQ(1, (int)gpu.Adaptive3DCount.Why[AdaptiveWhy_Captured]);

    // a kept picture and a new scale
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(++scene);
    CHECK(console.Shows(scene - 1, 512, 384));
    renderer.Blit(gpu);
    CHECK(console.Shows(scene, 512, 384));
    renderer.SetRenderSettings(3);
    console.Render(++scene);
    CHECK(console.Shows(scene, 768, 576));

    // new hidden textures
    const u32 hidden = 1;
    renderer.SetHiddenTextures(&hidden, 1);
    console.Render(++scene);
    CHECK(console.Shows(scene, 768, 576));
    CHECK_EQ(1, (int)gpu.Adaptive3DCount.Why[AdaptiveWhy_Textures]);

    // depth, which the picture doesn't have yet, then new sun shadows
    GLuint depth = 0;
    glGenTextures(1, &depth);
    CHECK(console.WaitForDepth(depth));
    CHECK(console.Shows(scene, 768, 576));
    CHECK_EQ(1, (int)gpu.Adaptive3DCount.Why[AdaptiveWhy_NeedsDepth]);
    SunShadows sun;
    sun.On = true;
    renderer.SetSunShadows(sun);
    console.Render(++scene);
    CHECK(console.Shows(scene, 768, 576));
    CHECK_EQ(1, (int)gpu.Adaptive3DCount.Why[AdaptiveWhy_Sun]);
    // and every changed scene while depth is wanted
    console.Render(++scene);
    CHECK(console.Shows(scene, 768, 576));
    CHECK_EQ(3, (int)gpu.Adaptive3DCount.Why[AdaptiveWhy_DepthWanted]);
    renderer.SetOutputDepthTexture(0, 0);
    glDeleteTextures(1, &depth);
    console.Render(++scene);
    CHECK(console.Shows(scene - 1, 768, 576));
    console.Render(++scene);
    CHECK(console.Shows(scene, 768, 576));

    // the game stops at a scene that was left out, so it's drawn without a change; a loaded state doesn't draw it
    console.Render(++scene);
    CHECK(console.Shows(scene - 1, 768, 576));
    console.Render(scene);
    CHECK(console.Shows(scene, 768, 576));
    console.Render(++scene);
    CHECK(renderer.NeedsCaptureRedraw());
    renderer.SavestateLoaded();
    CHECK(!renderer.NeedsCaptureRedraw());
    CHECK(!renderer.HasFailed());
}

// The first depth: the picture goes on without it while a thread makes its pipelines.
TEST(VulkanRenderer, DepthComesAfterItsPipelines)
{
    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    GPU& gpu = *console.Gpu;
    // held at its 11th pipeline until allowed on
    WatchedPipelines::Use(*renderer.S->Device, 10);
    GLuint output = 0;
    glGenTextures(1, &output);
    GLint texture = 0;
    int scene = 1;
    console.Render(scene);

    renderer.SetOutputDepthTexture(0, output);
    for (int i = 0; i < 5; i++)
    {
        console.Render(++scene);
        WatchedPipelines::WaitUntilBegun(11);
        CHECK(console.Shows(scene, 512, 384) && !console.Depth(texture));
        renderer.Blit(gpu);
        console.Render(++scene, 0);
        CHECK(console.Shows(scene, 512, 384) && !console.Depth(texture));
    }
    // adaptive 3D goes on leaving out every other scene
    gpu.Adaptive3D = 2;
    gpu.Adaptive3DCount = {};
    for (int i = 0; i < 5; i++)
    {
        console.Render(++scene);
        CHECK(console.Shows(scene - 1, 512, 384));
        console.Render(++scene);
        CHECK(console.Shows(scene, 512, 384));
    }
    CHECK_EQ(5, (int)gpu.Adaptive3DCount.Skipped);
    CHECK_EQ(0, (int)gpu.Adaptive3DCount.Refused);
    gpu.Adaptive3D = 1;
    // a still scene isn't drawn again, also not for sun shadows, which need depth
    const GLint still = console.Picture();
    SunShadows sun;
    sun.On = true;
    renderer.SetSunShadows(sun);
    for (int i = 0; i < 5; i++)
    {
        console.Render(scene);
        CHECK(console.Picture() == still && !console.Depth(texture));
        renderer.Blit(gpu);
    }
    // turned off halfway, the thread goes on to its end and the result waits
    renderer.SetOutputDepthTexture(0, 0);
    console.Render(scene);
    WatchedPipelines::Allow(WatchedPipelines::All);
    renderer.S->Pipelines.JoinDepth();
    const int made = WatchedPipelines::Made;
    CHECK(made > 50);
    for (int i = 0; i < 5; i++)
    {
        console.Render(scene);
        CHECK(console.Picture() == still && !console.Depth(texture));
    }

    // a frame that saves the cache, though not at line 0, and one that makes the images and draws the still scene
    renderer.SetOutputDepthTexture(0, output);
    for (int i = 0; i < 3; i++)
        console.Render(scene, 0);
    CHECK(console.Picture() == still && !console.Depth(texture));
    CHECK_EQ(2, console.WaitForDepth(output));
    CHECK(console.Shows(scene, 512, 384));
    const GLint withDepth = console.Picture();
    CHECK(withDepth != still);
    for (int i = 0; i < 5; i++)
    {
        console.Render(scene);
        CHECK(console.Picture() == withDepth);
        CHECK_EQ(1, console.Depth(texture));
    }
    // later it comes at once
    renderer.SetOutputDepthTexture(0, 0);
    console.Render(scene);
    CHECK(!console.Depth(texture));
    CHECK_EQ(1, console.WaitForDepth(output));
    CHECK_EQ(made, WatchedPipelines::Made);
    renderer.SetOutputDepthTexture(0, 0);
    glDeleteTextures(1, &output);
    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

// Another renderer, or a stop, while the thread works
TEST(VulkanRenderer, GoesWhileItsDepthThreadWorks)
{
    for (const int at : {1, 30})
    {
        Console console;
        CHECK(console.Create(2));
        WatchedPipelines::Use(*console.Renderer->S->Device, at - 1, 0, 3);
        GLuint output = 0;
        glGenTextures(1, &output);
        console.Renderer->SetOutputDepthTexture(0, output);
        console.Render(1);
        WatchedPipelines::WaitUntilBegun(at);
        WatchedPipelines::Allow(WatchedPipelines::All);
        console.Gpu->SetRenderer3D(nullptr);
        CHECK(WatchedPipelines::Made >= at && WatchedPipelines::Made < 74);
        // and the ones from before the count
        CHECK(WatchedPipelines::Destroyed > WatchedPipelines::Made);
        glDeleteTextures(1, &output);
        CHECK_EQ(0, (int)glGetError());
    }
}

TEST(VulkanRenderer, AFailureForDepthLeavesThePicture)
{
    for (const int failAt : {1, 30})
    {
        Console console;
        CHECK(console.Create(2));
        VulkanRenderer& renderer = *console.Renderer;
        WatchedPipelines::Use(*renderer.S->Device, WatchedPipelines::All, failAt);
        GLuint output = 0;
        glGenTextures(1, &output);
        console.Render(1);
        const GLint still = console.Picture();
        CHECK_EQ(0, console.WaitForDepth(output));
        CHECK_EQ(failAt, WatchedPipelines::Begun);
        CHECK(console.Picture() == still);
        GLint texture = 0;
        console.Render(2);
        CHECK(console.Shows(2, 512, 384) && !console.Depth(texture));
        // none comes any more
        OutputLayout layout;
        renderer.Blit(*console.Gpu);
        renderer.TakeOutputLayout(0, layout);
        CHECK(!layout.DepthPending);
        renderer.SetOutputDepthTexture(0, 0);
        glDeleteTextures(1, &output);
        CHECK(!renderer.HasFailed());
        CHECK_EQ(0, (int)glGetError());
    }
}

// OutputLayout::DepthPending: a Blit without depth tells whether later ones get it.
TEST(VulkanRenderer, ABlitTellsThatDepthComes)
{
    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    const GPU& gpu = *console.Gpu;
    GLuint output = 0;
    glGenTextures(1, &output);
    const auto isPending = [&]() {
        OutputLayout layout;
        renderer.Blit(gpu);
        renderer.TakeOutputLayout(0, layout);
        return layout.DepthPending;
    };
    console.Render(1);
    CHECK(isPending());
    CHECK(console.WaitForDepth(output));
    CHECK(!isPending());
    // off and on again, with the picture from before kept for the Blit
    renderer.SetOutputDepthTexture(0, 0);
    console.Render(2);
    CHECK(isPending());
    renderer.SetOutputDepthTexture(0, output);
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(3);
    CHECK(isPending());
    CHECK(!isPending());
    renderer.SetOutputDepthTexture(0, 0);
    glDeleteTextures(1, &output);
    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

// GPU::TexUpscale takes memory only while it is on above 1x, a change draws a still scene again, and without memory all goes on.
TEST(VulkanRenderer, UpscaledTexturesComeAndGo)
{
    static int allocations;
    static PFN_vkAllocateMemory allocate;
    allocations = 1 << 30;

    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    allocate = renderer.S->Device->Vk.vkAllocateMemory;
    renderer.S->Device->Vk.vkAllocateMemory = [](VkDevice device, const VkMemoryAllocateInfo* info, const VkAllocationCallbacks* callbacks,
                                                 VkDeviceMemory* memory)
    {
        return allocations-- > 0 ? allocate(device, info, callbacks, memory) : VK_ERROR_OUT_OF_DEVICE_MEMORY;
    };
    // whether a render of the still scene was drawn, and what memory it left
    u64 off = 0;
    const auto render = [&](int filter, bool draws, bool on)
    {
        console.Gpu->TexUpscale = filter;
        const GLint before = console.Picture();
        console.Render(1);
        const u64 bytes = VulkanRenderer::GetGpuMemoryBytes();
        return (console.Picture() != before) == draws && (renderer.S->Upscaled != nullptr) == on && (on ? bytes > off + (90 << 20) : bytes == off);
    };
    console.Render(1);
    off = VulkanRenderer::GetGpuMemoryBytes();
    CHECK(render(TexUpscale_Off, false, false));
    CHECK(render(TexUpscale_xBRZ, true, true) && render(TexUpscale_xBRZ, false, true));
    CHECK(render(TexUpscale_xBRZOutlines, true, true));
    CHECK(render(TexUpscale_Off, true, false) && render(TexUpscale_Off, false, false));
    for (int worked : {0, 1, 2})
    {
        allocations = worked;
        CHECK(render(TexUpscale_xBRZ, true, false) && render(TexUpscale_xBRZ, false, false));
        CHECK(render(TexUpscale_Off, true, false));
    }
    allocations = 1 << 30;
    CHECK(render(TexUpscale_xBRZ, true, true));
    CHECK(console.Shows(1, 512, 384));

    renderer.SetRenderSettings(1);
    console.Render(2);
    CHECK(!renderer.S->Upscaled && console.Shows(2, 256, 192));
    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)renderer.S->Device->ValidationErrors);
    CHECK_EQ(0, (int)glGetError());
}

// An edge at the border of a repeated texture, with pixels' centers on it or close: none must get the texels of the opposite side.
TEST(VulkanRenderer, TexturesKeepTheirSideAtAnEdge)
{
    constexpr int kQuad[4][2] = {{120, 16}, {216, 48}, {184, 144}, {88, 112}};
    constexpr int kSize = 64;
    for (int scale : {2, 3, 4, 8, 16})
    {
        Console console;
        CHECK(console.Create(scale));
        GPU3D& gpu3d = console.Gpu->GPU3D;
        console.Render(1);
        // red, then blue from the middle on, across in the first texture and down in the second
        for (int i = 0; i < kSize * kSize; i++)
        {
            const u16 across = i % kSize < kSize / 2 ? 0x801F : 0xFC00, down = i / kSize < kSize / 2 ? 0x801F : 0xFC00;
            memcpy(&console.Gpu->VRAMFlat_Texture[i * 2], &across, 2);
            memcpy(&console.Gpu->VRAMFlat_Texture[(kSize * kSize + i) * 2], &down, 2);
        }
        console.Renderer->S->TexMemDirtyAll = true;

        // The quad with span texels from its left edge to its right one: 1 for red, 2 for blue and 0 around it.
        // axis is the coordinate that goes across the screen, and first the corner the vertices begin with.
        int scene = 1;
        const auto draw = [&](int filter, int start, int span, int axis, bool mirrored, int w, int first)
        {
            Vertex vertices[4] {};
            Polygon polygon {};
            for (int i = 0; i < 4; i++)
            {
                Vertex& vertex = vertices[i];
                const int corner = (first + i) % 4;
                for (int j : {0, 1})
                {
                    vertex.FinalPosition[j] = kQuad[corner][j];
                    vertex.HiresPosition[j] = kQuad[corner][j] * 16;
                }
                std::fill_n(vertex.FinalColor, 3, 0x1FF);
                vertex.TexCoords[axis] = (s16)((start + (corner == 1 || corner == 2 ? span : 0)) * 16);
                vertex.TexCoords[1 - axis] = (s16)(corner >= 2 ? kSize * 16 : 0);
                polygon.Vertices[i] = &vertex;
                polygon.FinalZ[i] = 0x1000;
                polygon.FinalW[i] = 0x1000 + corner * w;
            }
            polygon.NumVertices = 4;
            polygon.Attr = 31 << 16;
            polygon.TexParam = 7 << 26 | 3 << 23 | 3 << 20 | (mirrored ? 15 : 3) << 16 | (axis * kSize * kSize * 2 / 8);
            polygon.FacingView = true;
            polygon.YTop = kQuad[0][1];
            polygon.YBottom = kQuad[2][1];
            gpu3d.RenderPolygonRAM[0] = &polygon;
            gpu3d.RenderNumPolygons = 1;
            gpu3d.RenderDispCnt = 1;
            console.Gpu->TexUpscale = filter;
            // two dark clear colors in turn
            scene = 3 - scene;
            console.Render(scene);
            int width = 0, height = 0;
            const std::vector<u8> pixels = console.ReadPicture(width, height);
            std::vector<int> colors(width * height);
            // red and blue are swapped in the image
            for (int i = 0; i < width * height; i++)
                colors[i] = pixels[i * 4 + 2] > 200 ? 1 : pixels[i * 4] > 200 ? 2 : 0;
            return colors;
        };

        for (int filter : {TexUpscale_Off, TexUpscale_xBRZ})
            for (int axis : {0, 1})
                for (int w : {0, 0x777, 0x1555})
                {
                    // few texels over many pixels, all red after a border and all blue before it
                    for (int border : {0, -1920})
                    {
                        const std::vector<int> after = draw(filter, border, 8, axis, false, w, 0);
                        const std::vector<int> before = draw(filter, border - 8, 8, axis, false, w, 0);
                        CHECK_EQ(0, (int)std::count(after.begin(), after.end(), 2));
                        CHECK_EQ(0, (int)std::count(before.begin(), before.end(), 1));
                    }
                    // the rest is slow at a high scale and the same there
                    if (scale > 4)
                        continue;
                    for (int first = 0; first < 4; first++)
                        for (int start : {0, -64, -1984})
                        {
                            const std::vector<int> colors = draw(filter, start, kSize, axis, false, w, first);
                            int opposite = 0;
                            for (size_t i = 1; i + 1 < colors.size(); i++)
                                opposite += colors[i - 1] == 0 && colors[i] == 2 && colors[i + 1] == 1;
                            CHECK_EQ(0, opposite);
                        }
                    // without perspective many pixels are right on a border, where negative coordinates round differently
                    if (w == 0)
                        continue;
                    // elsewhere they show what the ones two widths further do; a texel off would differ in more than half of the rows
                    for (bool mirrored : {false, true})
                    {
                        const std::vector<int> negative = draw(filter, -100, kSize, axis, mirrored, w, 0);
                        const std::vector<int> positive = draw(filter, 28, kSize, axis, mirrored, w, 0);
                        int differ = 0;
                        for (size_t i = 0; i < negative.size(); i++)
                            differ += negative[i] != positive[i];
                        CHECK(differ < 192 * scale / 8);
                    }
                }
        CHECK(!console.Renderer->HasFailed());
    }
    CHECK_EQ(0, (int)glGetError());
}

// A textured line, on one pixel (two triangles) and on several, looks the same with the texture upscaled where that has one color.
TEST(VulkanRenderer, UpscaledTexturesOnLines)
{
    Console console;
    CHECK(console.Create(4));
    GPU3D& gpu3d = console.Gpu->GPU3D;
    console.Render(1);
    // 16 x 16 direct colors, red with a blue lower right quarter
    for (int i = 0; i < 256; i++)
    {
        const u16 color = i / 16 >= 8 && i % 16 >= 8 ? 0xFC00 : 0x801F;
        memcpy(&console.Gpu->VRAMFlat_Texture[i * 2], &color, 2);
    }
    console.Renderer->S->TexMemDirtyAll = true;
    int scene = 1;
    for (int length : {0, 20})
    {
        Vertex vertices[2] {};
        for (int i : {0, 1})
        {
            vertices[i].FinalPosition[0] = 100 + i * length;
            vertices[i].FinalPosition[1] = 60;
            vertices[i].HiresPosition[0] = vertices[i].FinalPosition[0] * 16;
            vertices[i].HiresPosition[1] = 60 * 16;
            std::fill_n(vertices[i].FinalColor, 3, 0x1FF);
            // in the blue quarter, a width further left than the texture
            vertices[i].TexCoords[0] = vertices[i].TexCoords[1] = -4 * 16;
        }
        Polygon polygon {};
        polygon.NumVertices = 3;
        polygon.Vertices[0] = &vertices[0];
        polygon.Vertices[1] = polygon.Vertices[2] = &vertices[1];
        std::fill_n(polygon.FinalZ, 3, 0x1000);
        std::fill_n(polygon.FinalW, 3, 0x1000);
        polygon.Attr = 31 << 16;
        polygon.TexParam = 7 << 26 | 1 << 23 | 1 << 20 | 3 << 16;
        polygon.Type = 1;
        polygon.YTop = polygon.YBottom = 60;
        polygon.XTop = 100;
        polygon.XBottom = 100 + length;
        gpu3d.RenderPolygonRAM[0] = &polygon;
        gpu3d.RenderNumPolygons = 1;
        gpu3d.RenderDispCnt = 1;
        std::vector<int> blue[2];
        for (int filter : {TexUpscale_Off, TexUpscale_xBRZ})
        {
            console.Gpu->TexUpscale = filter;
            scene = 3 - scene;
            console.Render(scene);
            int width = 0, height = 0;
            const std::vector<u8> pixels = console.ReadPicture(width, height);
            // red and blue are swapped in the image, and the clear colors are dark
            for (int i = 0; i < width * height; i++)
            {
                CHECK(pixels[i * 4 + 2] < 200);
                if (pixels[i * 4] > 200)
                    blue[filter].push_back(i);
            }
        }
        CHECK(length ? !blue[0].empty() : blue[0].size() == 16);
        CHECK(blue[0] == blue[1]);
    }
    CHECK(!console.Renderer->HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

// The compositor's programs for depth effects, built ahead once, change nothing in the picture or the state a Blit needs.
TEST(VulkanRenderer, PreparesDepthEffectsOnce)
{
    Console console;
    CHECK(console.Create(2));
    console.Render(1);
    CHECK(console.Renderer->PrepareDepthEffects());
    CHECK(!console.Renderer->PrepareDepthEffects());
    CHECK(console.Shows(1, 512, 384));
    console.Renderer->Blit(*console.Gpu);
    CHECK(!console.Renderer->HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

// The kept picture's depth and camera go with its color.
TEST(VulkanRenderer, KeepsTheDepthWithThePicture)
{
    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    const GPU& gpu = *console.Gpu;
    GLuint output = 0;
    glGenTextures(1, &output);
    GLint texture = 0, keptTexture = 0;
    int scene = 0;
    console.Render(++scene);
    // from here on depth comes with the render it is asked for
    CHECK(console.WaitForDepth(output));
    renderer.SetOutputDepthTexture(0, 0);
    console.Render(++scene);
    CHECK_EQ(0, console.Depth(texture));

    // turned on for this render, so the picture before it has none
    renderer.SetOutputDepthTexture(0, output);
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(++scene);
    CHECK_EQ(0, console.Depth(texture));
    renderer.Blit(gpu);
    const int first = console.Depth(texture);
    CHECK(first > 0);
    for (int i = 1; i < 6; i++)
    {
        CHECK(renderer.KeepFrameForBlit(gpu));
        console.Render(++scene);
        CHECK_EQ(first + i - 1, console.Depth(keptTexture));
        CHECK_EQ((int)texture, (int)keptTexture);
        CHECK(console.Shows(scene - 1, 512, 384));
        renderer.Blit(gpu);
        CHECK_EQ(first + i, console.Depth(texture));
        CHECK(texture != keptTexture);
    }
    // turned off again, which frees the kept one's too
    renderer.SetOutputDepthTexture(0, 0);
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(++scene);
    CHECK_EQ(0, console.Depth(texture));
    CHECK(console.Shows(scene - 1, 512, 384));
    renderer.Blit(gpu);
    glDeleteTextures(1, &output);
    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

// A view shift that moves keeps the images, but the compositor follows it, so the Blit goes first; polygons decide when it moves.
TEST(VulkanRenderer, AMovedViewGetsTheBlitFirst)
{
    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    GPU& gpu = *console.Gpu;
    renderer.SetViewWidth(320);
    gpu.GPU3D.RenderViewWidth = 320;
    console.Render(1);
    CHECK(console.Shows(1, 640, 384));

    // the view moved but no polygons for it yet: nothing changes
    renderer.SetViewShift(16, 0);
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(2);
    CHECK(console.Shows(1, 640, 384));
    renderer.Blit(gpu);
    CHECK_EQ(0, renderer.GetOutputShiftX());

    gpu.GPU3D.RenderViewShiftX = 16;
    CHECK(!renderer.KeepFrameForBlit(gpu));
    CHECK(console.Shows(2, 640, 384));
    renderer.Blit(gpu);
    console.Render(3);
    CHECK_EQ(16, renderer.GetOutputShiftX());
    CHECK(console.Shows(3, 640, 384));
    CHECK(console.Captures(3));

    // moved between the two calls: the Blit shows the new render, as the compositor has its view
    CHECK(renderer.KeepFrameForBlit(gpu));
    gpu.GPU3D.RenderViewShiftX = 8;
    console.Render(4);
    CHECK(console.Shows(4, 640, 384));
    renderer.Blit(gpu);

    // a new scale along with it
    renderer.SetRenderSettings(3);
    CHECK(!renderer.KeepFrameForBlit(gpu));
    CHECK(console.Shows(4, 640, 384));
    renderer.Blit(gpu);
    console.Render(5);
    CHECK(console.Shows(5, 960, 576));
    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

// While the camera looks around the images have one size for all places of the view, also when polygons of another size are still drawn.
TEST(VulkanRenderer, AViewThatMovesKeepsItsSize)
{
    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    GPU3D& gpu3d = console.Gpu->GPU3D;
    CHECK(renderer.FitsWidestView());
    int scene = 0;
    // from the zoom step's view, then from a look at the zoom step before it, whose end neither view after it has in the middle of its way
    for (const int drawnWidth : {342, 548})
    {
        gpu3d.RenderViewWidth = drawnWidth;
        gpu3d.RenderViewMargin = drawnWidth == 342 ? 0 : 48;
        gpu3d.RenderViewShiftX = drawnWidth == 342 ? 0 : 102;
        gpu3d.RenderViewShiftY = 0;
        renderer.SetViewWidth(590);
        renderer.SetViewMargin(60);
        for (int shift = -81; shift <= 81; shift += 27)
        {
            renderer.SetViewShift(shift, shift / 9);
            console.Render(++scene);
            CHECK_EQ(590, renderer.GetOutputWidth());
            CHECK_EQ(60, renderer.GetOutputMargin());
            // all of the drawn view is in it
            const int room = (590 - drawnWidth) / 2;
            CHECK(std::abs(renderer.GetOutputShiftX() - gpu3d.RenderViewShiftX) <= room);
            CHECK(console.Shows(scene, 590 * 2, (192 + 2 * 60) * 2));
        }
        // the first polygons for it, then every place it moves to
        gpu3d.RenderViewWidth = 590;
        gpu3d.RenderViewMargin = 60;
        for (int shift = -81; shift <= 81; shift += 27)
        {
            gpu3d.RenderViewShiftX = shift;
            console.Render(++scene);
            CHECK_EQ(590, renderer.GetOutputWidth());
            CHECK_EQ(shift, renderer.GetOutputShiftX());
            CHECK(console.Shows(scene, 590 * 2, (192 + 2 * 60) * 2));
        }
    }
    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

// Adaptive 3D draws the first polygons of another view, as the frontend shows that view's part of the picture from then on.
TEST(VulkanRenderer, AdaptiveDrawsTheFirstFrameOfAView)
{
    for (int rendersBefore = 4; rendersBefore < 6; rendersBefore++)
    {
        Console console;
        CHECK(console.Create(1));
        VulkanRenderer& renderer = *console.Renderer;
        GPU& gpu = *console.Gpu;
        gpu.Adaptive3D = 2;
        renderer.SetViewWidth(548);
        gpu.GPU3D.RenderViewWidth = 342;
        int scene = 0, leftOut = 0;
        for (int i = 0; i < rendersBefore; i++)
        {
            console.Render(++scene);
            leftOut += !console.Shows(scene, 548, 192);
            renderer.Blit(gpu);
        }
        CHECK(leftOut > 0);
        // the images are as big as the new view already
        gpu.GPU3D.RenderViewWidth = 548;
        console.Render(++scene);
        CHECK(console.Shows(scene, 548, 192));
        CHECK(!renderer.HasFailed());
    }
}

TEST(VulkanRenderer, ARenderThatResizesGetsTheBlitFirst)
{
    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    const GPU& gpu = *console.Gpu;
    console.Render(1);
    renderer.SetRenderSettings(3);
    CHECK(!renderer.KeepFrameForBlit(gpu));
    CHECK(console.Shows(1, 512, 384));
    renderer.Blit(gpu);
    console.Render(2);
    CHECK(console.Shows(2, 768, 576));
    CHECK(renderer.KeepFrameForBlit(gpu));

    // polygons that got a wide view after all: the new size has no picture but the render's
    console.Gpu->GPU3D.RenderViewWidth = 320;
    console.Render(3);
    CHECK(console.Shows(3, 960, 576));
    CHECK(renderer.GetOutputWidth() == 320);
    renderer.Blit(gpu);
    CHECK(console.Shows(3, 960, 576));

    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

TEST(VulkanRenderer, AFailedRenderLeavesTheKeptPicture)
{
    Console console;
    CHECK(console.Create(2));
    VulkanRenderer& renderer = *console.Renderer;
    const GPU& gpu = *console.Gpu;
    console.Render(1);
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(2);
    renderer.Blit(gpu);
    CHECK(renderer.KeepFrameForBlit(gpu));
    const PFNGLCLIENTWAITSYNCPROC clientWaitSync = pcgl_glClientWaitSync;
    pcgl_glClientWaitSync = [](GLsync, GLbitfield, GLuint64) { return (GLenum)GL_WAIT_FAILED; };
    console.Render(3);
    pcgl_glClientWaitSync = clientWaitSync;
    // before the submit into the image that the last Blit read
    CHECK(renderer.HasFailed());
    CHECK(console.Shows(2, 512, 384));
    renderer.Blit(gpu);
    CHECK(renderer.KeepFrameForBlit(gpu));
    console.Render(4);
    CHECK(console.Shows(2, 512, 384));
}

// The DS and the software renderer fill the pixel; a GPU's line there is empty or in the next row or column.
TEST(VulkanRenderer, ALineOnOnePixelFillsIt)
{
    Console console;
    CHECK(console.Create(1));
    VulkanRenderer& renderer = *console.Renderer;
    GPU3D& gpu3d = console.Gpu->GPU3D;
    constexpr int x = 100, y = 60;
    Vertex vertex {};
    vertex.FinalPosition[0] = x;
    vertex.FinalPosition[1] = y;
    vertex.HiresPosition[0] = x * 16;
    vertex.HiresPosition[1] = y * 16;
    std::fill_n(vertex.FinalColor, 3, 0x1FF);
    Polygon polygon {};
    polygon.NumVertices = 3;
    std::fill_n(polygon.Vertices, 3, &vertex);
    std::fill_n(polygon.FinalZ, 3, 0x1000);
    std::fill_n(polygon.FinalW, 3, 0x1000);
    polygon.Type = 1;
    polygon.YTop = polygon.YBottom = y;
    polygon.XTop = polygon.XBottom = x;
    gpu3d.RenderPolygonRAM[0] = &polygon;
    gpu3d.RenderNumPolygons = 1;
    gpu3d.RenderClearAttr2 = 0x7FFF;

    SoftRenderer soft;
    int scene = 0;
    for (const u32 alpha : {31u, 16u})
    {
        polygon.Attr = alpha << 16;
        polygon.Translucent = alpha < 31;
        renderer.SetRenderSettings(1);
        console.Render(++scene);
        soft.RenderFrame(*console.Gpu);
        const u32 clear = renderer.GetLine(0)[0];
        for (int row = 0; row < 192; row++)
        {
            const u32* vulkanLine = renderer.GetLine(row);
            const u32* softLine = soft.GetLine(row);
            for (int column = 0; column < 256; column++)
            {
                const bool filled = row == y && column == x;
                CHECK((vulkanLine[column] != clear) == filled && (softLine[column] != softLine[0]) == filled);
            }
        }

        renderer.SetRenderSettings(4);
        console.Render(++scene);
        int width = 0, height = 0;
        const std::vector<u8> pixels = console.ReadPicture(width, height);
        CHECK(width == 1024 && height == 768);
        for (int i = 0; i < width * height; i++)
        {
            const bool filled = i / width / 4 == y && i % width / 4 == x;
            CHECK((memcmp(&pixels[i * 4], pixels.data(), 4) != 0) == filled);
        }
    }
    CHECK(!renderer.HasFailed());
    CHECK_EQ(0, (int)glGetError());
}

}
