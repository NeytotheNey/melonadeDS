// A Vulkan device for the tests that need a GPU (vktest), without OpenGL and with the validation layer when it's installed
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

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

int ProcessId();

// A file in the temporary folder that no other run of the tests uses.
inline std::filesystem::path TempFile(const std::string& name)
{
    return std::filesystem::temp_directory_path() / ("vktest-" + std::to_string(ProcessId()) + "-" + name);
}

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

// What frames with depth need, with a wait for its thread: Ready or Failed.
inline melonDS::VkDepthStep MakeDepthPipelines(melonDS::VulkanPipelines& pipelines)
{
    melonDS::VkDepthStep step;
    while ((step = pipelines.CreateDepth()) == melonDS::VkDepthStep::More)
        pipelines.JoinDepth();
    return step;
}

// In place of a device's functions: counts the pipelines, and holds or breaks the ones of any thread but the one that called Use.
struct WatchedPipelines
{
    static constexpr int All = 1 << 30;
    static inline std::mutex Lock;
    static inline std::condition_variable Changed;
    static inline std::thread::id Main;
    static inline PFN_vkCreateGraphicsPipelines RealCreate = nullptr;
    static inline PFN_vkDestroyPipeline RealDestroy = nullptr;
    // the other threads': how many were begun, how many may be, the one that fails and how long each takes
    static inline int Begun = 0, Allowed = 0, FailAt = 0, SlowMs = 0;
    static inline int Made = 0, Destroyed = 0;

    static void Use(melonDS::VulkanDevice& device, int allowed = All, int failAt = 0, int slowMs = 0)
    {
        Main = std::this_thread::get_id();
        RealCreate = device.Vk.vkCreateGraphicsPipelines;
        RealDestroy = device.Vk.vkDestroyPipeline;
        Begun = Made = Destroyed = 0;
        Allowed = allowed;
        FailAt = failAt;
        SlowMs = slowMs;
        device.Vk.vkCreateGraphicsPipelines = Create;
        device.Vk.vkDestroyPipeline = Destroy;
    }

    static void Allow(int count)
    {
        const std::lock_guard lock(Lock);
        Allowed = count;
        Changed.notify_all();
    }

    static void WaitUntilBegun(int number)
    {
        std::unique_lock lock(Lock);
        Changed.wait(lock, [number]() { return Begun >= number; });
    }

    static VKAPI_ATTR VkResult VKAPI_CALL Create(VkDevice device, VkPipelineCache cache, melonDS::u32 count, const VkGraphicsPipelineCreateInfo* infos,
                                                 const VkAllocationCallbacks* allocator, VkPipeline* pipelines)
    {
        if (std::this_thread::get_id() != Main)
        {
            std::unique_lock lock(Lock);
            const int number = ++Begun;
            Changed.notify_all();
            Changed.wait(lock, [number]() { return number <= Allowed; });
            if (number == FailAt)
                return VK_ERROR_OUT_OF_DEVICE_MEMORY;
            lock.unlock();
            std::this_thread::sleep_for(std::chrono::milliseconds(SlowMs));
        }
        const VkResult result = RealCreate(device, cache, count, infos, allocator, pipelines);
        const std::lock_guard lock(Lock);
        Made += result == VK_SUCCESS;
        return result;
    }

    static VKAPI_ATTR void VKAPI_CALL Destroy(VkDevice device, VkPipeline pipeline, const VkAllocationCallbacks* allocator)
    {
        RealDestroy(device, pipeline, allocator);
        const std::lock_guard lock(Lock);
        Destroyed++;
    }
};

}
