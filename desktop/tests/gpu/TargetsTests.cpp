// The core's VulkanTargets and its recorded passes on a real GPU
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

#include "GpuTest.h"
#include "GPU3D_Vulkan_Record.h"
#include "GPU3D_Vulkan_Scene.h"

namespace Tests
{

namespace
{

using namespace melonDS;

// as the color image stores it
struct Pixel
{
    int B, G, R, A;
};

struct Quad
{
    int X0, Y0, X1, Y1;
    u32 Depth = 0x400000;
    // R, G, B of 0 to 255 and alpha of 0 to 31
    std::array<u8, 4> Color {255, 255, 255, 31};
    u32 PolyID = 0;
    bool Fog = false;
};

constexpr u32 kFar = 0x600000, kMiddle = 0x400000, kNear = 0x200000;
constexpr VkImageUsageFlags kColorUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

// The renderer's parts around the targets, with color images of its own and all three targets copied back after each render.
struct Rig
{
    std::unique_ptr<VulkanDevice> Device = MakeTestDevice();
    VulkanImage Colors[kVkFrames];
    VulkanBuffer Copies[kVkFrames];
    VulkanPipelines Pipelines;
    VulkanTextures Textures;
    VulkanFrames Frames;
    VulkanTargets Targets;
    std::unique_ptr<VkScene> Scene = std::make_unique<VkScene>();
    std::unique_ptr<VkDrawList> Draws = std::make_unique<VkDrawList>();
    std::vector<u8> Texture = std::vector<u8>(512*1024), Palette = std::vector<u8>(128*1024);
    bool TexturesFresh = true;
    // of the last render
    u32 Last = 0;

    ~Rig()
    {
        if (!Device)
            return;
        Frames.WaitAll();
        Targets.Destroy();
        for (u32 i = 0; i < kVkFrames; i++)
        {
            Device->DestroyImage(Colors[i]);
            Device->DestroyBuffer(Copies[i]);
        }
        Frames.Destroy();
        Textures.Destroy();
        Pipelines.Destroy();
    }

    // all but the targets
    bool Open()
    {
        return Device && Pipelines.Create(*Device, "") && Textures.Create(*Device) && Frames.Create(*Device, Pipelines, Textures);
    }

    // new color images and copy buffers, and an empty scene for them
    bool MakeColors(int width, int height, int scale = 1)
    {
        for (u32 i = 0; i < kVkFrames; i++)
        {
            Device->DestroyImage(Colors[i]);
            Device->DestroyBuffer(Copies[i]);
            if (!Device->CreateImage(Colors[i], (u32)width, (u32)height, kVkColorFormat, kColorUsage, VK_IMAGE_ASPECT_COLOR_BIT)
                || !Device->CreateBuffer(Copies[i], (VkDeviceSize)width * height * 13, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                         VulkanDevice::BufferKind::Readback))
                return false;
        }
        ClearScene(width, height, scale);
        return true;
    }

    bool ResizeTargets(bool keep = true)
    {
        return Targets.Resize(*Device, Pipelines, Scene->Width, Scene->Height, {Colors[0].View, Colors[1].View}, keep);
    }

    bool Start(int width, int height, int scale = 1, bool keep = true)
    {
        return Open() && MakeColors(width, height, scale) && ResizeTargets(keep);
    }

    // the clear plane is black, polygon ID 0 and as far away as it can be
    void ClearScene(int width, int height, int scale)
    {
        VkScene& s = *Scene;
        s.Config = {};
        s.Config.ScreenSize[0] = (float)width;
        s.Config.ScreenSize[1] = (float)height;
        s.Config.PosScale = 1;
        s.Push = {};
        s.Push.Scale = scale;
        s.Width = width;
        s.Height = height;
        s.Scale = scale;
        s.HasPolygons = true;
        s.EdgeMark = s.EdgePass = s.FogPass = s.DepthTags = false;
        s.NumVertices = s.NumIndices = s.NumEdges = 0;
        SetClear({0, 0, 0, 0}, 0, false, 0xFFFFFF);
        Draws->NumDraws = 0;
    }

    // color is R, G, B and alpha of 0 to 31, as the DS's registers have it
    void SetClear(const std::array<int, 4>& color, int polyID, bool fog, u32 depth)
    {
        VkScene& s = *Scene;
        const int stored[4] = {color[2], color[1], color[0], color[3]};
        for (int i = 0; i < 4; i++)
            s.ClearColor[i] = (float)stored[i] / 31.0f;
        s.ClearAttr[0] = (float)polyID / 63.0f;
        s.ClearAttr[1] = s.ClearAttr[3] = 0;
        s.ClearAttr[2] = fog;
        s.ClearDepth = s.Push.ClearDepth = (float)depth / 16777216.0f;
        s.Push.PolyID = polyID;
    }

    // the scissor starts as the whole target
    VkDraw& Add(const Quad& quad, const VkPipelineKey& key, u32 polyID)
    {
        VkScene& s = *Scene;
        VkSceneVertex v {};
        u32 z, bits;
        VkPackDepth(quad.Depth, true, z, bits);
        v.Position[2] = (u16)z;
        v.Position[3] = 0x8000;
        std::copy(quad.Color.begin(), quad.Color.end(), v.Color);
        v.Attr = bits | (quad.PolyID << 24) | ((u32)quad.Fog << 15);
        const u32 first = s.NumVertices, firstIndex = s.NumIndices;
        for (int i = 0; i < 4; i++)
        {
            v.Position[0] = (u16)(i & 1 ? quad.X1 : quad.X0);
            v.Position[1] = (u16)(i & 2 ? quad.Y1 : quad.Y0);
            s.EdgeInfo[s.NumVertices] = 0;
            s.Vertices[s.NumVertices++] = v;
        }
        for (const u32 i : {0, 1, 2, 2, 1, 3})
            s.Indices[s.NumIndices++] = (u16)(first + i);
        // without it the frame leaves EdgeInfo out, and the edge builds of the shaders would read what nobody wrote
        s.EdgeMark |= key.EdgeMark;
        const VkStencil stencil = (VkStencil)key.Stencil;
        VkDraw& draw = Draws->Draws[Draws->NumDraws++];
        draw = {key, firstIndex, 6, 0, 0, s.Height, VkStencilRef(stencil, polyID), kVkStencilStates[stencil].ReadMask,
            VkStencilWriteMask(stencil, polyID)};
        return draw;
    }

    // a draw of the clear bitmap, which writes all, or of the stencil clear, which writes no color
    VkDraw& AddFull(VkProgram program, VkStencil stencil)
    {
        const bool all = program == VkProgram_ClearBitmap;
        VkPipelineKey key {};
        key.Program = program;
        key.Stencil = stencil;
        key.DepthCompare = VkCompare_Always;
        key.DepthWrite = all;
        key.ColorWrite = all;
        key.AttrMask = all ? 15 : 0;
        VkDraw& draw = Draws->Draws[Draws->NumDraws++];
        draw = {key, 0, 0, 0, 0, Scene->Height, VkStencilRef(stencil, 0), kVkStencilStates[stencil].ReadMask, VkStencilWriteMask(stencil, 0)};
        return draw;
    }

    // records and submits what record does, without waiting for it
    bool Submit(const std::function<bool(const VkFrame&)>& record)
    {
        VkFrame* frame = Frames.Begin();
        if (!frame)
            return false;
        Last = frame->Index;
        Frames.Upload(*frame, *Scene);
        VkTextureDirty dirty;
        dirty.TextureChanged = dirty.PaletteChanged = TexturesFresh;
        if (TexturesFresh)
        {
            dirty.Texture = NonStupidBitField<1024>(0, 1024);
            dirty.Palette = NonStupidBitField<256>(0, 256);
        }
        TexturesFresh = false;
        Textures.Upload(frame->Cmd, frame->Index, Texture.data(), Palette.data(), dirty);
        Barrier(frame->Cmd, Colors[Last].Image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        const bool ok = record(*frame);
        if (ok)
            RecordCopies(frame->Cmd);
        return Frames.Submit(*frame, VK_NULL_HANDLE, VK_NULL_HANDLE) && ok;
    }

    bool RenderAhead()
    {
        return Submit([&](const VkFrame& frame) { return RecordVkScene(*Device, Pipelines, Targets, frame, *Scene, *Draws); });
    }

    bool Finish()
    {
        return Frames.WaitAll() && Device->InvalidateBuffer(Copies[0]) && Device->InvalidateBuffer(Copies[1]);
    }

    bool Render() { return RenderAhead() && Finish(); }

    void Barrier(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to)
    {
        const VkImageMemoryBarrier barrier {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT,
            VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image,
            {aspect, 0, 1, 0, 1}};
        Device->Vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr,
                                        1, &barrier);
    }

    // color, and with Targets.Keep attributes, depth and stencil, one after the other
    void RecordCopies(VkCommandBuffer cmd)
    {
        const VulkanApi& vk = Device->Vk;
        const u32 width = (u32)Scene->Width, height = (u32)Scene->Height;
        const VkDeviceSize part = (VkDeviceSize)width * height * 4;
        const auto copy = [&](VkImage image, u32 index, VkImageAspectFlags aspect) {
            const VkBufferImageCopy region {part * index, 0, 0, {aspect, 0, 0, 1}, {}, {width, height, 1}};
            vk.vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, Copies[Last].Buffer, 1, &region);
        };
        Barrier(cmd, Colors[Last].Image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        copy(Colors[Last].Image, 0, VK_IMAGE_ASPECT_COLOR_BIT);
        if (Targets.Keep)
        {
            Barrier(cmd, Targets.Attr.Image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            Barrier(cmd, Targets.Depth.Image, VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT,
                    VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            copy(Targets.Attr.Image, 1, VK_IMAGE_ASPECT_COLOR_BIT);
            copy(Targets.Depth.Image, 2, VK_IMAGE_ASPECT_DEPTH_BIT);
            copy(Targets.Depth.Image, 3, VK_IMAGE_ASPECT_STENCIL_BIT);
        }
        const VkMemoryBarrier toCpu {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
        vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &toCpu, 0, nullptr, 0, nullptr);
    }

    [[nodiscard]] const u8* Copied(int target, int x, int y) const
    {
        const size_t pixels = (size_t)Scene->Width * Scene->Height, bytes = target == 3 ? 1 : 4;
        return (const u8*)Copies[Last].Mapped + pixels * 4 * target + ((size_t)y * Scene->Width + x) * bytes;
    }

    // as the depth target holds it: 24 bits, or a float whose rounding to them is given
    [[nodiscard]] int Depth(int x, int y) const
    {
        if (Device->Caps.DepthFormat == VK_FORMAT_D24_UNORM_S8_UINT)
        {
            u32 bits;
            memcpy(&bits, Copied(2, x, y), 4);
            return (int)(bits & 0xFFFFFF);
        }
        float value;
        memcpy(&value, Copied(2, x, y), 4);
        return (int)std::lround((double)value * 16777215.0);
    }

    [[nodiscard]] int Stencil(int x, int y) const { return *Copied(3, x, y); }

    [[nodiscard]] bool ColorIs(int x, int y, const Pixel& want, int delta = 1) const { return Is(0, x, y, {want.B, want.G, want.R, want.A}, delta); }

    // polygon ID, one level off in some clears too, edge bits of 0 to 3 and fog flag; the alpha is never written
    [[nodiscard]] bool AttrIs(int x, int y, int polyID, int edge, bool fog) const
    {
        return Is(1, x, y, {(int)std::lround(polyID * 255 / 63.0), edge * 85, fog * 255, 0}, 1);
    }

    [[nodiscard]] bool DepthIs(int x, int y, u32 depth, int delta = 1) const
    {
        const int got = Depth(x, y);
        if (std::abs(got - (int)depth) <= delta)
            return true;
        std::printf("depth at %d, %d: %06X, not %06X\n", x, y, (u32)got, depth);
        return false;
    }

    [[nodiscard]] bool StencilIs(int x, int y, int want) const
    {
        if (Stencil(x, y) == want)
            return true;
        std::printf("stencil at %d, %d: %02X, not %02X\n", x, y, (u32)Stencil(x, y), (u32)want);
        return false;
    }

    // nothing failed and the validation layer has no complaints
    [[nodiscard]] bool Clean() const { return !Device->HasFailed() && !Device->ValidationErrors; }

private:
    [[nodiscard]] bool Is(int target, int x, int y, const std::array<int, 4>& want, int delta) const
    {
        const u8* got = Copied(target, x, y);
        for (int i = 0; i < 4; i++)
        {
            if (std::abs(got[i] - want[i]) <= delta)
                continue;
            std::printf("%s at %d, %d: %d %d %d %d, not %d %d %d %d\n", target ? "attributes" : "color", x, y, got[0], got[1], got[2], got[3],
                        want[0], want[1], want[2], want[3]);
            return false;
        }
        return true;
    }
};

VkPipelineKey SceneKey(VkRenderMode mode, VkStencil stencil, VkCompare compare, bool depthWrite, VkBlend blend = VkBlend_Off)
{
    VkPipelineKey key {};
    key.Program = VkProgram_Scene;
    key.Mode = mode;
    key.Stencil = stencil;
    key.DepthCompare = compare;
    key.DepthWrite = depthWrite;
    key.Blend = blend;
    key.ColorWrite = mode != VkRenderMode_ShadowMask;
    if (mode == VkRenderMode_Opaque)
        key.AttrMask = VkAttrMask_PolyID | VkAttrMask_Fog;
    return key;
}

VkPipelineKey OpaqueKey(bool edgeMark = false)
{
    VkPipelineKey key = SceneKey(VkRenderMode_Opaque, VkStencil_Opaque, VkCompare_Less, true);
    key.EdgeMark = edgeMark;
    if (edgeMark)
        key.AttrMask |= VkAttrMask_Edge;
    return key;
}

// Replaces a function of the device with one that counts its calls and can fail one of them, until it goes.
template <auto Member, class Function = std::remove_reference_t<decltype(std::declval<VulkanApi&>().*Member)>>
struct Hook;

template <auto Member, class Result, class... Args>
struct Hook<Member, Result (VKAPI_PTR*)(Args...)>
{
    static inline Result (VKAPI_PTR* Real)(Args...) = nullptr;
    static inline int Calls = 0;
    // the number of the call that fails, -1 for none
    static inline int FailAt = -1;
    VulkanApi& Vk;

    explicit Hook(VulkanApi& vk, int failAt = -1) : Vk(vk)
    {
        Real = vk.*Member;
        Calls = 0;
        FailAt = failAt;
        vk.*Member = Call;
    }
    ~Hook() { Vk.*Member = Real; }
    Hook(const Hook&) = delete;
    Hook& operator=(const Hook&) = delete;

    static VKAPI_ATTR Result VKAPI_CALL Call(Args... args)
    {
        [[maybe_unused]] const int call = Calls++;
        if constexpr (std::is_same_v<Result, VkResult>)
            if (call == FailAt)
                return VK_ERROR_OUT_OF_DEVICE_MEMORY;
        return Real(args...);
    }
};

// 8 bits of a 5-bit channel
int Unorm(int value) { return (int)std::lround(value * 255 / 31.0); }

// what a 24-bit target holds of depth / 2^24, which is one less in the upper half
u32 StoredDepth(u32 depth) { return depth < 0x800000 ? depth : depth - 1; }

}

TEST(VulkanTargets, ClearsAtEveryScale)
{
    Rig rig;
    CHECK(rig.Open());
    for (int scale = 1; scale <= 16; scale++)
    {
        const int width = 256 * scale, height = 192 * scale;
        if ((u32)width > rig.Device->Caps.MaxWidth || (u32)height > rig.Device->Caps.MaxHeight)
            break;
        CHECK(rig.MakeColors(width, height, scale) && rig.ResizeTargets());
        CHECK_EQ(width, rig.Targets.Width);
        CHECK_EQ(height, rig.Targets.Height);
        rig.SetClear({scale, 31 - scale, 7, 20}, scale * 3, scale & 1, (0x1234 * 0x200) + 0x1FF);
        CHECK(rig.Render());
        CHECK(rig.ColorIs(0, 0, {Unorm(7), Unorm(31 - scale), Unorm(scale), Unorm(20)}));
        CHECK(rig.AttrIs(0, 0, scale * 3, 0, scale & 1));
        CHECK(rig.DepthIs(0, 0, 0x2469FF, 0));
        CHECK(rig.StencilIs(0, 0, 0xFF));
        // the same everywhere
        const size_t pixels = (size_t)width * height;
        for (int target = 0; target < 3; target++)
            CHECK(!memcmp(rig.Copied(target, 0, 0), rig.Copied(target, 1, 0), (pixels - 1) * 4));
        CHECK(!memcmp(rig.Copied(3, 0, 0), rig.Copied(3, 1, 0), pixels - 1));
    }
    CHECK(rig.Clean());
}

// every level of each register field; NVIDIA's clears have 20 / 31, 32 / 63 and 53 / 63 a level low, in OpenGL too
TEST(VulkanTargets, ClearValues)
{
    Rig rig;
    CHECK(rig.Start(8, 8));
    for (int i = 0; i < 64; i++)
    {
        const std::array<int, 4> color {i & 31, 31 - (i & 31), (i * 7) & 31, (i * 11) & 31};
        const u32 depth = (((u32)i * 0x7FFF / 63) * 0x200) + 0x1FF;
        rig.SetClear(color, i, i & 1, depth);
        CHECK(rig.Render());
        CHECK(rig.ColorIs(7, 7, {Unorm(color[2]), Unorm(color[1]), Unorm(color[0]), Unorm(color[3])}));
        CHECK(rig.AttrIs(7, 7, i, 0, i & 1));
        CHECK(rig.DepthIs(7, 7, StoredDepth(depth), 0));
    }
    CHECK(rig.Clean());
}

TEST(VulkanTargets, ClearBitmap)
{
    Rig rig;
    for (u32 y = 0; y < 256; y++)
        for (u32 x = 0; x < 256; x++)
        {
            const u16 color = (u16)((x & 31) | ((y & 31) << 5) | (((x + y) & 31) << 10) | ((x & 1) << 15));
            const u16 depth = (u16)((x << 7 | (y & 0x7F)) | ((y & 1) << 15));
            memcpy(&rig.Texture[0x40000 + (y * 256 + x) * 2], &color, 2);
            memcpy(&rig.Texture[0x60000 + (y * 256 + x) * 2], &depth, 2);
        }
    CHECK(rig.Start(64, 32, 2));
    rig.SetClear({1, 2, 3, 4}, 21, true, 0x1FF);
    rig.Scene->ClearBitmap = true;
    rig.Scene->Push.OffsetX = 240;
    rig.Scene->Push.OffsetY = 250;
    rig.AddFull(VkProgram_ClearBitmap, VkStencil_ClearBitmap);
    // the first draw of a scene after it finds its own state
    rig.Add({0, 0, 8, 32, 0, {255, 0, 0, 31}, 9}, OpaqueKey(), 9);
    CHECK(rig.Render());
    const auto expand = [](u32 value) { return (int)std::lround((value ? value * 2 + 1 : 0) * 255 / 63.0); };
    for (int y = 0; y < 32; y++)
        for (int x = 8; x < 64; x++)
        {
            const u32 u = (x / 2 + 240) & 255, v = (y / 2 + 250) & 255;
            CHECK(rig.ColorIs(x, y, {expand((u + v) & 31), expand(v & 31), expand(u & 31), u & 1 ? 255 : 0}));
            CHECK(rig.AttrIs(x, y, 21, 0, v & 1));
            CHECK(rig.DepthIs(x, y, StoredDepth(((u << 7 | (v & 0x7F)) * 0x200) + 0x1FF)));
            CHECK(rig.StencilIs(x, y, 0xFF));
        }
    CHECK(rig.ColorIs(7, 31, {0, 0, 255, 255}));
    CHECK(rig.StencilIs(7, 31, 9));
    CHECK(rig.Clean());
}

TEST(VulkanTargets, Transparent)
{
    for (const bool keep : {false, true})
    {
        Rig rig;
        CHECK(rig.Start(16, 8, 1, keep));
        rig.SetClear({31, 31, 31, 31}, 0, false, 0xFFFFFF);
        for (u32 i = 0; i < kVkFrames; i++)
            CHECK(rig.Render());
        CHECK(rig.ColorIs(3, 3, {255, 255, 255, 255}, 0));
        const auto transparent = [&](const VkFrame& frame) {
            RecordVkTransparent(*rig.Device, rig.Pipelines, rig.Targets, frame);
            // the other two have no content to copy
            rig.Targets.Keep = false;
            return true;
        };
        for (u32 i = 0; i < kVkFrames; i++)
        {
            CHECK(rig.Submit(transparent) && rig.Finish());
            CHECK(rig.ColorIs(0, 0, {0, 0, 0, 0}, 0) && rig.ColorIs(15, 7, {0, 0, 0, 0}, 0));
        }
        CHECK(rig.Clean());
    }
}

// Each preset with polygon ID 5 at the middle depth, over a column for each stencil value and depth it has to tell apart.
TEST(VulkanRecord, StencilPresets)
{
    struct Column
    {
        int Before;
        u32 Depth;
        int After;
        bool Drawn;
    };
    struct Case
    {
        VkStencil Preset;
        VkRenderMode Mode;
        Column Columns[4];
    };
    constexpr VkRenderMode opaque = VkRenderMode_Opaque, trans = VkRenderMode_Translucent, mask = VkRenderMode_ShadowMask;
    const Case cases[] =
    {
        {VkStencil_Off, opaque, {{0xFF, kFar, 0xFF, true}, {0xFF, kNear, 0xFF, false}, {0x07, kFar, 0x07, true}, {0x07, kNear, 0x07, false}}},
        {VkStencil_Opaque, opaque, {{0xFF, kFar, 0x05, true}, {0xFF, kNear, 0xFF, false}, {0x47, kFar, 0x05, true}, {0x47, kNear, 0x47, false}}},
        // only where no polygon was drawn
        {VkStencil_Skirt, opaque, {{0xFF, kFar, 0x05, true}, {0xFF, kNear, 0xFF, false}, {0x07, kFar, 0x07, false}, {0x45, kFar, 0x45, false}}},
        // takes bit 0 off the clear plane's 0xFF where the mask is behind something
        {VkStencil_Clear0Mask, mask, {{0xFF, kFar, 0xFF, false}, {0xFF, kNear, 0xFE, false}, {0xFE, kNear, 0xFE, false}, {0x7F, kNear, 0x7F, false}}},
        // is drawn there, leaving 0x40 | ID with bit 0 of the ID taken off too
        {VkStencil_Clear0Shadow, trans, {{0xFE, kFar, 0x44, true}, {0xFE, kNear, 0xFE, false}, {0xFF, kFar, 0xFF, false}, {0x45, kFar, 0x45, false}}},
        {VkStencil_Clear0Trans, trans, {{0xFF, kFar, 0x45, true}, {0xFE, kFar, 0x44, true}, {0x05, kFar, 0x05, false}, {0xFF, kNear, 0xFF, false}}},
        {VkStencil_Mask, mask, {{0x05, kNear, 0x85, false}, {0x05, kFar, 0x05, false}, {0x46, kNear, 0xC6, false}, {0xFF, kNear, 0xFF, false}}},
        {VkStencil_MaskEqual, mask, {{0x05, kNear, 0x05, false}, {0x05, kFar, 0x85, false}, {0x46, kFar, 0xC6, false}, {0xFF, kFar, 0xFF, false}}},
        // takes the shadow bit off its own ID, translucent or not
        {VkStencil_ShadowCut, mask, {{0x85, kFar, 0x05, false}, {0x86, kFar, 0x86, false}, {0xC5, kFar, 0x45, false}, {0x85, kNear, 0x85, false}}},
        {VkStencil_ShadowDraw, trans, {{0x86, kFar, 0xC5, true}, {0x06, kFar, 0x06, false}, {0xC7, kFar, 0xC5, true}, {0x86, kNear, 0x86, false}}},
        // not twice for the same ID, whatever the shadow bit is
        {VkStencil_Trans, trans, {{0x05, kFar, 0x45, true}, {0x45, kFar, 0x45, false}, {0xC5, kFar, 0xC5, false}, {0xFF, kFar, 0xC5, true}}},
    };

    Rig rig;
    CHECK(rig.Start(16, 8));
    for (const Case& c : cases)
    {
        rig.ClearScene(16, 8, 1);
        for (int i = 0; i < 4; i++)
        {
            VkDraw& before = rig.Add({i * 4, 0, i * 4 + 4, 8, c.Columns[i].Depth, {0, 255, 0, 31}, 1},
                                     SceneKey(VkRenderMode_Opaque, VkStencil_Opaque, VkCompare_Always, true), 0);
            before.StencilRef = (u8)c.Columns[i].Before;
        }
        rig.Add({0, 0, 16, 8, kMiddle, {255, 0, 0, (u8)(c.Mode == trans ? 15 : 31)}, 5}, SceneKey(c.Mode, c.Preset, VkCompare_Less, false), 5);
        CHECK(rig.Render());
        for (int i = 0; i < 4; i++)
        {
            const Column& column = c.Columns[i];
            const bool ok = rig.StencilIs(i * 4 + 2, 3, column.After)
                && rig.ColorIs(i * 4 + 2, 3, column.Drawn ? Pixel {0, 0, 255, c.Mode == trans ? Unorm(15) : 255} : Pixel {0, 255, 0, 255})
                && rig.DepthIs(i * 4 + 2, 3, column.Depth);
            if (!ok)
                std::printf("preset %d, column %d\n", (int)c.Preset, i);
            CHECK(ok);
        }
    }
    CHECK(rig.Clean());
}

// the shadow bit only, and only in the draw's rows
TEST(VulkanRecord, ClearsTheShadowBitInRows)
{
    Rig rig;
    CHECK(rig.Start(8, 16));
    rig.Add({0, 0, 4, 16, kMiddle, {0, 255, 0, 31}}, OpaqueKey(), 0).StencilRef = 0xC7;
    VkDraw& clear = rig.AddFull(VkProgram_StencilClear, VkStencil_MaskClear);
    clear.RowTop = 5;
    clear.RowBottom = 9;
    // the draw after it has all rows again
    rig.Add({4, 0, 6, 16, kMiddle, {255, 0, 0, 31}}, OpaqueKey(), 3);
    CHECK(rig.Render());
    for (int y = 0; y < 16; y++)
    {
        const bool cleared = y >= 5 && y < 9;
        CHECK(rig.StencilIs(1, y, cleared ? 0x47 : 0xC7));
        CHECK(rig.StencilIs(5, y, 3));
        CHECK(rig.StencilIs(7, y, cleared ? 0x7F : 0xFF));
        CHECK(rig.ColorIs(1, y, {0, 255, 0, 255}) && rig.DepthIs(1, y, kMiddle));
        CHECK(rig.ColorIs(5, y, {0, 0, 255, 255}));
        CHECK(rig.ColorIs(7, y, {0, 0, 0, 0}));
    }
    CHECK(rig.Clean());
}

// R 200, G 100, B 40 with alpha 10 / 31 over R 82, G 165, B 247 (10, 20 and 30 of 31) with alpha 25 / 31 and with 5 / 31
TEST(VulkanRecord, BlendPresets)
{
    struct Case
    {
        VkBlend Blend;
        Pixel Over25, Over5;
    };
    const Case cases[] =
    {
        {VkBlend_Off, {40, 100, 200, 82}, {40, 100, 200, 82}},
        // 40 * 10 / 31 + 247 * 21 / 31 = 180, and so on; the alpha is the larger one
        {VkBlend_Trans, {180, 144, 120, 206}, {180, 144, 120, 82}},
        {VkBlend_TransOff, {40, 100, 200, 206}, {40, 100, 200, 82}},
    };
    Rig rig;
    CHECK(rig.Start(8, 8));
    for (const Case& c : cases)
    {
        for (const int alpha : {25, 5})
        {
            rig.ClearScene(8, 8, 1);
            rig.SetClear({10, 20, 30, alpha}, 13, true, 0xFFFFFF);
            rig.Add({0, 0, 4, 8, kMiddle, {200, 100, 40, 10}, 7}, SceneKey(VkRenderMode_Translucent, VkStencil_Trans, VkCompare_Less, false, c.Blend), 7);
            CHECK(rig.Render());
            CHECK(rig.ColorIs(1, 1, alpha == 25 ? c.Over25 : c.Over5));
            // the attribute target has no blending and keeps what isn't in the mask
            CHECK(rig.AttrIs(1, 1, 13, 0, true));
            CHECK(rig.ColorIs(6, 6, {247, 165, 82, Unorm(alpha)}));
        }
    }
    CHECK(rig.Clean());
}

// a bias goes to its draw only, also with the depth-writing shaders and with another program in between
TEST(VulkanRecord, DepthBias)
{
    Rig rig;
    CHECK(rig.Start(16, 4));
    for (const bool wbuffer : {false, true})
    {
        rig.ClearScene(16, 4, 1);
        VkPipelineKey key = OpaqueKey();
        key.WBuffer = wbuffer;
        const int biases[4] = {0, -512, 512, 0};
        for (int i = 0; i < 4; i++)
        {
            rig.Add({i * 4, 0, i * 4 + 4, 4, 0x123400}, key, 1).DepthBias = (float)biases[i];
            if (i == 1)
                rig.AddFull(VkProgram_StencilClear, VkStencil_MaskClear);
        }
        CHECK(rig.Render());
        for (int i = 0; i < 4; i++)
            CHECK(rig.DepthIs(i * 4 + 1, 1, (u32)(0x123400 + biases[i]), 2));
    }
    CHECK(rig.Clean());
}

// The near and the far plane, all depths between them, and a bias past them, which only VulkanDepthRange::ClipOff draws.
TEST(VulkanRecord, DepthAtTheEndsOfItsRange)
{
    for (const VulkanDepthRange range : {VulkanDepthRange::ZeroToOne, VulkanDepthRange::ClipOff, VulkanDepthRange::Control})
    {
        Rig rig;
        rig.Device = MakeTestDevice(range);
        if (!rig.Device || rig.Device->Caps.DepthRange != range)
        {
            std::printf("this GPU doesn't have depth range %d\n", (int)range);
            continue;
        }
        CHECK(rig.Start(16, 8));
        rig.SetClear({0, 0, 0, 0}, 0, false, 0x400000);
        VkPipelineKey key = OpaqueKey();
        key.DepthCompare = VkCompare_Always;
        rig.Add({0, 0, 4, 4, 0}, key, 1);
        rig.Add({4, 0, 8, 4, 0xFFFFFF}, key, 1);
        rig.Add({8, 0, 12, 4, 0x100}, key, 1).DepthBias = -512;
        rig.Add({12, 0, 16, 4, 0xFFFF00}, key, 1).DepthBias = 512;
        rig.Add({0, 4, 16, 8, 0}, key, 1);
        u32 z, bits;
        VkPackDepth(0xFFFFFF, true, z, bits);
        for (const u32 right : {1, 3})
        {
            VkSceneVertex& v = rig.Scene->Vertices[rig.Scene->NumVertices - 4 + right];
            v.Position[2] = (u16)z;
            v.Attr |= bits;
        }
        CHECK(rig.Render());
        CHECK(rig.DepthIs(1, 1, 0, 0) && rig.DepthIs(5, 1, StoredDepth(0xFFFFFF)));
        const bool clips = range != VulkanDepthRange::ClipOff;
        CHECK(rig.DepthIs(9, 1, clips ? 0x400000 : 0, 0) && rig.DepthIs(13, 1, clips ? 0x400000 : StoredDepth(0xFFFFFF)));
        for (int x = 0; x < 16; x++)
            CHECK(rig.DepthIs(x, 5, (u32)(x * 2 + 1) << 19, 256));
        CHECK(rig.Clean());
    }
}

// Polygon 8 in the middle and at the left border, and 63, which is the clear plane's ID too, at the right one, at twice the DS's size.
TEST(VulkanRecord, EdgeAndFog)
{
    Rig rig;
    CHECK(rig.Start(32, 16, 2, false));
    const auto build = [&](bool edge, bool fog, bool alphaOnly) {
        rig.ClearScene(32, 16, 2);
        VkScene& s = *rig.Scene;
        rig.SetClear({31, 0, 0, 31}, 63, false, 0x7FFFFF);
        s.EdgePass = edge;
        s.FogPass = fog;
        s.Config.DispCnt = (edge << 5) | (fog << 7) | (alphaOnly << 6);
        const float edgeColor[3] = {0, 0.4f, 1};
        std::copy_n(edgeColor, 3, s.Config.EdgeColors[1]);
        // R 1, G 0.6, B 0, A 0.2 at half the density
        const float fogColor[4] = {1, 0.6f, 0, 0.2f};
        std::copy_n(fogColor, 4, s.Config.FogColor);
        for (auto& density : s.Config.FogDensity)
            density[0] = 0.5f;
        rig.Add({8, 4, 20, 12, kMiddle, {0, 255, 0, 31}, 8, true}, OpaqueKey(edge), 8);
        rig.Add({0, 4, 6, 12, kMiddle, {0, 255, 0, 31}, 8, false}, OpaqueKey(edge), 8);
        rig.Add({26, 4, 32, 12, kMiddle, {0, 255, 0, 31}, 63, false}, OpaqueKey(edge), 63);
    };
    for (int i = 0; i < 8; i++)
    {
        const bool edge = i & 1, fog = i & 2, alphaOnly = i & 4;
        build(edge, fog, alphaOnly);
        CHECK(rig.Render());
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 32; x++)
            {
                const bool inRows = y >= 4 && y < 12, middle = inRows && x >= 8 && x < 20, left = inRows && x < 6, right = inRows && x >= 26;
                // two pixels thick, and also where the target ends
                const bool nearRow = y < 6 || y >= 10;
                const bool marked = edge && ((middle && (nearRow || x < 10 || x >= 18)) || (left && (nearRow || x < 2 || x >= 4)));
                Pixel want = marked ? Pixel {255, 102, 0, 255} : middle || left || right ? Pixel {0, 255, 0, 255} : Pixel {0, 0, 255, 255};
                if (fog && middle)
                {
                    if (!alphaOnly)
                        want = {want.B / 2, (want.G + 153) / 2, (want.R + 255) / 2, 0};
                    want.A = (255 + 51) / 2;
                }
                CHECK(rig.ColorIs(x, y, want));
            }
    }
    // without polygons only the clear plane is left, as in OpenGL
    build(true, true, false);
    rig.Scene->HasPolygons = false;
    rig.Scene->ClearAttr[2] = 1;
    rig.Draws->NumDraws = 0;
    CHECK(rig.Render());
    CHECK(rig.ColorIs(0, 0, {0, 0, 255, 255}, 0) && rig.ColorIs(16, 8, {0, 0, 255, 255}, 0));
    CHECK(rig.Clean());
}

// a sun shadow over quad, as BuildVkSunShadows adds it
static void AddSunShadow(Rig& rig, const Quad& quad, VkRenderMode mode)
{
    VkScene& s = *rig.Scene;
    const u32 firstIndex = s.NumIndices;
    rig.Add(quad, VkSunKey(mode), 0);
    rig.Draws->NumDraws--;
    for (u32 i = s.NumVertices - 4; i < s.NumVertices; i++)
        s.Vertices[i].Attr |= kVkVtxAttrSunShadow;
    s.SunDraws[s.NumSunDraws++] = {firstIndex, 6, mode};
}

// they raise the attributes' alpha to 0.5 where they are at most their bias behind the depth, and change nothing else
TEST(VulkanRecord, SunShadows)
{
    Rig rig;
    CHECK(rig.Start(32, 16));
    // the views are only the depth resolve's, which these scenes don't have
    int steps;
    CHECK(MakeDepthPipelines(rig.Pipelines, steps) == VkDepthStep::Ready);
    CHECK(rig.Targets.AddDepthOut(rig.Pipelines, {rig.Colors[0].View, rig.Colors[1].View}));
    for (int i = 0; i < 8; i++)
    {
        const bool edge = i & 1, fog = i & 2, otherCamera = i & 4;
        rig.ClearScene(32, 16, 1);
        rig.SetClear({0, 0, 31, 31}, 63, false, 0x7FFFFF);
        rig.Scene->ClearAttr[3] = otherCamera;
        rig.Scene->EdgePass = edge;
        rig.Scene->FogPass = fog;
        rig.Add({0, 0, 32, 12, kMiddle, {0, 255, 0, 31}, 8, true}, OpaqueKey(edge), 8);
        rig.Scene->NumSunDraws = 0;
        CHECK(rig.Render());
        // color and attributes, then the depth, whose copy has bits of no meaning
        std::vector<u8> before(rig.Copied(0, 0, 0), rig.Copied(2, 0, 0));
        std::vector<int> depth;
        for (int at = 0; at < 32 * 16; at++)
            depth.push_back(rig.Depth(at % 32, at / 32));

        const u32 behind = kMiddle + (u32)kVkSunDepthBias;
        AddSunShadow(rig, {2, 2, 10, 6, behind}, VkRenderMode_Opaque);
        AddSunShadow(rig, {2, 6, 10, 14, behind + 0x100}, VkRenderMode_Opaque);  // under the ground, but over the clear plane
        AddSunShadow(rig, {12, 2, 18, 6, kNear, {0, 0, 0, 16}}, VkRenderMode_Translucent);
        AddSunShadow(rig, {20, 2, 24, 6, kNear, {0, 0, 0, 31}}, VkRenderMode_Translucent);  // these pixels are the opaque draw's
        AddSunShadow(rig, {26, 2, 30, 6, kNear, {0, 0, 0, 16}}, VkRenderMode_Opaque);
        CHECK(rig.Render());
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 32; x++)
            {
                const bool shadow = (y >= 2 && y < 6 && ((x >= 2 && x < 10) || (x >= 12 && x < 18))) || (y >= 12 && y < 14 && x >= 2 && x < 10);
                u8& tag = before[(32 * 16 + y * 32 + x) * 4 + 3];
                CHECK_EQ(otherCamera ? 255 : 0, (int)tag);
                CHECK_EQ(depth[y * 32 + x], rig.Depth(x, y));
                if (shadow && !otherCamera)
                {
                    // 127.5, which a GPU can round either way
                    tag = rig.Copied(1, x, y)[3];
                    CHECK(tag == 127 || tag == 128);
                }
            }
        CHECK(std::equal(before.begin(), before.end(), rig.Copied(0, 0, 0)));
    }
    CHECK(rig.Clean());
}

TEST(VulkanRecord, SetsOnlyWhatChanged)
{
    Rig rig;
    CHECK(rig.Start(8, 8, 1, false));
    for (int i = 0; i < 10; i++)
        rig.Add({0, 0, 8, 8}, OpaqueKey(), i < 5 ? 1 : 2);
    VulkanApi& vk = rig.Device->Vk;
    Hook<&VulkanApi::vkCmdBindPipeline> pipelines(vk);
    Hook<&VulkanApi::vkCmdSetScissor> scissors(vk);
    Hook<&VulkanApi::vkCmdSetStencilReference> references(vk);
    Hook<&VulkanApi::vkCmdPushConstants> pushes(vk);
    Hook<&VulkanApi::vkCmdDrawIndexed> draws(vk);
    CHECK(rig.Render());
    CHECK_EQ(1, pipelines.Calls);
    CHECK_EQ(1, scissors.Calls);
    CHECK_EQ(3, references.Calls);
    CHECK_EQ(1, pushes.Calls);
    CHECK_EQ(10, draws.Calls);
    CHECK(rig.Clean());
}

// the Adreno 640's driver crashes in a dispatch after a viewport or scissor without a graphics pipeline
TEST(VulkanRecord, NoViewportWithoutDraws)
{
    Rig rig;
    CHECK(rig.Start(8, 8, 1, false));
    VulkanApi& vk = rig.Device->Vk;
    Hook<&VulkanApi::vkCmdBindPipeline> pipelines(vk);
    Hook<&VulkanApi::vkCmdSetViewport> viewports(vk);
    Hook<&VulkanApi::vkCmdSetScissor> scissors(vk);
    CHECK(rig.Render());
    CHECK_EQ(0, pipelines.Calls);
    CHECK_EQ(0, viewports.Calls);
    CHECK_EQ(0, scissors.Calls);

    // edge marking alone draws too
    rig.Scene->HasPolygons = rig.Scene->EdgePass = true;
    CHECK(rig.Render());
    CHECK_EQ(1, pipelines.Calls);
    CHECK_EQ(1, viewports.Calls);
    CHECK_EQ(1, scissors.Calls);
    CHECK(rig.Clean());
}

TEST(VulkanRecord, TooManyDraws)
{
    Rig rig;
    CHECK(rig.Start(8, 8));
    rig.Add({0, 0, 8, 8, kMiddle, {0, 255, 0, 31}}, SceneKey(VkRenderMode_Opaque, VkStencil_Opaque, VkCompare_LessEqual, true), 1);
    std::fill_n(rig.Draws->Draws, VkDrawList::MaxDraws, VkDraw(rig.Draws->Draws[0]));
    rig.Draws->Draws[VkDrawList::MaxDraws - 1].StencilRef = 9;
    rig.Draws->NumDraws = VkDrawList::MaxDraws + 1000;
    Hook<&VulkanApi::vkCmdDrawIndexed> draws(rig.Device->Vk);
    CHECK(rig.Render());
    CHECK_EQ((int)VkDrawList::MaxDraws, draws.Calls);
    CHECK(rig.StencilIs(4, 4, 9));
    CHECK(rig.Clean());
}

// both frames share the attribute and depth images, which the passes' dependencies have to keep apart
TEST(VulkanRecord, TwoFramesInFlight)
{
    Rig rig;
    CHECK(rig.Start(512, 384, 2, false));
    for (int i = 0; i < 40; i++)
    {
        rig.ClearScene(512, 384, 2);
        rig.SetClear({0, 0, 0, 0}, 63, false, 0x7FFFFF);
        rig.Scene->EdgePass = i % 3 != 0;
        rig.Scene->Config.EdgeColors[1][0] = 1;
        // overdraw from far to near keeps the GPU busy enough for the next frame to overlap
        for (int layer = 0; layer < 50; layer++)
            rig.Add({i, i, 512 - i, 384 - i, kFar - (u32)layer * 0x1000, {0, (u8)(layer * 5), (u8)(i * 6), 31}, 8}, OpaqueKey(true), 8);
        CHECK(rig.RenderAhead());
    }
    CHECK(rig.Finish());
    for (int i = 38; i < 40; i++)
    {
        rig.Last = (u32)i % kVkFrames;
        CHECK(rig.ColorIs(256, 192, {i * 6, 245, 0, 255}));
        CHECK(rig.ColorIs(i - 1, 192, {0, 0, 0, 0}));
        // every third frame has no edge pass
        CHECK(rig.ColorIs(i, 192, i % 3 ? Pixel {0, 0, 255, 255} : Pixel {i * 6, 245, 0, 255}));
    }
    CHECK(rig.Clean());
}

// more often than there are descriptor sets, each time with both frames just submitted, and every other time after a Destroy
TEST(VulkanTargets, ResizesWithFramesInFlight)
{
    Rig rig;
    CHECK(rig.Start(256, 192));
    const VkDescriptorSet set = rig.Targets.FinalSet;
    for (int i = 0; i < 24; i++)
    {
        const int width = 256 + (i % 5) * 64, height = 192 + (i % 3) * 48;
        CHECK(rig.RenderAhead() && rig.RenderAhead());
        CHECK(rig.Frames.WaitAll());
        if (i & 1)
        {
            rig.Targets.Destroy();
            CHECK(!rig.Targets.Width && !rig.Targets.Attr.Image && !rig.Targets.SceneFramebuffers[0]);
        }
        CHECK(rig.MakeColors(width, height) && rig.ResizeTargets(false));
        CHECK(rig.Targets.FinalSet == set);
        CHECK(rig.Submit([&](const VkFrame& frame) {
            RecordVkTransparent(*rig.Device, rig.Pipelines, rig.Targets, frame);
            return true;
        }));
        CHECK(rig.Finish());
        CHECK(rig.ColorIs(width - 1, height - 1, {0, 0, 0, 0}, 0));
        rig.SetClear({0, 0, 0, 0}, 63, false, 0x7FFFFF);
        rig.Scene->EdgePass = true;
        rig.Scene->Config.EdgeColors[1][0] = 1;
        rig.Add({0, 0, width, height, kMiddle, {0, 255, 0, 31}, 8}, OpaqueKey(true), 8);
        CHECK(rig.Render());
        CHECK(rig.ColorIs(width - 1, height - 1, {0, 0, 255, 255}) && rig.ColorIs(width - 2, height - 2, {0, 255, 0, 255}));
    }
    CHECK(rig.Clean());
}

namespace
{

// Resize with one call of Member failing after a size that worked; whether it failed cleanly, and reached is whether there was such a call.
template <auto Member>
bool FailsResize(int call, bool& reached)
{
    Rig rig;
    if (!rig.Start(32, 32) || !rig.MakeColors(64, 64))
        return false;
    bool ok;
    {
        Hook<Member> hook(rig.Device->Vk, call);
        ok = rig.ResizeTargets();
        reached = hook.Calls > call;
    }
    const VulkanTargets& t = rig.Targets;
    if (!reached)
        return ok && rig.Clean();
    const bool failed = !ok && rig.Device->GetError() == VulkanError::OutOfMemory && !t.Width && !t.Height;
    rig.Targets.Destroy();
    return failed && !t.Attr.Image && !t.Depth.Image && !t.DepthOnlyView && !t.SceneFramebuffers[0] && !t.FinalFramebuffers[1]
        && !rig.Device->ValidationErrors;
}

// every call of Member in a Resize, of which there are count
template <auto Member>
bool FailsEachResize(int count)
{
    bool reached = true;
    for (int call = 0; reached; call++)
        if (!FailsResize<Member>(call, reached) || reached != (call < count))
            return false;
    return true;
}

}

TEST(VulkanTargets, FailsAtEachStep)
{
    CHECK(FailsEachResize<&VulkanApi::vkCreateImage>(2));
    CHECK(FailsEachResize<&VulkanApi::vkAllocateMemory>(2));
    CHECK(FailsEachResize<&VulkanApi::vkBindImageMemory>(2));
    CHECK(FailsEachResize<&VulkanApi::vkCreateImageView>(3));
    CHECK(FailsEachResize<&VulkanApi::vkCreateFramebuffer>(4));
}

TEST(VulkanTargets, FailsWithoutASet)
{
    Rig rig;
    CHECK(rig.Open() && rig.MakeColors(32, 32));
    Hook<&VulkanApi::vkAllocateDescriptorSets> hook(rig.Device->Vk, 0);
    CHECK(!rig.ResizeTargets());
    CHECK(rig.Device->HasFailed() && !rig.Targets.Attr.Image);
    CHECK_EQ(0, (int)rig.Device->ValidationErrors);
}

TEST(VulkanTargets, RefusesSizesTheGpuHasNot)
{
    for (const int size : {0, -1, 1 << 20})
    {
        Rig rig;
        CHECK(rig.Start(32, 32));
        rig.Scene->Width = size;
        CHECK(!rig.ResizeTargets());
        CHECK(rig.Device->GetError() == VulkanError::NotSupported);
        CHECK_EQ(0, (int)rig.Device->ValidationErrors);
    }
}

// the GPU may still use them, so they stay
TEST(VulkanTargets, LeavesEverythingAfterATimeout)
{
    Rig rig;
    CHECK(rig.Start(32, 32));
    CHECK(rig.Frames.WaitAll());
    Hook<&VulkanApi::vkDestroyFramebuffer> framebuffers(rig.Device->Vk);
    Hook<&VulkanApi::vkDestroyImageView> views(rig.Device->Vk);
    Hook<&VulkanApi::vkDestroyImage> images(rig.Device->Vk);
    rig.Device->Fail(VulkanError::Timeout, "the test");
    rig.Targets.Destroy();
    CHECK_EQ(0, framebuffers.Calls + views.Calls + images.Calls);
    CHECK(!rig.Targets.SceneFramebuffers[0] && !rig.Targets.Depth.Image);
}

// The frontend's depth: the DS's 24 bits as they went in, and the flags of the tags, which go with the depth
TEST(VulkanRecord, DepthResolve)
{
    constexpr u32 far = 0xFFFFFF, seeThrough = 0x300000;
    const struct { u32 Depth, Tags; int Flags; } columns[] =
    {
        {0, 0, 0}, {1, kVkVtxAttrUi, 64}, {0x123456, kVkVtxAttrLight, 32}, {0x7FFFFF, kVkVtxAttrSunShadow, 16}, {0x800000, kVkVtxAttrOtherCamera, 8},
        {0xABCDEF, kVkVtxAttrSunShadow | kVkVtxAttrUi | kVkVtxAttrOtherCamera | kVkVtxAttrLight, 16},
        {0xFFFDFF, kVkVtxAttrUi | kVkVtxAttrOtherCamera | kVkVtxAttrLight, 64}, {0xFFFFFE, kVkVtxAttrOtherCamera | kVkVtxAttrLight, 8},
    };
    constexpr int width = 40, height = 12;
    Rig rig;
    CHECK(rig.Start(width, height, 1, false));
    VulkanDevice& device = *rig.Device;
    VulkanImage outs[kVkFrames];
    VulkanBuffer copy;
    for (VulkanImage& out : outs)
        CHECK(device.CreateImage(out, width, height, kVkColorFormat, kColorUsage, VK_IMAGE_ASPECT_COLOR_BIT));
    CHECK(device.CreateBuffer(copy, width * height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Readback));
    int steps;
    CHECK(MakeDepthPipelines(rig.Pipelines, steps) == VkDepthStep::Ready);
    CHECK(rig.Targets.AddDepthOut(rig.Pipelines, {outs[0].View, outs[1].View}));

    const auto resolve = [&]() {
        const bool ok = rig.Submit([&](const VkFrame& frame) {
            const VkImage out = outs[frame.Index].Image;
            rig.Barrier(frame.Cmd, out, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            if (!RecordVkScene(device, rig.Pipelines, rig.Targets, frame, *rig.Scene, *rig.Draws))
                return false;
            rig.Barrier(frame.Cmd, out, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            const VkBufferImageCopy region {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {width, height, 1}};
            device.Vk.vkCmdCopyImageToBuffer(frame.Cmd, out, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, copy.Buffer, 1, &region);
            return true;
        });
        return ok && rig.Finish() && device.InvalidateBuffer(copy);
    };
    const auto is = [&](int x, int y, u32 depth, int flags) {
        const u8* got = (const u8*)copy.Mapped + (y * width + x) * 4;
        const u32 gotDepth = got[0] << 16 | got[1] << 8 | got[2];
        // D24 has no 0x800000 / 2^24 and gives the next, as in OpenGL
        if ((gotDepth == depth || (depth == 0x800000 && gotDepth == 0x800001)) && got[3] == flags)
            return true;
        std::printf("resolved at %d, %d: %06X flags %d, not %06X flags %d\n", x, y, gotDepth, got[3], depth, flags);
        return false;
    };

    for (int i = 0; i < 8; i++)
    {
        const bool edge = i & 1, fog = i & 2, wbuffer = i & 4;
        rig.ClearScene(width, height, 1);
        rig.Scene->DepthTags = true;
        rig.Scene->EdgePass = edge;
        rig.Scene->FogPass = fog;
        rig.Scene->Push.WBuffer = wbuffer;
        for (int c = 0; c < 8; c++)
        {
            rig.Add({c * 5, 0, c * 5 + 4, 8, columns[c].Depth}, VkTagKey(OpaqueKey(edge)), 1);
            for (u32 v = rig.Scene->NumVertices - 4; v < rig.Scene->NumVertices; v++)
                rig.Scene->Vertices[v].Attr |= columns[c].Tags;
        }
        // a light's translucent pixels over the last column's, once without writing the depth, which leaves the tag alone too
        for (const bool write : {false, true})
        {
            const int top = write ? 4 : 0;
            rig.Add({35, top, 39, top + 4, seeThrough, {255, 255, 255, 16}},
                    VkTagKey(SceneKey(VkRenderMode_Translucent, VkStencil_Trans, VkCompare_Less, write, VkBlend_Trans)), 2);
            for (u32 v = rig.Scene->NumVertices - 4; v < rig.Scene->NumVertices; v++)
                rig.Scene->Vertices[v].Attr |= kVkVtxAttrLight;
        }
        CHECK(resolve());
        const int w = wbuffer ? 4 : 0;
        for (int c = 0; c < 8; c++)
        {
            CHECK(is(c * 5 + 1, 2, columns[c].Depth, columns[c].Flags | w));
            CHECK(is(c * 5 + 1, 6, c == 7 ? seeThrough : columns[c].Depth, (c == 7 ? 32 : columns[c].Flags) | w));
            CHECK(is(c * 5 + 4, 2, far, w) && is(c * 5 + 1, 10, far, w));
        }
    }

    // without polygons it is the clear plane's
    rig.ClearScene(width, height, 1);
    rig.SetClear({0, 0, 0, 0}, 0, false, 0x1234FF);
    rig.Scene->DepthTags = true;
    rig.Scene->HasPolygons = false;
    CHECK(resolve() && is(0, 0, 0x1234FF, 0) && is(width - 1, height - 1, 0x1234FF, 0));
    CHECK(rig.Clean());

    rig.Targets.RemoveDepthOut();
    CHECK(!rig.Targets.DepthOutFramebuffers[0] && !rig.Targets.SunFramebuffer && rig.Targets.SceneFramebuffers[0]);
    // a failure here can be taken back, and the picture goes on
    {
        Hook<&VulkanApi::vkCreateFramebuffer> hook(device.Vk, 2);
        CHECK(!rig.Targets.AddDepthOut(rig.Pipelines, {outs[0].View, outs[1].View}));
    }
    CHECK(device.HasFailed() && device.Forgive() && !device.HasFailed());
    rig.Targets.RemoveDepthOut();
    CHECK(rig.Render());
    for (VulkanImage& out : outs)
        device.DestroyImage(out);
    device.DestroyBuffer(copy);
    CHECK(rig.Clean());
    // a timeout can't, as the GPU may still use anything
    device.Fail(VulkanError::Timeout, "the test");
    CHECK(!device.Forgive() && device.HasFailed());
}

// a pipeline that can't be made, for the first draw, a later one, edge marking and fog; the command buffer has to end all the same
TEST(VulkanRecord, FailsAtEachPipeline)
{
    for (int call = 0; call < 5; call++)
    {
        Rig rig;
        CHECK(rig.Start(32, 32));
        rig.Scene->EdgePass = rig.Scene->FogPass = true;
        rig.Add({0, 0, 32, 32}, OpaqueKey(), 1);
        rig.Add({0, 0, 32, 32}, SceneKey(VkRenderMode_Opaque, VkStencil_Opaque, VkCompare_LessEqual, true), 1);
        Hook<&VulkanApi::vkCreateGraphicsPipelines> hook(rig.Device->Vk, call);
        VkFrame* frame = rig.Frames.Begin();
        CHECK(frame);
        rig.Frames.Upload(*frame, *rig.Scene);
        rig.Barrier(frame->Cmd, rig.Colors[0].Image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        const bool ok = RecordVkScene(*rig.Device, rig.Pipelines, rig.Targets, *frame, *rig.Scene, *rig.Draws);
        CHECK_EQ(call == 4, ok);
        CHECK_EQ(call != 4, rig.Device->HasFailed());
        CHECK(rig.Device->Vk.vkEndCommandBuffer(frame->Cmd) == VK_SUCCESS);
        CHECK_EQ(0, (int)rig.Device->ValidationErrors);
    }
}

}
