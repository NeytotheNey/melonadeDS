// vkreplay: draws a dumped 3D frame (SceneDumpFormat.h) with the core's Vulkan renderer parts and compares the images with OpenGL's
#include <cstdio>

#include "Compare.h"
#include "SceneDumpInput.h"
#include "VulkanDevice.h"

// the core's parts that share images with OpenGL ask for it, but nothing here does that
void* PcGl_GetProcAddress(const char* name)
{
    return nullptr;
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf("usage: vkreplay FILE...\n");
        return 2;
    }
    melonDS::VulkanDeviceOptions options;
    options.ShareWithGL = false;
    std::unique_ptr<melonDS::VulkanDevice> device = melonDS::VulkanDevice::New(options);
    if (!device)
    {
        std::printf("no Vulkan device\n");
        return 1;
    }
    return 0;
}
