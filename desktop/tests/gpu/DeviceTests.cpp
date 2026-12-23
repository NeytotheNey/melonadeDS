// The core's VulkanDevice and VulkanApi on a real GPU
#include <cstring>

#include "GpuTest.h"

namespace Tests
{

namespace
{

using namespace melonDS;

// one submit of what record puts in a command buffer, waited for; Vulkan's own objects go again
template <class Record>
bool RunOnGpu(VulkanDevice& device, Record&& record)
{
    const VulkanApi& vk = device.Vk;
    const VkCommandPoolCreateInfo poolInfo {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, device.QueueFamily};
    VkCommandPool pool = VK_NULL_HANDLE;
    if (!device.Check(vk.vkCreateCommandPool(device.Device, &poolInfo, nullptr, &pool), "vkCreateCommandPool"))
        return false;
    const VkFenceCreateInfo fenceInfo {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    const VkCommandBufferAllocateInfo cmdInfo {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    const VkCommandBufferBeginInfo begin {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    bool ok = device.Check(vk.vkCreateFence(device.Device, &fenceInfo, nullptr, &fence), "vkCreateFence")
        && device.Check(vk.vkAllocateCommandBuffers(device.Device, &cmdInfo, &cmd), "vkAllocateCommandBuffers")
        && device.Check(vk.vkBeginCommandBuffer(cmd, &begin), "vkBeginCommandBuffer");
    if (ok)
    {
        record(cmd);
        VkSubmitInfo submit {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        ok = device.Check(vk.vkEndCommandBuffer(cmd), "vkEndCommandBuffer")
            && device.Check(vk.vkQueueSubmit(device.Queue, 1, &submit, fence), "vkQueueSubmit") && device.WaitFence(fence, "the test's submit");
    }
    if (device.CanDestroy())
    {
        vk.vkDestroyFence(device.Device, fence, nullptr);
        vk.vkDestroyCommandPool(device.Device, pool, nullptr);
    }
    return ok;
}

void RecordCopies(const VulkanDevice& device, VkCommandBuffer cmd, const VulkanBuffer& from, const VulkanImage& image, const VulkanBuffer& to)
{
    VkImageMemoryBarrier barrier {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image.Image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    const VkBufferImageCopy copy {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {image.Width, image.Height, 1}};
    device.Vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    device.Vk.vkCmdCopyBufferToImage(cmd, from.Buffer, image.Image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    device.Vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    device.Vk.vkCmdCopyImageToBuffer(cmd, image.Image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to.Buffer, 1, &copy);
    const VkMemoryBarrier toCpu {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
    device.Vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &toCpu, 0, nullptr, 0, nullptr);
}

}

TEST(VulkanDevice, CopiesThroughAnImage)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    constexpr u32 width = 1024, height = 512, size = width * height * 4;
    VulkanBuffer from, to;
    VulkanImage image;
    CHECK(device->CreateBuffer(from, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VulkanDevice::BufferKind::Upload));
    CHECK(device->CreateBuffer(to, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Readback));
    CHECK(device->CreateImage(image, width, height, kVkColorFormat,
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
    for (u32 i = 0; i < size / 4; i++)
        ((u32*)from.Mapped)[i] = i * 2654435761u;
    memset(to.Mapped, 0, size);
    CHECK(RunOnGpu(*device, [&](VkCommandBuffer cmd) { RecordCopies(*device, cmd, from, image, to); }));
    CHECK(device->InvalidateBuffer(to));
    CHECK(!memcmp(from.Mapped, to.Mapped, size));
    device->DestroyImage(image);
    device->DestroyBuffer(from);
    device->DestroyBuffer(to);
    CHECK(!image.Image && !from.Buffer && !to.Mapped);
    CHECK(!device->HasFailed());
    CHECK_EQ(0, (int)device->ValidationErrors);
}

}
