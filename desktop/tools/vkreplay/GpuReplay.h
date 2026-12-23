// Draws scenes with the core's Vulkan renderer parts, without OpenGL, and reads the images back
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "Compare.h"
#include "GPU3D_Vulkan_Readback.h"
#include "GPU3D_Vulkan_Record.h"
#include "GPU3D_Vulkan_TexScan.h"
#include "SceneDumpFormat.h"

class GpuReplay
{
public:
    using Clock = std::chrono::steady_clock;

    // The ms since start, which becomes now.
    static double Step(Clock::time_point& start)
    {
        const Clock::time_point now = Clock::now();
        const double ms = std::chrono::duration<double, std::milli>(now - start).count();
        start = now;
        return ms;
    }

    // For the first upload, and for one that doesn't depend on the scenes before.
    static melonDS::VkTextureDirty AllDirty()
    {
        melonDS::VkTextureDirty dirty;
        dirty.Texture.SetRange(0, 512 * 1024 / 512);
        dirty.Palette.SetRange(0, 128 * 1024 / 512);
        dirty.TextureChanged = dirty.PaletteChanged = true;
        return dirty;
    }

    GpuReplay() = default;
    GpuReplay(const GpuReplay&) = delete;
    GpuReplay& operator=(const GpuReplay&) = delete;

    ~GpuReplay()
    {
        if (!Device)
            return;
        (void)Frames.WaitAll();
        if (Device->CanDestroy())
        {
            Device->Vk.vkDestroyQueryPool(Device->Device, Times, nullptr);
            Device->DestroyBuffer(Images);
        }
        Targets.Destroy();
        for (melonDS::VulkanImage& color : Colors)
            Device->DestroyImage(color);
        Readback.Destroy();
        Frames.Destroy();
        Textures.Destroy();
        Pipelines.Destroy();
    }

    // False without the GPU or one of the parts; the reason is in the log.
    bool Open(melonDS::u32 gpu, bool validation)
    {
        melonDS::VulkanDeviceOptions options;
        options.ShareWithGL = false;
        options.Gpu = gpu;
        options.Validation = validation;
        if (const char* range = std::getenv("MELONADE_VK_DEPTH_RANGE"))
            options.DepthRange = (melonDS::VulkanDepthRange)std::atoi(range);
        Device = melonDS::VulkanDevice::New(options);
        if (!Device)
            return false;
        VkPhysicalDeviceProperties2 properties {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        Device->Vk.vkGetPhysicalDeviceProperties2(Device->Physical, &properties);
        TickMs = properties.properties.limits.timestampPeriod / 1e6;
        VkQueryPoolCreateInfo times {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        times.queryType = VK_QUERY_TYPE_TIMESTAMP;
        times.queryCount = 2 * melonDS::kVkFrames;
        return Pipelines.Create(*Device, "") && Textures.Create(*Device) && Frames.Create(*Device, Pipelines, Textures) && Readback.Create(*Device)
            && Device->Check(Device->Vk.vkCreateQueryPool(Device->Device, &times, nullptr, &Times), "replay: vkCreateQueryPool");
    }

    // New targets; keep is for Draw's images, without it they are the renderer's own.
    bool Resize(int width, int height, bool keep)
    {
        if (width == Width && height == Height && keep == Targets.Keep)
            return true;
        if (!Frames.WaitAll())
            return false;
        Width = Height = 0;
        if ((melonDS::u32)width > Device->Caps.MaxWidth || (melonDS::u32)height > Device->Caps.MaxHeight)
            return Device->Fail(melonDS::VulkanError::NotSupported, "replay: the scene is too large for this GPU");
        Targets.Destroy();
        VkImageView views[melonDS::kVkFrames];
        for (melonDS::u32 i = 0; i < melonDS::kVkFrames; i++)
        {
            Device->DestroyImage(Colors[i]);
            constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            if (!Device->CreateImage(Colors[i], (melonDS::u32)width, (melonDS::u32)height, melonDS::kVkColorFormat, usage, VK_IMAGE_ASPECT_COLOR_BIT))
                return false;
            views[i] = Colors[i].View;
        }
        Device->DestroyBuffer(Images);
        // color, attributes and depth take 4 bytes a pixel, the stencil 1
        if (!Device->CreateBuffer(Images, (VkDeviceSize)width * (VkDeviceSize)height * 13, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                  melonDS::VulkanDevice::BufferKind::Readback)
            || !Targets.Resize(*Device, Pipelines, width, height, views, keep))
            return false;
        Width = width;
        Height = height;
        return true;
    }

    // CPU times in ms of a frame's steps
    struct StepTimes
    {
        double Upload = 0, Record = 0, Submit = 0;
    };

    // One frame as the renderer makes it, less the sharing; gpuMs gets the time of the frame that used the same buffers before, or -1.
    bool DrawFrame(const SceneDumpInput& input, const melonDS::VkTextureDirty& dirty, const melonDS::VkScene& scene, const melonDS::VkDrawList& draws,
                   bool copy, StepTimes& times, double& gpuMs)
    {
        melonDS::VkFrame* frame = Frames.Begin();
        if (!frame)
            return false;
        const melonDS::VulkanApi& vk = Device->Vk;
        const melonDS::u32 query = frame->Index * 2;
        gpuMs = Timed[frame->Index] ? ReadTime(query) : -1;
        Timed[frame->Index] = true;
        vk.vkCmdResetQueryPool(frame->Cmd, Times, query, 2);
        vk.vkCmdWriteTimestamp(frame->Cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, Times, query);

        Clock::time_point start = Clock::now();
        Frames.Upload(*frame, scene);
        Textures.Upload(frame->Cmd, frame->Index, input.Texture, input.Palette, dirty);
        if (input.Input.Heap)
            Textures.UploadHeap(frame->Cmd, frame->Index, *input.Input.Heap);
        times.Upload = Step(start);

        const VkImage color = Colors[frame->Index].Image;
        Barrier(frame->Cmd, color, VK_IMAGE_ASPECT_COLOR_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        if (!RecordVkScene(*Device, Pipelines, Targets, *frame, scene, draws))
            return false;
        Readback.Record(*frame, color, Colors[frame->Index].View, input.Input.TargetLeft(), input.Input.TargetTop(), scene.Scale);
        if (copy)
            RecordCopies(frame->Cmd, color);
        vk.vkCmdWriteTimestamp(frame->Cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, Times, query + 1);
        times.Record = Step(start);

        const bool submitted = Frames.Submit(*frame, VK_NULL_HANDLE, VK_NULL_HANDLE);
        times.Submit = Step(start);
        return submitted;
    }

    // Draws the scene on its own, after Resize with keep, with all of texture memory, and waits for its images and native picture.
    bool Draw(const SceneDumpInput& input, const melonDS::VkScene& scene, const melonDS::VkDrawList& draws, Pixels (&images)[SceneDump::Image_Count],
              Pixels& capture)
    {
        StepTimes times;
        double gpuMs;
        if (!DrawFrame(input, AllDirty(), scene, draws, true, times, gpuMs) || !Frames.WaitAll() || !Device->InvalidateBuffer(Images))
            return false;

        const size_t count = (size_t)Width * (size_t)Height;
        const auto* words = (const uint32_t*)Images.Mapped;
        for (uint32_t kind = SceneDump::Image_Color; kind <= SceneDump::Image_Depth; kind++)
            images[kind].assign(words + kind * count, words + (kind + 1) * count);
        for (uint32_t& depth : images[SceneDump::Image_Depth])
            depth = Device->Caps.DepthFormat == VK_FORMAT_D24_UNORM_S8_UINT ? depth & 0xFFFFFF : FloatDepth(depth);
        const auto* stencil = (const uint8_t*)(words + 3 * count);
        images[SceneDump::Image_Stencil].assign(stencil, stencil + count);

        capture.resize(256 * 192);
        for (int line = 0; line < 192; line++)
            std::copy_n(Readback.GetLine(line), 256, &capture[(size_t)line * 256]);
        return !Device->HasFailed();
    }

    std::unique_ptr<melonDS::VulkanDevice> Device;
    // what the renderer keeps from frame to frame to draw faster, here from scene to scene
    std::unique_ptr<melonDS::VkTextureScan> Scan = std::make_unique<melonDS::VkTextureScan>();
    std::unique_ptr<melonDS::VkTexelHeap> Heap = std::make_unique<melonDS::VkTexelHeap>();

private:
    static uint32_t FloatDepth(uint32_t bits)
    {
        float depth;
        memcpy(&depth, &bits, sizeof(depth));
        return SceneDump::Depth24(depth);
    }

    // The frame's submit is done, so its times are there.
    double ReadTime(melonDS::u32 query)
    {
        uint64_t ticks[2] {};
        const VkResult result = Device->Vk.vkGetQueryPoolResults(Device->Device, Times, query, 2, sizeof(ticks), ticks, sizeof(uint64_t),
                                                                 VK_QUERY_RESULT_64_BIT);
        return result == VK_SUCCESS ? (double)(ticks[1] - ticks[0]) * TickMs : -1;
    }

    void Barrier(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, VkPipelineStageFlags fromStage, VkAccessFlags fromAccess,
                 VkImageLayout from, VkPipelineStageFlags toStage, VkAccessFlags toAccess, VkImageLayout to)
    {
        VkImageMemoryBarrier barrier {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.srcAccessMask = fromAccess;
        barrier.dstAccessMask = toAccess;
        barrier.oldLayout = from;
        barrier.newLayout = to;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = {aspect, 0, 1, 0, 1};
        Device->Vk.vkCmdPipelineBarrier(cmd, fromStage, toStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    }

    // The images as RecordVkScene leaves them with Targets.Keep, one after the other into Images.
    void RecordCopies(VkCommandBuffer cmd, VkImage color)
    {
        constexpr VkPipelineStageFlags TESTS = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        constexpr VkImageAspectFlags DEPTH_STENCIL = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
        Barrier(cmd, color, VK_IMAGE_ASPECT_COLOR_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        Barrier(cmd, Targets.Attr.Image, VK_IMAGE_ASPECT_COLOR_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        Barrier(cmd, Targets.Depth.Image, DEPTH_STENCIL, TESTS | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

        const VkImage images[] = {color, Targets.Attr.Image, Targets.Depth.Image, Targets.Depth.Image};
        constexpr VkImageAspectFlags ASPECTS[] = {VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_STENCIL_BIT};
        for (uint32_t kind = 0; kind < SceneDump::Image_Count; kind++)
        {
            VkBufferImageCopy region {};
            region.bufferOffset = (VkDeviceSize)Width * (VkDeviceSize)Height * 4 * kind;
            region.imageSubresource = {ASPECTS[kind], 0, 0, 1};
            region.imageExtent = {(uint32_t)Width, (uint32_t)Height, 1};
            Device->Vk.vkCmdCopyImageToBuffer(cmd, images[kind], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, Images.Buffer, 1, &region);
        }

        VkMemoryBarrier host {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        Device->Vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
    }

    melonDS::VulkanPipelines Pipelines;
    melonDS::VulkanTextures Textures;
    melonDS::VulkanFrames Frames;
    melonDS::VulkanReadback Readback;
    melonDS::VulkanImage Colors[melonDS::kVkFrames];
    melonDS::VulkanTargets Targets;
    melonDS::VulkanBuffer Images;
    int Width = 0, Height = 0;
    VkQueryPool Times = VK_NULL_HANDLE;
    bool Timed[melonDS::kVkFrames] {};
    double TickMs = 0;
};
