// A Vulkan device for the tests that need a GPU (vktest), without OpenGL and with the validation layer when it's installed
#pragma once

#include <cstdlib>
#include <memory>

#include "Test.h"
#include "VulkanDevice.h"

namespace Tests
{

// MELONADE_VK_GPU picks the GPU by its number, 0 without it; null, with the reason in the log, when there's none
inline std::unique_ptr<melonDS::VulkanDevice> MakeTestDevice()
{
    const char* gpu = std::getenv("MELONADE_VK_GPU");
    melonDS::VulkanDeviceOptions options;
    options.ShareWithGL = false;
    options.Gpu = gpu ? (melonDS::u32)std::strtoul(gpu, nullptr, 10) : 0;
    options.Validation = true;
    return melonDS::VulkanDevice::New(options);
}

}
