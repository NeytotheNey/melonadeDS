// VulkanRenderer's calls in the orders the core makes them, on a console without a game, whose scenes are only a clear color

// before Test.h, whose TEST the JIT's emitter has a function of
#include "NDS.h"

#include <memory>
#include <vector>

#include "GPU3D_Vulkan.h"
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

    // Whether a Blit now reads all of scene, at this size.
    bool Shows(int scene, int width, int height)
    {
        glActiveTexture(GL_TEXTURE1);
        Renderer->SetupAccelFrame();
        GLint texture = 0, w = 0, h = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        glBindFramebuffer(GL_FRAMEBUFFER, Framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, (GLuint)texture, 0);
        std::vector<u8> pixels((size_t)w * h * 4);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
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

    // new hidden textures and new sun shadows
    const u32 hidden = 1;
    renderer.SetHiddenTextures(&hidden, 1);
    console.Render(++scene);
    CHECK(console.Shows(scene, 768, 576));
    SunShadows sun;
    sun.On = true;
    renderer.SetSunShadows(sun);
    console.Render(++scene);
    CHECK(console.Shows(scene, 768, 576));
    CHECK_EQ(1, (int)gpu.Adaptive3DCount.Why[AdaptiveWhy_Textures]);
    CHECK_EQ(1, (int)gpu.Adaptive3DCount.Why[AdaptiveWhy_Sun]);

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

}
