// A Vulkan device for the tests that need a GPU (vktest), without OpenGL and with the validation layer when it's installed
#pragma once

#include <cstdlib>
#include <memory>

#include "GPU3D_Vulkan_Pipelines.h"
#include "Test.h"
#include "VulkanDevice.h"

namespace Tests
{

// MELONADE_VK_DEPTH_RANGE has the number of the VulkanDepthRange to use at best, for runs of all tests with each
inline melonDS::VulkanDepthRange TestDepthRange()
{
    const char* range = std::getenv("MELONADE_VK_DEPTH_RANGE");
    return range ? (melonDS::VulkanDepthRange)std::atoi(range) : melonDS::VulkanDepthRange::Control;
}

// MELONADE_VK_PRIORITY=1 asks for a queue of high priority, for runs of all tests with one
inline bool TestHighPriority()
{
    const char* priority = std::getenv("MELONADE_VK_PRIORITY");
    return priority && std::atoi(priority);
}

// Whether the process's one GL context is current, in a hidden window on the GPU of MELONADE_VK_GPU; made by the first call, never destroyed.
bool HasContext();

// MELONADE_VK_GPU picks the GPU by its number, 0 without it; null, with the reason in the log, when there's none
inline std::unique_ptr<melonDS::VulkanDevice> MakeTestDevice(melonDS::VulkanDepthRange range = TestDepthRange())
{
    const char* gpu = std::getenv("MELONADE_VK_GPU");
    melonDS::VulkanDeviceOptions options;
    options.ShareWithGL = false;
    options.Gpu = gpu ? (melonDS::u32)std::strtoul(gpu, nullptr, 10) : 0;
    options.Validation = true;
    options.DepthRange = range;
    options.HighPriority = TestHighPriority();
    return melonDS::VulkanDevice::New(options);
}

// Every step of what frames with depth need: Ready or Failed, and how many steps it took.
inline melonDS::VkDepthStep MakeDepthPipelines(melonDS::VulkanPipelines& pipelines, int& steps)
{
    melonDS::VkDepthStep step = melonDS::VkDepthStep::More;
    for (steps = 0; step == melonDS::VkDepthStep::More; steps++)
        step = pipelines.CreateDepth();
    return step;
}

}
