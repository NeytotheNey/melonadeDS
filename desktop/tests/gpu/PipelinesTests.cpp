// The core's VulkanPipelines and VulkanFrames on a real GPU
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#ifndef _WIN32
#include <sys/resource.h>
#endif

#include "GpuTest.h"
#include "GPU3D_Vulkan_DrawList.h"
#include "GPU3D_Vulkan_Frames.h"
#include "GPU3D_Vulkan_Scene.h"

namespace Tests
{

namespace
{

using namespace melonDS;

constexpr u32 kSize = 64;

u32 LayerErrors(const VulkanDevice& device)
{
    return __atomic_load_n(&device.ValidationErrors, __ATOMIC_RELAXED);
}

struct Pass
{
    bool Keep = false;   // SceneKeepPass
    bool Final = false;  // edge marking and fog after it, which needs Keep
    bool CopyAttr = false;  // the attributes in place of the color, which needs Keep
    float Clear = 0;     // of all four color channels
};

// The images and framebuffers around the two classes, with frames of hand-made draws and a copy of each frame's color for the CPU
class Rig
{
public:
    explicit Rig(VulkanDevice& device) : Device(device) {}
    ~Rig()
    {
        (void)Frames.WaitAll();
        for (VkFramebuffer framebuffer : Framebuffers)
            if (Device.CanDestroy())
                Device.Vk.vkDestroyFramebuffer(Device.Device, framebuffer, nullptr);
        if (DepthOnly && Device.CanDestroy())
            Device.Vk.vkDestroyImageView(Device.Device, DepthOnly, nullptr);
        for (VulkanImage* image : {&Color[0], &Color[1], &Attr, &Depth, &Textures.Memory, &Textures.Palette, &Textures.HeapRecords, &Textures.HeapColors})
            Device.DestroyImage(*image);
        for (VulkanBuffer& buffer : Copies)
            Device.DestroyBuffer(buffer);
    }

    bool Create(const std::string& cachePath = "")
    {
        constexpr VkImageUsageFlags target = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        constexpr VkImageAspectFlags color = VK_IMAGE_ASPECT_COLOR_BIT, both = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
        bool ok = Pipelines.Create(Device, cachePath)
            && Device.CreateImage(Attr, kSize, kSize, kVkAttrFormat, target, color)
            && Device.CreateImage(Depth, kSize, kSize, Device.Caps.DepthFormat,
                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, both)
            && Device.CreateImage(Textures.Memory, 1024, 512, VK_FORMAT_R8_UINT, VK_IMAGE_USAGE_SAMPLED_BIT, color)
            && Device.CreateImage(Textures.Palette, 1024, 48, VK_FORMAT_A1R5G5B5_UNORM_PACK16, VK_IMAGE_USAGE_SAMPLED_BIT, color)
            && Device.CreateImage(Textures.HeapRecords, 1024, 16, VK_FORMAT_R8G8B8A8_UINT, VK_IMAGE_USAGE_SAMPLED_BIT, color)
            && Device.CreateImage(Textures.HeapColors, 1024, 16, VK_FORMAT_A1R5G5B5_UNORM_PACK16, VK_IMAGE_USAGE_SAMPLED_BIT, color)
            && Frames.Create(Device, Pipelines, Textures);
        for (u32 i = 0; i < kVkFrames && ok; i++)
        {
            ok = Device.CreateImage(Color[i], kSize, kSize, kVkColorFormat, target, color)
                && Device.CreateBuffer(Copies[i], kSize * kSize * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Readback)
                && MakeFramebuffer(Framebuffers[i], Pipelines.ScenePass, {Color[i].View, Attr.View, Depth.View})
                && MakeFramebuffer(Framebuffers[kVkFrames + i], Pipelines.FinalPass, {Color[i].View});
        }
        return ok && MakeFinalSet();
    }

    // A triangle over the whole target in a gray of 0 to 255 and an alpha of 0 to 31, at a 24-bit depth.
    VkDraw Triangle(VkPipelineKey key, u32 gray, u32 alpha, u32 depth, u32 polyID)
    {
        VkDraw draw = Quad(key, polyID);
        draw.FirstIndex = Scene->NumIndices;
        draw.IndexCount = 3;
        AddVertex(0, 0, gray, alpha, depth, polyID);
        AddVertex(4 * kSize, 0, gray, alpha, depth, polyID);
        AddVertex(0, 4 * kSize, gray, alpha, depth, polyID);
        return draw;
    }

    // An opaque white line along the middle of row y.
    VkDraw Line(VkPipelineKey key, u32 x0, u32 x1, u32 y)
    {
        VkDraw draw = Quad(key, 0);
        draw.FirstIndex = Scene->NumIndices;
        draw.IndexCount = 2;
        AddVertex(2 * x0 + 1, 2 * y + 1, 255, 31, 0, 0);
        AddVertex(2 * x1 + 1, 2 * y + 1, 255, 31, 0, 0);
        return draw;
    }

    // One of the programs that draw over the whole target.
    static VkDraw Quad(VkPipelineKey key, u32 polyID)
    {
        const auto stencil = (VkStencil)key.Stencil;
        return {key, 0, 0, 0, 0, kSize, VkStencilRef(stencil, polyID), kVkStencilStates[stencil].ReadMask, VkStencilWriteMask(stencil, polyID)};
    }

    void ClearScene()
    {
        Scene->NumVertices = Scene->NumIndices = Scene->NumEdges = 0;
        Scene->EdgeMark = true;
        Scene->Config = {};
        Scene->Config.ScreenSize[0] = Scene->Config.ScreenSize[1] = kSize;
        Scene->Config.PosScale = 0.5f;
    }

    // Submits a frame without waiting for it and returns it, null after a failure.
    const VkFrame* Render(const std::vector<VkDraw>& draws, const Pass& pass)
    {
        VkFrame* frame = Frames.Begin();
        if (!frame)
            return nullptr;
        Frames.Upload(*frame, *Scene);
        const VkCommandBuffer cmd = frame->Cmd;
        if (Fresh)
            for (const VulkanImage* image : {&Textures.Memory, &Textures.Palette, &Textures.HeapRecords, &Textures.HeapColors})
                Barrier(cmd, image->Image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
        Fresh = false;
        // as VulkanSharedImage::RecordAcquire
        Barrier(cmd, Color[frame->Index].Image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);

        BeginPass(cmd, pass.Keep ? Pipelines.SceneKeepPass : Pipelines.ScenePass, Framebuffers[frame->Index], pass.Clear);
        Bind(*frame);
        for (const VkDraw& draw : draws)
            Record(cmd, draw);
        Device.Vk.vkCmdEndRenderPass(cmd);
        if (pass.Final)
        {
            BeginPass(cmd, Pipelines.FinalPass, Framebuffers[kVkFrames + frame->Index], 0);
            for (const VkPipelineKey key : {VkEdgeKey(), VkFogKey(false), VkFogKey(true)})
                Record(cmd, Quad(key, 0));
            Device.Vk.vkCmdEndRenderPass(cmd);
        }
        if (pass.CopyAttr)
            Copy(cmd, Attr.Image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, Copies[frame->Index]);
        else
            Copy(cmd, Color[frame->Index].Image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, Copies[frame->Index]);
        return Frames.Submit(*frame, VK_NULL_HANDLE, VK_NULL_HANDLE) ? frame : nullptr;
    }

    // A pixel of a frame that is done, R in the low byte.
    u32 Pixel(u32 frame, u32 x, u32 y)
    {
        u32 value = 0;
        if (Device.InvalidateBuffer(Copies[frame]))
            memcpy(&value, (const u8*)Copies[frame].Mapped + (y * kSize + x) * 4, sizeof(value));
        return value;
    }

    // Renders, waits and returns the middle pixel's first channel, -1 after a failure.
    int Gray(const std::vector<VkDraw>& draws, float clear)
    {
        const VkFrame* frame = Render(draws, {false, false, false, clear});
        return frame && Frames.WaitAll() ? (int)(Pixel(frame->Index, kSize / 2, kSize / 2) & 0xFF) : -1;
    }

    VulkanDevice& Device;
    VulkanPipelines Pipelines;
    VulkanTextures Textures;
    VulkanFrames Frames;
    std::unique_ptr<VkScene> Scene = std::make_unique<VkScene>();

private:
    void AddVertex(u32 x, u32 y, u32 gray, u32 alpha, u32 depth, u32 polyID)
    {
        u32 z = 0, attr = 0;
        VkPackDepth(depth, true, z, attr);
        const u8 shade = (u8)gray;
        VkSceneVertex& vertex = Scene->Vertices[Scene->NumVertices];
        vertex = {{(u16)x, (u16)y, (u16)z, 0xFFFF}, {shade, shade, shade, (u8)alpha}, {0, 0}, attr | (polyID << 24), 0, 0};
        Scene->EdgeInfo[Scene->NumVertices] = 0;
        Scene->Indices[Scene->NumIndices++] = (u16)Scene->NumVertices++;
    }

    bool MakeFramebuffer(VkFramebuffer& framebuffer, VkRenderPass pass, const std::vector<VkImageView>& views)
    {
        const VkFramebufferCreateInfo info {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, pass, (u32)views.size(), views.data(),
            kSize, kSize, 1};
        return Device.Check(Device.Vk.vkCreateFramebuffer(Device.Device, &info, nullptr, &framebuffer), "vkCreateFramebuffer");
    }

    bool MakeFinalSet()
    {
        const VkImageViewCreateInfo info {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, Depth.Image, VK_IMAGE_VIEW_TYPE_2D,
            Depth.Format, {}, {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
        FinalSet = Pipelines.AllocateSet(VkSet_Final);
        if (!FinalSet || !Device.Check(Device.Vk.vkCreateImageView(Device.Device, &info, nullptr, &DepthOnly), "vkCreateImageView"))
            return false;
        const VkDescriptorImageInfo images[] = {{VK_NULL_HANDLE, DepthOnly, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
            {VK_NULL_HANDLE, Attr.View, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        const VkWriteDescriptorSet write {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, FinalSet, 0, 0, 1,
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[0], nullptr, nullptr};
        VkWriteDescriptorSet writes[] = {write, write};
        writes[1].dstBinding = 1;
        writes[1].pImageInfo = &images[1];
        Device.Vk.vkUpdateDescriptorSets(Device.Device, 2, writes, 0, nullptr);
        return true;
    }

    void Barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags srcStage, VkAccessFlags src,
                 VkPipelineStageFlags dstStage, VkAccessFlags dst)
    {
        const VkImageMemoryBarrier barrier {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, src, dst, from, to, VK_QUEUE_FAMILY_IGNORED,
            VK_QUEUE_FAMILY_IGNORED, image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        Device.Vk.vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    }

    // The first barrier only names the transfer stage, so what comes before it counts on the passes' own dependencies.
    void Copy(VkCommandBuffer cmd, VkImage image, VkImageLayout layout, const VulkanBuffer& to)
    {
        Barrier(cmd, image, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_TRANSFER_READ_BIT);
        const VkBufferImageCopy copy {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {kSize, kSize, 1}};
        Device.Vk.vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to.Buffer, 1, &copy);
        const VkMemoryBarrier host {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
        Device.Vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
    }

    void BeginPass(VkCommandBuffer cmd, VkRenderPass pass, VkFramebuffer framebuffer, float clear)
    {
        VkClearValue clears[3] {};
        clears[0].color = {{clear, clear, clear, clear}};
        clears[2].depthStencil = {1, kVkClearStencil};
        const VkRenderPassBeginInfo info {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, pass, framebuffer, {{}, {kSize, kSize}}, 3, clears};
        Device.Vk.vkCmdBeginRenderPass(cmd, &info, VK_SUBPASS_CONTENTS_INLINE);
    }

    void Bind(const VkFrame& frame)
    {
        const VulkanApi& vk = Device.Vk;
        const VkDescriptorSet sets[] = {frame.Set, FinalSet};
        const VkBuffer buffers[] = {frame.Vertices.Buffer, frame.EdgeInfo.Buffer};
        const VkDeviceSize offsets[] = {0, 0};
        const VkViewport viewport {0, 0, kSize, kSize, 0, 1};
        const float constants[4] {};
        const VkPush push {};
        // the final pass's set too, whose images the scene's shaders don't read
        vk.vkCmdBindDescriptorSets(frame.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipelines.Layout, 0, 2, sets, 0, nullptr);
        vk.vkCmdBindVertexBuffers(frame.Cmd, 0, 2, buffers, offsets);
        vk.vkCmdBindIndexBuffer(frame.Cmd, frame.Indices.Buffer, 0, VK_INDEX_TYPE_UINT16);
        vk.vkCmdSetViewport(frame.Cmd, 0, 1, &viewport);
        vk.vkCmdSetBlendConstants(frame.Cmd, constants);
        vk.vkCmdPushConstants(frame.Cmd, Pipelines.Layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
    }

    void Record(VkCommandBuffer cmd, const VkDraw& draw)
    {
        const VkPipeline pipeline = Pipelines.Get(draw.Key);
        if (!pipeline)
            return;
        const VulkanApi& vk = Device.Vk;
        const VkRect2D scissor {{0, draw.RowTop}, {kSize, (u32)(draw.RowBottom - draw.RowTop)}};
        vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vk.vkCmdSetScissor(cmd, 0, 1, &scissor);
        vk.vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, draw.StencilRef);
        vk.vkCmdSetStencilCompareMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, draw.StencilReadMask);
        vk.vkCmdSetStencilWriteMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, draw.StencilWriteMask);
        if (draw.IndexCount)
            vk.vkCmdDrawIndexed(cmd, draw.IndexCount, 1, draw.FirstIndex, 0, 0);
        else
            vk.vkCmdDraw(cmd, 3, 1, 0, 0);
    }

    VulkanImage Color[kVkFrames], Attr, Depth;
    VkImageView DepthOnly = VK_NULL_HANDLE;
    VkFramebuffer Framebuffers[2 * kVkFrames] {};
    VkDescriptorSet FinalSet = VK_NULL_HANDLE;
    VulkanBuffer Copies[kVkFrames];
    bool Fresh = true;
};

VkPipelineKey SceneKey(VkRenderMode mode, VkStencil stencil, VkCompare compare = VkCompare_Less, bool depthWrite = false,
                       VkBlend blend = VkBlend_Off, bool colorWrite = true, u32 attrMask = 0)
{
    VkPipelineKey key {};
    key.Program = VkProgram_Scene;
    key.Mode = mode;
    key.DepthCompare = compare;
    key.DepthWrite = depthWrite;
    key.Blend = blend;
    key.ColorWrite = colorWrite;
    key.AttrMask = attrMask;
    key.Stencil = stencil;
    return key;
}

VkPipelineKey OpaqueKey(VkStencil stencil = VkStencil_Opaque)
{
    return SceneKey(VkRenderMode_Opaque, stencil, VkCompare_Less, true, VkBlend_Off, true, VkAttrMask_PolyID | VkAttrMask_Edge | VkAttrMask_Fog);
}

VkPipelineKey MaskKey(VkStencil stencil, VkCompare compare)
{
    return SceneKey(VkRenderMode_ShadowMask, stencil, compare, false, VkBlend_Off, false);
}

VkPipelineKey CutKey()
{
    return SceneKey(VkRenderMode_Translucent, VkStencil_ShadowCut, VkCompare_Less, false, VkBlend_Off, false);
}

VkPipelineKey TransKey(VkStencil stencil)
{
    return SceneKey(VkRenderMode_Translucent, stencil, VkCompare_Less, false, VkBlend_Trans);
}

VkPipelineKey QuadKey(VkProgram program, VkStencil stencil, bool write, u32 attrMask)
{
    VkPipelineKey key = SceneKey(VkRenderMode_Opaque, stencil, VkCompare_Always, write, VkBlend_Off, write, attrMask);
    key.Program = program;
    return key;
}

// The scene pass's keys: every stencil preset with each blend, compare and write that a scene can ask of it, in every shader build
std::vector<VkPipelineKey> AllSceneKeys()
{
    std::vector<VkPipelineKey> keys {QuadKey(VkProgram_ClearBitmap, VkStencil_ClearBitmap, true, VkAttrMask_PolyID | VkAttrMask_Edge | VkAttrMask_Fog),
        QuadKey(VkProgram_StencilClear, VkStencil_MaskClear, false, 0)};
    for (u32 bits = 0; bits < 64; bits++)
    {
        const VkCompare compare = bits & 1 ? VkCompare_LessEqual : VkCompare_Less;
        const bool write = bits & 2;
        const u32 fog = bits & 4 ? (u32)VkAttrMask_Fog : 0;
        const auto add = [&](VkPipelineKey key) {
            key.WBuffer = bits >> 3 & 1;
            key.Lines = bits >> 4 & 1;
            key.EdgeMark = key.Mode == VkRenderMode_Opaque && (bits >> 5 & 1);
            for (const VkPipelineKey& known : keys)
                if (known == key)
                    return;
            keys.push_back(key);
        };
        for (const VkStencil stencil : {VkStencil_Off, VkStencil_Opaque, VkStencil_Skirt})
            add(SceneKey(VkRenderMode_Opaque, stencil, compare, write, VkBlend_Off, true, VkAttrMask_PolyID | VkAttrMask_Edge | fog));
        for (const VkStencil stencil : {VkStencil_Clear0Shadow, VkStencil_Clear0Trans, VkStencil_ShadowDraw, VkStencil_Trans})
            for (const VkBlend blend : {VkBlend_Off, VkBlend_Trans, VkBlend_TransOff})
                add(SceneKey(VkRenderMode_Translucent, stencil, compare, write, blend, true, fog));
        for (const VkCompare any : {VkCompare_Less, VkCompare_Equal, VkCompare_LessEqual, VkCompare_Greater, VkCompare_NotEqual, VkCompare_Always})
            for (const VkStencil stencil : {VkStencil_Clear0Mask, VkStencil_Mask, VkStencil_MaskEqual})
                add(MaskKey(stencil, any));
        add(CutKey());
    }
    return keys;
}

// Makes calls of the driver's fail from the test, for one function at a time: times calls after skip others return result.
template <class Function>
struct Fault;

template <class... Args>
struct Fault<VkResult (VKAPI_PTR*)(Args...)>
{
    using Function = VkResult (VKAPI_PTR*)(Args...);
    static inline Function Real = nullptr;
    static inline int Skip = 0, Times = 0;
    static inline VkResult Result = VK_SUCCESS;

    static VKAPI_ATTR VkResult VKAPI_CALL Call(Args... args)
    {
        const int call = Skip--;
        return call <= 0 && call > -Times ? Result : Real(args...);
    }

    static void Set(Function& function, int skip, VkResult result, int times)
    {
        Real = function;
        Skip = skip;
        Times = times;
        Result = result;
        function = Call;
    }
};

template <class Function>
void Break(Function& function, int skip, VkResult result, int times = 1)
{
    Fault<Function>::Set(function, skip, result, times);
}

std::vector<char> ReadAll(const std::string& path)
{
    std::vector<char> bytes;
    if (FILE* file = std::fopen(path.c_str(), "rb"))
    {
        for (int c = std::fgetc(file); c != EOF; c = std::fgetc(file))
            bytes.push_back((char)c);
        std::fclose(file);
    }
    return bytes;
}

bool WriteAll(const std::string& path, const std::vector<char>& bytes)
{
    FILE* file = std::fopen(path.c_str(), "wb");
    if (!file)
        return false;
    const bool written = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    return std::fclose(file) == 0 && written;
}

double Seconds(std::chrono::steady_clock::time_point since)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count();
}

// A start with the cache at path that makes all likely pipelines: the seconds it took, less than 0 after a failure
double StartWithCache(const std::string& path)
{
    const auto device = MakeTestDevice();
    if (!device)
        return -1;
    VulkanPipelines pipelines;
    const auto start = std::chrono::steady_clock::now();
    if (!pipelines.Create(*device, path))
        return -1;
    int current = 0, count = 0;
    while (pipelines.NeedsCompile())
        pipelines.CompileStep(current, count);
    // more than the draw list may have, so that there is something to keep
    for (const VkPipelineKey key : AllSceneKeys())
        if (!pipelines.Get(key))
            return -1;
    const double seconds = Seconds(start);
    pipelines.Destroy();
    return current == count && count >= 3 && !device->HasFailed() && !LayerErrors(*device) ? seconds : -1;
}

}

TEST(Pipelines, DrawsEveryKey)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    Rig rig(*device);
    CHECK(rig.Create());
    rig.ClearScene();
    std::vector<VkDraw> draws;
    std::vector<VkPipelineKey> keys = AllSceneKeys(), listed(ListVkPipelineKeys(nullptr, 0));
    ListVkPipelineKeys(listed.data(), (u32)listed.size());
    keys.insert(keys.end(), listed.begin(), listed.end());
    // and as draws of upscaled textures
    for (size_t i = 0, count = keys.size(); i < count; i++)
        if (keys[i].Program == VkProgram_Scene && keys[i].Mode != VkRenderMode_ShadowMask && !keys[i].TexPlane)
        {
            keys.push_back(keys[i]);
            keys.back().TexUpscaled = 1;
        }
    for (const VkPipelineKey key : keys)
    {
        if (key.Program != VkProgram_Scene)
            draws.push_back(Rig::Quad(key, 1));
        else if (key.Lines)
            draws.push_back(rig.Line(key, 5, 50, 10));
        else
            draws.push_back(rig.Triangle(key, 128, key.Mode == VkRenderMode_Opaque ? 31 : 16, 0x400000, 1));
    }
    CHECK(draws.size() > 200);
    CHECK(rig.Render(draws, {}));
    CHECK(rig.Render(draws, {true, true}));
    CHECK(rig.Frames.WaitAll());
    CHECK(!device->HasFailed());
    CHECK_EQ(0, (int)LayerErrors(*device));
}

TEST(Pipelines, MakesTheLikelyKeysAhead)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    VulkanPipelines pipelines;
    CHECK(!pipelines.NeedsCompile());
    CHECK(pipelines.Create(*device, ""));
    int current = 0, count = 0, steps = 0;
    const auto start = std::chrono::steady_clock::now();
    while (pipelines.NeedsCompile())
    {
        pipelines.CompileStep(current, count);
        CHECK_EQ(++steps, current);
        CHECK(steps <= count);
    }
    CHECK_EQ(count, steps);
    // a first start's time, but the driver may have a cache of its own
    std::printf("pipelines: %d made ahead in %.1f ms\n", count, Seconds(start) * 1000);
    pipelines.CompileStep(current, count);
    CHECK_EQ(count, current);

    // what only frames with depth need comes later
    CHECK(!pipelines.DepthResolvePass && !pipelines.SunPass);
    CHECK(MakeDepthPipelines(pipelines) == VkDepthStep::Ready && !pipelines.NeedsCompile());
    std::printf("pipelines: with those for depth %.1f ms\n", Seconds(start) * 1000);

    // the final pass's three and the first of the draw list's are there, and the ones for depth, so none of this makes one
    std::vector<VkPipelineKey> keys(count - 3);
    CHECK(keys.size() > 100 && ListVkPipelineKeys(keys.data(), (u32)keys.size()) >= keys.size());
    keys.insert(keys.end(), {VkEdgeKey(), VkFogKey(false), VkFogKey(true), VkDepthResolveKey(), VkSunKey(VkRenderMode_Opaque),
        VkSunKey(VkRenderMode_Translucent)});
    device->Vk.vkCreateGraphicsPipelines = nullptr;
    device->Vk.vkCreateRenderPass = nullptr;
    CHECK(pipelines.CreateDepth() == VkDepthStep::Ready);
    for (const VkPipelineKey key : keys)
        CHECK(pipelines.Get(key) && pipelines.Get(VkTagKey(key)));
    CHECK_EQ(0, (int)LayerErrors(*device));
}

TEST(Pipelines, StencilPresets)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    Rig rig(*device);
    CHECK(rig.Create());
    rig.ClearScene();
    constexpr u32 front = 0x200000, middle = 0x400000, back = 0x800000;
    // black at alpha 16 of 31 leaves 48% of what is behind it
    constexpr int once = 123, twice = 60;
    const VkDraw opaque = rig.Triangle(OpaqueKey(), 255, 31, middle, 5);
    const VkDraw trans7 = rig.Triangle(TransKey(VkStencil_Trans), 0, 16, front, 7), trans8 = rig.Triangle(TransKey(VkStencil_Trans), 0, 16, front, 8);
    CHECK_NEAR(once, rig.Gray({opaque, trans7}, 0), 1);
    CHECK_NEAR(once, rig.Gray({opaque, trans7, trans7}, 0), 1);
    CHECK_NEAR(twice, rig.Gray({opaque, trans7, trans8}, 0), 1);

    // a shadow only where its mask failed the depth test, and not on its own polygon ID
    const VkDraw mask = rig.Triangle(MaskKey(VkStencil_Mask, VkCompare_Less), 0, 16, back, 0);
    const VkDraw equalMask = rig.Triangle(MaskKey(VkStencil_MaskEqual, VkCompare_Greater), 0, 16, back, 0);
    const VkDraw clear = Rig::Quad(QuadKey(VkProgram_StencilClear, VkStencil_MaskClear, false, 0), 0);
    const auto shadow = [&](std::vector<VkDraw> draws, u32 polyID) {
        draws.insert(draws.begin(), opaque);
        draws.push_back(rig.Triangle(CutKey(), 0, 16, front, polyID));
        draws.push_back(rig.Triangle(TransKey(VkStencil_ShadowDraw), 0, 16, front, polyID));
        return rig.Gray(draws, 0);
    };
    CHECK_NEAR(255, shadow({}, 9), 0);
    CHECK_NEAR(once, shadow({mask}, 9), 1);
    CHECK_NEAR(once, shadow({equalMask}, 9), 1);
    CHECK_NEAR(255, shadow({mask}, 5), 0);
    CHECK_NEAR(255, shadow({mask, clear}, 9), 0);

    // over a clear plane of alpha 0, here in white to see it
    const VkDraw trans0 = rig.Triangle(TransKey(VkStencil_Clear0Trans), 0, 16, front, 7);
    const VkDraw mask0 = rig.Triangle(MaskKey(VkStencil_Clear0Mask, VkCompare_Greater), 0, 16, back, 0);
    const VkDraw shadow0 = rig.Triangle(TransKey(VkStencil_Clear0Shadow), 0, 16, front, 9);
    CHECK_NEAR(once, rig.Gray({trans0, trans0}, 1), 1);
    CHECK_NEAR(255, rig.Gray({shadow0}, 1), 0);
    CHECK_NEAR(once, rig.Gray({mask0, shadow0}, 1), 1);

    // a skirt never covers a polygon
    const VkDraw skirt = rig.Triangle(OpaqueKey(VkStencil_Skirt), 100, 31, front, 6);
    CHECK_NEAR(100, rig.Gray({skirt}, 0), 0);
    CHECK_NEAR(255, rig.Gray({opaque, skirt}, 0), 0);
    CHECK_EQ(0, (int)LayerErrors(*device));
}

TEST(Pipelines, DepthAndWriteMasks)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    Rig rig(*device);
    CHECK(rig.Create());
    rig.ClearScene();
    const VkDraw front = rig.Triangle(OpaqueKey(), 200, 31, 0x200000, 63), back = rig.Triangle(OpaqueKey(), 100, 31, 0x400000, 1);
    CHECK_NEAR(200, rig.Gray({front, back}, 0), 0);
    CHECK_NEAR(200, rig.Gray({back, front}, 0), 0);
    VkPipelineKey key = OpaqueKey();
    key.DepthWrite = 0;
    CHECK_NEAR(100, rig.Gray({rig.Triangle(key, 200, 31, 0x200000, 1), back}, 0), 0);
    key = OpaqueKey();
    key.DepthCompare = VkCompare_LessEqual;
    CHECK_NEAR(50, rig.Gray({front, rig.Triangle(key, 50, 31, 0x200000, 1)}, 0), 0);
    CHECK_NEAR(200, rig.Gray({front, rig.Triangle(OpaqueKey(), 50, 31, 0x200000, 1)}, 0), 0);
    // no test at all, as the final pass's keys have it
    key.DepthCompare = VkCompare_Always;
    key.DepthWrite = 0;
    CHECK_NEAR(100, rig.Gray({front, rig.Triangle(key, 100, 31, 0x400000, 1)}, 0), 0);
    key = OpaqueKey();
    key.ColorWrite = 0;
    CHECK_NEAR(0, rig.Gray({rig.Triangle(key, 200, 31, 0x200000, 1)}, 0), 0);

    // polygon ID 63 in R, and the edge flag of a polygon without an outline in G, which the second draw may not touch
    key = OpaqueKey();
    key.EdgeMark = 1;
    key.AttrMask = VkAttrMask_Edge;
    const VkFrame* frame = rig.Render({front, rig.Triangle(key, 0, 31, 0, 1)}, {true, false, true});
    CHECK(frame && rig.Frames.WaitAll());
    CHECK_EQ(0x00AAFF, (int)(rig.Pixel(frame->Index, 9, 9) & 0xFFFFFF));
    CHECK_EQ(0, (int)LayerErrors(*device));
}

TEST(Pipelines, Lines)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    Rig rig(*device);
    CHECK(rig.Create());
    for (const bool w : {false, true})
    {
        rig.ClearScene();
        VkPipelineKey key = OpaqueKey();
        key.Lines = 1;
        key.WBuffer = w;
        const VkFrame* frame = rig.Render({rig.Line(key, 5, 50, 10)}, {});
        CHECK(frame && rig.Frames.WaitAll());
        for (u32 x = 6; x < 50; x++)
        {
            CHECK_EQ(-1, (int)rig.Pixel(frame->Index, x, 10));
            CHECK_EQ(0, (int)rig.Pixel(frame->Index, x, 9));
            CHECK_EQ(0, (int)rig.Pixel(frame->Index, x, 11));
        }
    }
    CHECK_EQ(0, (int)LayerErrors(*device));
}

TEST(Pipelines, KeepsItsCache)
{
    const std::string path = TempFile("pipelines.cache").string();
    std::remove(path.c_str());
    const double cold = StartWithCache(path);
    CHECK(cold >= 0);
    const std::vector<char> saved = ReadAll(path);
    CHECK(saved.size() > 56);
    // the driver's data starts after a header of 56 bytes, the GPU's IDs are at 12 and the checksum at 48
    const double warm = StartWithCache(path);
    CHECK(warm >= 0);
    std::printf("pipelines: %.1f ms, with the cache %.1f ms, %zu bytes\n", cold * 1000, warm * 1000, saved.size());
    CHECK(saved == ReadAll(path));

    std::vector<std::vector<char>> bad(7, saved);
    bad[0].resize(20);
    bad[1].resize(saved.size() / 2);
    bad[2][saved.size() / 2] ^= 1;
    bad[3][4] ^= 1;
    bad[4][12] ^= 1;
    bad[5][24] ^= 1;
    bad[6].clear();
    for (const std::vector<char>& bytes : bad)
    {
        CHECK(WriteAll(path, bytes));
        CHECK(StartWithCache(path) >= 0);
        CHECK(ReadAll(path) != bytes);
        CHECK(ReadAll(path).size() > 56);
    }
    std::remove(path.c_str());
    // no folder to write to
    CHECK(StartWithCache("no-such-folder/vktest-pipelines.cache") >= 0);
}

TEST(Pipelines, FailsCleanly)
{
    // every call of Create and Get that can fail, by its number; the layer logs what isn't destroyed
    const auto failsAt = [](int call) {
        const auto device = MakeTestDevice();
        if (!device)
            return false;
        VulkanApi& vk = device->Vk;
        constexpr VkResult oom = VK_ERROR_OUT_OF_DEVICE_MEMORY;
        switch (call)
        {
        case 0: Break(vk.vkCreateSampler, 0, oom); break;
        case 1: Break(vk.vkCreateDescriptorSetLayout, 0, oom); break;
        case 2: Break(vk.vkCreateDescriptorSetLayout, 1, oom); break;
        case 3: Break(vk.vkCreatePipelineLayout, 0, oom); break;
        case 4: Break(vk.vkCreateDescriptorPool, 0, oom); break;
        case 5: Break(vk.vkCreateRenderPass, 0, oom); break;
        case 6: Break(vk.vkCreateRenderPass, 1, oom); break;
        case 7: Break(vk.vkCreateRenderPass, 2, oom); break;
        case 8: Break(vk.vkCreatePipelineCache, 0, oom); break;
        case 9: Break(vk.vkCreateShaderModule, 0, oom); break;
        case 10: Break(vk.vkCreateShaderModule, 1, oom); break;
        default: Break(vk.vkCreateGraphicsPipelines, 0, oom); break;
        }
        VulkanPipelines pipelines;
        if (pipelines.Create(*device, "") != (call > 8))
            return false;
        const bool none = !pipelines.Get(OpaqueKey());
        // the frontend loops on it
        return none && device->HasFailed() && !pipelines.NeedsCompile() && !pipelines.Get(OpaqueKey()) && !LayerErrors(*device);
    };
    for (int call = 0; call < 12; call++)
        CHECK(failsAt(call));

    const auto device = MakeTestDevice();
    CHECK(device);
    VulkanPipelines pipelines;
    CHECK(pipelines.Create(*device, ""));
    for (int i = 0; i < 8; i++)
        CHECK(pipelines.AllocateSet(i & 1 ? VkSet_Final : VkSet_Scene));
    VkPipelineKey unknown {};
    unknown.Program = 7;
    CHECK(!pipelines.Get(unknown));
    CHECK(device->GetError() == VulkanError::Pipeline);
    CHECK_EQ(0, (int)LayerErrors(*device));
}

// Each pass and each kind of pipeline of frames with depth: a failure can be taken back, and frames without depth go on.
TEST(Pipelines, FailsForDepthAlone)
{
    // two passes; then the resolve's pipeline, the sun shadows' two, the first tagged one and a later one
    for (const int call : {0, 1, 2, 3, 4, 5, 40})
    {
        const auto device = MakeTestDevice();
        CHECK(device);
        VulkanPipelines pipelines;
        CHECK(pipelines.Create(*device, "") && pipelines.Get(OpaqueKey()));
        if (call < 2)
            Break(device->Vk.vkCreateRenderPass, call, VK_ERROR_OUT_OF_DEVICE_MEMORY);
        else
            Break(device->Vk.vkCreateGraphicsPipelines, call - 2, VK_ERROR_OUT_OF_DEVICE_MEMORY);
        CHECK(MakeDepthPipelines(pipelines) == VkDepthStep::Failed);
        CHECK(device->HasFailed() && device->Forgive());
        CHECK(pipelines.Get(OpaqueKey()) && pipelines.Get(TransKey(VkStencil_Trans)) && pipelines.Get(VkEdgeKey()));
        CHECK(!device->HasFailed());
        CHECK_EQ(0, (int)LayerErrors(*device));
    }
}

// Destroy stops the thread after the pipeline it is at, wherever that is, and nothing is left over.
TEST(Pipelines, DestroyStopsTheDepthThread)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    const VulkanApi real = device->Vk;
    int all = 0;
    // the first time is one that gets to its end
    for (const int at : {0, 1, 2, 40})
    {
        device->Vk = real;
        VulkanPipelines pipelines;
        CHECK(pipelines.Create(*device, "") && pipelines.Get(OpaqueKey()));
        WatchedPipelines::Use(*device, at ? at - 1 : WatchedPipelines::All, 0, at ? 3 : 0);
        CHECK(pipelines.CreateDepth() == VkDepthStep::More);
        if (at == 0)
        {
            // done, but its pipelines were never asked for
            pipelines.JoinDepth();
            all = WatchedPipelines::Made;
            CHECK(all > 70);
        }
        else
        {
            WatchedPipelines::WaitUntilBegun(at);
            WatchedPipelines::Allow(WatchedPipelines::All);
        }
        pipelines.Destroy();
        CHECK(at == 0 || (WatchedPipelines::Made >= at && WatchedPipelines::Made < all));
        // and the one from before the count
        CHECK_EQ(WatchedPipelines::Made + 1, WatchedPipelines::Destroyed);
    }
    device->Vk = real;
    CHECK(!device->HasFailed());
    CHECK_EQ(0, (int)LayerErrors(*device));
}

// Frames make late pipelines and save the cache while the thread works; the layer checks what Vulkan lets two threads do.
TEST(Pipelines, FramesMakePipelinesBesideTheDepthThread)
{
    const std::string path = TempFile("depth-thread.cache").string();
    std::vector<VkPipelineKey> keys(ListVkPipelineKeys(nullptr, 0));
    ListVkPipelineKeys(keys.data(), (u32)keys.size());
    // held at its third, so that frames make all of its others first; then both at once
    for (const bool held : {true, false})
    {
        std::remove(path.c_str());
        const auto device = MakeTestDevice();
        CHECK(device);
        VulkanPipelines pipelines;
        CHECK(pipelines.Create(*device, path));
        WatchedPipelines::Use(*device, held ? 2 : WatchedPipelines::All);
        CHECK(pipelines.CreateDepth() == VkDepthStep::More);
        WatchedPipelines::WaitUntilBegun(held ? 3 : 1);
        int unique = 0;
        for (size_t i = 0; i < keys.size(); i++)
        {
            CHECK(pipelines.Get(VkTagKey(keys[i])));
            if (i % 64 == 0)
                pipelines.Save();
        }
        for (const VkPipelineKey key : {VkDepthResolveKey(), VkSunKey(VkRenderMode_Opaque), VkSunKey(VkRenderMode_Translucent)})
            CHECK(pipelines.Get(key));
        unique = WatchedPipelines::Made - (held ? 2 : 0);
        WatchedPipelines::Allow(WatchedPipelines::All);
        CHECK(MakeDepthPipelines(pipelines) == VkDepthStep::Ready);
        if (held)
        {
            // every one of the thread's was a double
            CHECK_EQ(unique + WatchedPipelines::Begun, WatchedPipelines::Made);
            CHECK_EQ(WatchedPipelines::Begun, WatchedPipelines::Destroyed);
        }
        pipelines.Destroy();
        CHECK_EQ(WatchedPipelines::Made, WatchedPipelines::Destroyed);
        CHECK(!device->HasFailed());
        CHECK_EQ(0, (int)LayerErrors(*device));
    }
    std::remove(path.c_str());
}

#ifndef _WIN32
TEST(Pipelines, NoThreadFailsForDepthAlone)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    VulkanPipelines pipelines;
    CHECK(pipelines.Create(*device, ""));
    rlimit limit {};
    CHECK_EQ(0, getrlimit(RLIMIT_NPROC, &limit));
    const rlimit none {0, limit.rlim_max};
    CHECK_EQ(0, setrlimit(RLIMIT_NPROC, &none));
    const VkDepthStep step = pipelines.CreateDepth();
    CHECK_EQ(0, setrlimit(RLIMIT_NPROC, &limit));
    CHECK(step == VkDepthStep::Failed);
    CHECK(device->HasFailed() && device->Forgive() && pipelines.Get(OpaqueKey()));
    CHECK_EQ(0, (int)LayerErrors(*device));
}
#endif

TEST(Frames, TwoInFlight)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    Rig rig(*device);
    CHECK(rig.Create());
    constexpr int frames = 600;
    int expected[kVkFrames] {-1, -1};
    for (int i = 0; i < frames + (int)kVkFrames; i++)
    {
        // what the frame before the last with these objects drew, whose fence Begin waits for
        const u32 index = (u32)i % kVkFrames;
        if (expected[index] >= 0)
        {
            CHECK(rig.Frames.Frames[index].Pending);
            CHECK(device->WaitFence(rig.Frames.Frames[index].Done, "the test's frame"));
            CHECK_NEAR(expected[index], (int)(rig.Pixel(index, 40, 40) & 0xFF), 0);
        }
        expected[index] = -1;
        if (i >= frames)
            continue;

        // each of the ways a frame can end follows each other
        const bool keep = i % 5 >= 2, final = i % 5 >= 3;
        const int gray = i % 200;
        rig.ClearScene();
        std::vector<VkDraw> draws {rig.Triangle(OpaqueKey(), (u32)gray, 31, 0x400000, 3)};
        // work for the GPU, behind the first
        for (int n = 0; n < 50; n++)
            draws.push_back(rig.Triangle(OpaqueKey(), 255, 31, 0x500000, 4));
        const VkFrame* frame = rig.Render(draws, {keep, final});
        CHECK(frame);
        CHECK_EQ((int)index, (int)frame->Index);
        expected[index] = gray;
    }
    CHECK(rig.Frames.WaitAll());
    CHECK(!rig.Frames.Frames[0].Pending && !rig.Frames.Frames[1].Pending);
    CHECK_EQ(0, (int)LayerErrors(*device));
}

TEST(Frames, SignalsAndWaits)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    Rig rig(*device);
    CHECK(rig.Create());
    const VkSemaphoreCreateInfo info {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore semaphore = VK_NULL_HANDLE;
    CHECK(device->Check(device->Vk.vkCreateSemaphore(device->Device, &info, nullptr, &semaphore), "vkCreateSemaphore"));
    bool ok = true;
    for (int i = 0; i < 20 && ok; i++)
    {
        VkFrame* frame = rig.Frames.Begin();
        ok = frame && rig.Frames.Submit(*frame, i & 1 ? semaphore : VK_NULL_HANDLE, i & 1 ? VK_NULL_HANDLE : semaphore);
    }
    ok = rig.Frames.WaitAll() && ok;
    device->Vk.vkDestroySemaphore(device->Device, semaphore, nullptr);
    CHECK(ok);
    // a frame that isn't submitted is begun again
    const VkFrame* begun = rig.Frames.Begin();
    CHECK(begun && begun == rig.Frames.Begin());
    // and never waited for, which would time out
    CHECK(rig.Frames.WaitAll());
    CHECK_EQ(0, (int)LayerErrors(*device));
}

TEST(Frames, FailsCleanly)
{
    // every call of Create, for the first and the second frame
    const auto createFailsAt = [](int call, int skip) {
        const auto device = MakeTestDevice();
        if (!device)
            return false;
        VulkanApi& vk = device->Vk;
        VulkanTextures textures;
        constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT;
        VulkanPipelines pipelines;
        if (!pipelines.Create(*device, "")
            || !device->CreateImage(textures.Memory, 1024, 512, VK_FORMAT_R8_UINT, usage, VK_IMAGE_ASPECT_COLOR_BIT)
            || !device->CreateImage(textures.Palette, 1024, 48, VK_FORMAT_A1R5G5B5_UNORM_PACK16, usage, VK_IMAGE_ASPECT_COLOR_BIT)
            || !device->CreateImage(textures.HeapRecords, 1024, 16, VK_FORMAT_R8G8B8A8_UINT, usage, VK_IMAGE_ASPECT_COLOR_BIT)
            || !device->CreateImage(textures.HeapColors, 1024, 16, VK_FORMAT_A1R5G5B5_UNORM_PACK16, usage, VK_IMAGE_ASPECT_COLOR_BIT))
            return false;
        constexpr VkResult oom = VK_ERROR_OUT_OF_DEVICE_MEMORY;
        switch (call)
        {
        case 0: Break(vk.vkCreateCommandPool, skip, oom); break;
        case 1: Break(vk.vkAllocateCommandBuffers, skip, oom); break;
        case 2: Break(vk.vkCreateFence, skip, oom); break;
        case 3: Break(vk.vkAllocateDescriptorSets, skip, oom); break;
        case 4: Break(vk.vkCreateBuffer, skip * 5 + 2, oom); break;
        default: Break(vk.vkAllocateMemory, skip * 5 + 4, oom); break;
        }
        VulkanFrames frames;
        const bool failed = !frames.Create(*device, pipelines, textures) && !frames.Begin() && frames.WaitAll();
        for (VulkanImage* image : {&textures.Memory, &textures.Palette, &textures.HeapRecords, &textures.HeapColors})
            device->DestroyImage(*image);
        return failed && device->GetError() == VulkanError::OutOfMemory && !LayerErrors(*device);
    };
    for (int call = 0; call < 6; call++)
        for (int skip = 0; skip < 2; skip++)
            CHECK(createFailsAt(call, skip));

    // and of a frame, after two good ones
    const auto frameFailsAt = [](int call, VkResult result, VulkanError error) {
        const auto device = MakeTestDevice();
        if (!device)
            return false;
        Rig rig(*device);
        if (!rig.Create())
            return false;
        rig.ClearScene();
        const std::vector<VkDraw> draws {rig.Triangle(OpaqueKey(), 200, 31, 0, 0)};
        if (!rig.Render(draws, {}) || !rig.Render(draws, {}))
            return false;
        VulkanApi& vk = device->Vk;
        switch (call)
        {
        case 0: Break(vk.vkWaitForFences, 0, result, result == VK_TIMEOUT ? VulkanDevice::kWaitTries : 1); break;
        case 1: Break(vk.vkResetFences, 0, result); break;
        case 2: Break(vk.vkResetCommandPool, 0, result); break;
        case 3: Break(vk.vkBeginCommandBuffer, 0, result); break;
        case 4: Break(vk.vkEndCommandBuffer, 0, result); break;
        default: Break(vk.vkQueueSubmit, 0, result); break;
        }
        const bool failed = !rig.Render(draws, {}) && device->GetError() == error && !rig.Render(draws, {});
        // after a timeout nothing may go, else all of it
        const bool timedOut = result == VK_TIMEOUT;
        return failed && device->CanDestroy() == !timedOut && rig.Frames.WaitAll() == !timedOut && !LayerErrors(*device);
    };
    for (int call = 1; call < 6; call++)
        CHECK(frameFailsAt(call, VK_ERROR_OUT_OF_HOST_MEMORY, VulkanError::OutOfMemory));
    CHECK(frameFailsAt(5, VK_ERROR_DEVICE_LOST, VulkanError::DeviceLost));
    CHECK(frameFailsAt(0, VK_ERROR_DEVICE_LOST, VulkanError::DeviceLost));
    CHECK(frameFailsAt(0, VK_TIMEOUT, VulkanError::Timeout));
}

// one timeout, as after the PC slept, isn't a failure
TEST(Frames, WaitsAgainAfterATimeout)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    Rig rig(*device);
    CHECK(rig.Create());
    rig.ClearScene();
    const std::vector<VkDraw> draws {rig.Triangle(OpaqueKey(), 200, 31, 0, 0)};
    CHECK(rig.Render(draws, {}) && rig.Render(draws, {}));
    Break(device->Vk.vkWaitForFences, 0, VK_TIMEOUT, VulkanDevice::kWaitTries - 1);
    CHECK(rig.Render(draws, {}) && rig.Frames.WaitAll());
    CHECK(!device->HasFailed() && device->CanDestroy());
    CHECK_EQ(0, (int)LayerErrors(*device));
}

TEST(Frames, TimesOutWithWorkOnTheGpu)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    Rig rig(*device);
    CHECK(rig.Create());
    rig.ClearScene();
    VkPipelineKey key = OpaqueKey();
    key.DepthCompare = VkCompare_Always;
    const std::vector<VkDraw> draws(20000, rig.Triangle(key, 200, 31, 0, 0));
    // the second quickly, so that the first is still being drawn
    CHECK(rig.Render(draws, {}) && rig.Render({draws[0]}, {}));
    // the driver's own timeout for submitted work, without waiting out the second that is asked for
    static int waits;
    static u64 longest;
    static PFN_vkWaitForFences real;
    waits = 0;
    longest = 0;
    real = device->Vk.vkWaitForFences;
    device->Vk.vkWaitForFences = [](VkDevice vk, u32 count, const VkFence* fences, VkBool32 all, u64 limit) -> VkResult {
        waits++;
        longest = std::max<u64>(longest, limit);
        return real(vk, count, fences, all, 0);
    };
    CHECK(!rig.Frames.WaitAll());
    CHECK(device->GetError() == VulkanError::Timeout);
    CHECK(!device->CanDestroy());
    // nothing waits again, as that could take seconds each time
    CHECK(!rig.Frames.WaitAll());
    CHECK(!rig.Frames.Begin());
    CHECK_EQ(VulkanDevice::kWaitTries, waits);
    CHECK(longest == VulkanDevice::kWaitNs);
    CHECK_EQ(0, (int)LayerErrors(*device));
}

}
