// The core's VulkanDevice and VulkanApi on a real GPU
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <tuple>
#include <type_traits>

#include "Frontend.h"
#include "GPU3D_Vulkan_Frames.h"
#include "GpuTest.h"

namespace Tests
{

int ProcessId()
{
#ifdef _WIN32
    return (int)GetCurrentProcessId();
#else
    return getpid();
#endif
}

namespace
{

using namespace melonDS;

#ifdef _WIN32
#define EXPORTED __declspec(dllexport)

void* OpenLibrary(const char* name)
{
    return (void*)LoadLibraryA(name);
}

void* ThisProgram()
{
    return (void*)GetModuleHandleA(nullptr);
}

void* FindSymbol(void* library, const char* name)
{
    return (void*)GetProcAddress((HMODULE)library, name);
}

constexpr const char* kVulkanLibrary = "vulkan-1.dll";
constexpr const char* kOtherLibrary = "kernel32.dll";
#else
#define EXPORTED __attribute__((visibility("default")))

void* OpenLibrary(const char* name)
{
    return dlopen(name, RTLD_NOW | RTLD_LOCAL);
}

void* ThisProgram()
{
    return dlopen(nullptr, RTLD_NOW);
}

void* FindSymbol(void* library, const char* name)
{
    return dlsym(library, name);
}

constexpr const char* kVulkanLibrary = "libvulkan.so.1";
constexpr const char* kOtherLibrary = "libc.so.6";
#endif

// What the Vulkan library this program exports does wrong; it passes everything else on to the real one.
struct Faults
{
    std::string Missing;              // the function it doesn't have
    std::string Failing;              // the function that returns Result
    VkResult Result = VK_SUCCESS;
    std::string Lacks;                // what the GPU or the library is without
    VkFormat LacksFormat = VK_FORMAT_UNDEFINED;
    int Live = 0;                     // Vulkan objects made and not destroyed
    int Calls11 = 0;                  // of functions a GPU with Vulkan 1.0 doesn't have
    VkResult Refusal = VK_SUCCESS;    // what vkCreateDevice returns when it's asked for a queue priority
    int PriorityCalls = 0;            // of vkCreateDevice that asked for one
} Fault;

struct Tag_vkCreateDevice;
struct Tag_vkEnumerateDeviceExtensionProperties;

VkResult AnswerPriority(const VkDeviceCreateInfo& info)
{
    if (!info.pQueueCreateInfos->pNext)
        return VK_SUCCESS;
    Fault.PriorityCalls++;
    return Fault.Refusal;
}

void HidePriority(const u32* count, VkExtensionProperties* extensions)
{
    for (u32 i = 0; extensions && i < *count && Fault.Lacks == "priority"; i++)
        if (!strcmp(extensions[i].extensionName, VK_EXT_GLOBAL_PRIORITY_EXTENSION_NAME))
            extensions[i].extensionName[0] = 0;
}

template <class Tag, class Function>
struct Wrapped;

template <class Tag, class... Args>
struct Wrapped<Tag, VkResult (VKAPI_PTR*)(Args...)>
{
    static inline VkResult (VKAPI_PTR* Real)(Args...) = nullptr;
    static VKAPI_ATTR VkResult VKAPI_CALL Call(Args... args)
    {
        const bool makes = !strncmp(Tag::Name, "vkCreate", 8) || !strncmp(Tag::Name, "vkAllocate", 10);
        const std::tuple<Args...> all(args...);
        VkResult answer = Fault.Failing == Tag::Name ? Fault.Result : VK_SUCCESS;
        if constexpr (std::is_same_v<Tag, Tag_vkCreateDevice>)
            if (const VkResult refusal = AnswerPriority(*std::get<1>(all)); answer == VK_SUCCESS)
                answer = refusal;
        if (answer == VK_SUCCESS)
        {
            const VkResult result = Real(args...);
            if constexpr (std::is_same_v<Tag, Tag_vkEnumerateDeviceExtensionProperties>)
                HidePriority(std::get<2>(all), std::get<3>(all));
            Fault.Live += makes && result == VK_SUCCESS;
            return result;
        }
        // a failed call leaves its handle undefined
        auto last = std::get<sizeof...(Args) - 1>(all);
        if constexpr (std::is_pointer_v<decltype(last)>)
            if constexpr (!std::is_const_v<std::remove_pointer_t<decltype(last)>>)
                if (makes)
                    memset((void*)last, 0xba, sizeof(*last));
        return answer;
    }
};

template <class Tag, class Owner, class Object>
struct Wrapped<Tag, void (VKAPI_PTR*)(Owner, Object, const VkAllocationCallbacks*)>
{
    static inline void (VKAPI_PTR* Real)(Owner, Object, const VkAllocationCallbacks*) = nullptr;
    static VKAPI_ATTR void VKAPI_CALL Call(Owner owner, Object object, const VkAllocationCallbacks* allocator)
    {
        Fault.Live -= object != VK_NULL_HANDLE;
        Real(owner, object, allocator);
    }
};

template <class Tag, class Object>
struct Wrapped<Tag, void (VKAPI_PTR*)(Object, const VkAllocationCallbacks*)>
{
    static inline void (VKAPI_PTR* Real)(Object, const VkAllocationCallbacks*) = nullptr;
    static VKAPI_ATTR void VKAPI_CALL Call(Object object, const VkAllocationCallbacks* allocator)
    {
        Fault.Live--;
        Real(object, allocator);
    }
};

#define WRAPPED_FUNCTIONS(X) \
    X(vkCreateInstance) X(vkDestroyInstance) X(vkCreateDebugUtilsMessengerEXT) X(vkDestroyDebugUtilsMessengerEXT) \
    X(vkEnumeratePhysicalDevices) X(vkEnumerateDeviceExtensionProperties) X(vkGetPhysicalDeviceImageFormatProperties2) \
    X(vkCreateDevice) X(vkDestroyDevice) X(vkCreateImage) X(vkDestroyImage) X(vkBindImageMemory) X(vkCreateImageView) \
    X(vkDestroyImageView) X(vkAllocateMemory) X(vkFreeMemory) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkBindBufferMemory) \
    X(vkMapMemory) X(vkInvalidateMappedMemoryRanges) X(vkWaitForFences)
#define X(name) struct Tag_##name { static constexpr const char* Name = #name; };
WRAPPED_FUNCTIONS(X)
#undef X

PFN_vkGetInstanceProcAddr RealInstanceProcAddr = nullptr;
PFN_vkGetDeviceProcAddr RealDeviceProcAddr = nullptr;

// the real library's own version of a function
template <class Function>
Function Exported(const char* name)
{
    return (Function)FindSymbol(OpenLibrary(kVulkanLibrary), name);
}

VKAPI_ATTR VkResult VKAPI_CALL FakeInstanceVersion(u32* version)
{
    *version = Fault.Lacks == "library 1.1" ? VK_API_VERSION_1_0 : VK_API_VERSION_1_3;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL FakeProperties(VkPhysicalDevice physical, VkPhysicalDeviceProperties* properties)
{
    static const auto real = Exported<PFN_vkGetPhysicalDeviceProperties>("vkGetPhysicalDeviceProperties");
    real(physical, properties);
    if (Fault.Lacks == "GPU 1.1")
        properties->apiVersion = VK_API_VERSION_1_0;
}

VKAPI_ATTR void VKAPI_CALL FakeProperties2(VkPhysicalDevice physical, VkPhysicalDeviceProperties2* properties)
{
    static const auto real = Exported<PFN_vkGetPhysicalDeviceProperties2>("vkGetPhysicalDeviceProperties2");
    Fault.Calls11++;
    real(physical, properties);
}

VKAPI_ATTR void VKAPI_CALL FakeFeatures(VkPhysicalDevice physical, VkPhysicalDeviceFeatures2* features)
{
    static const auto real = Exported<PFN_vkGetPhysicalDeviceFeatures2>("vkGetPhysicalDeviceFeatures2");
    Fault.Calls11++;
    real(physical, features);
    if (Fault.Lacks == "independentBlend")
        features->features.independentBlend = VK_FALSE;
}

VKAPI_ATTR void VKAPI_CALL FakeFormat(VkPhysicalDevice physical, VkFormat format, VkFormatProperties* properties)
{
    static const auto real = Exported<PFN_vkGetPhysicalDeviceFormatProperties>("vkGetPhysicalDeviceFormatProperties");
    real(physical, format, properties);
    if (Fault.LacksFormat == format || (Fault.Lacks == "depth" && format >= VK_FORMAT_D16_UNORM && format <= VK_FORMAT_D32_SFLOAT_S8_UINT))
        *properties = {};
}

VKAPI_ATTR void VKAPI_CALL FakeFamilies(VkPhysicalDevice physical, u32* count, VkQueueFamilyProperties* families)
{
    static const auto real = Exported<PFN_vkGetPhysicalDeviceQueueFamilyProperties>("vkGetPhysicalDeviceQueueFamilyProperties");
    real(physical, count, families);
    for (u32 i = 0; families && i < *count && Fault.Lacks == "graphics"; i++)
        families[i].queueFlags &= ~VK_QUEUE_GRAPHICS_BIT;
}

// no memory is coherent, so InvalidateBuffer has work and there's no memory for uploads
VKAPI_ATTR void VKAPI_CALL FakeMemory(VkPhysicalDevice physical, VkPhysicalDeviceMemoryProperties* memory)
{
    static const auto real = Exported<PFN_vkGetPhysicalDeviceMemoryProperties>("vkGetPhysicalDeviceMemoryProperties");
    real(physical, memory);
    for (u32 i = 0; i < memory->memoryTypeCount && Fault.Lacks == "coherent"; i++)
        memory->memoryTypes[i].propertyFlags &= ~VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL FakeDeviceProcAddr(VkDevice device, const char* name);

// the function to give for name, real when nothing is wrong with it
PFN_vkVoidFunction Substitute(const char* name, PFN_vkVoidFunction real)
{
    if (Fault.Missing == name || !real)
        return nullptr;
#define X(function) \
    if (!strcmp(name, #function)) \
    { \
        Wrapped<Tag_##function, PFN_##function>::Real = (PFN_##function)real; \
        return (PFN_vkVoidFunction)Wrapped<Tag_##function, PFN_##function>::Call; \
    }
    WRAPPED_FUNCTIONS(X)
#undef X
    const std::pair<const char*, PFN_vkVoidFunction> fakes[] = {{"vkEnumerateInstanceVersion", (PFN_vkVoidFunction)FakeInstanceVersion},
        {"vkGetPhysicalDeviceProperties", (PFN_vkVoidFunction)FakeProperties},
        {"vkGetPhysicalDeviceProperties2", (PFN_vkVoidFunction)FakeProperties2}, {"vkGetPhysicalDeviceFeatures2", (PFN_vkVoidFunction)FakeFeatures},
        {"vkGetPhysicalDeviceFormatProperties", (PFN_vkVoidFunction)FakeFormat},
        {"vkGetPhysicalDeviceQueueFamilyProperties", (PFN_vkVoidFunction)FakeFamilies},
        {"vkGetPhysicalDeviceMemoryProperties", (PFN_vkVoidFunction)FakeMemory}, {"vkGetDeviceProcAddr", (PFN_vkVoidFunction)FakeDeviceProcAddr}};
    for (const auto& [fake, function] : fakes)
        if (!strcmp(name, fake))
            return function;
    return real;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL FakeDeviceProcAddr(VkDevice device, const char* name)
{
    return Substitute(name, RealDeviceProcAddr(device, name));
}

VulkanDeviceOptions FaultyOptions()
{
    const char* gpu = std::getenv("MELONADE_VK_GPU");
    VulkanDeviceOptions options;
    options.Library = ThisProgram();
    options.ShareWithGL = false;
    options.Gpu = gpu ? (u32)std::strtoul(gpu, nullptr, 10) : 0;
    options.Validation = true;
    options.HighPriority = TestHighPriority();
    return options;
}

// a device from the faulty library, for faults after its creation
std::unique_ptr<VulkanDevice> MakeFaultyDevice(const Faults& faults)
{
    Fault = faults;
    return VulkanDevice::New(FaultyOptions());
}

// what run logs
template <class Run>
std::string LogOf(Run&& run)
{
    const std::string path = (std::filesystem::temp_directory_path() / ("vktest-" + std::to_string(ProcessId()) + ".log")).string();
    Frontend::LogFile = fopen(path.c_str(), "w");
    run();
    if (!Frontend::LogFile)
        return {};
    fclose(Frontend::LogFile);
    Frontend::LogFile = nullptr;
    std::string text;
    if (FILE* file = fopen(path.c_str(), "r"))
    {
        char part[512];
        while (const size_t size = fread(part, 1, sizeof(part), file))
            text.append(part, size);
        fclose(file);
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    return text;
}

// no device, the log says why in one line, and nothing is left behind
bool FailsWith(const Faults& faults, const std::string& reason)
{
    Fault = faults;
    bool made = true;
    const std::string log = LogOf([&] { made = VulkanDevice::New(FaultyOptions()) != nullptr; });
    const size_t at = log.find("Vulkan: " + reason);
    const bool good = !made && at != std::string::npos && log.find("Vulkan: ", at + 1) == std::string::npos && !Fault.Live;
    if (!good)
        std::printf("    expected \"%s\", %d objects left, log:\n%s", reason.c_str(), Fault.Live, log.c_str());
    return good;
}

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

TEST(VulkanDevice, RunsOnTheExportedLibrary)
{
    auto device = MakeFaultyDevice({});
    CHECK(device);
    CHECK(Fault.Live > 0);
    device.reset();
    CHECK_EQ(0, Fault.Live);
}

TEST(VulkanDevice, NoVulkanLibrary)
{
    VulkanDeviceOptions options = FaultyOptions();
    options.Library = OpenLibrary(kOtherLibrary);
    const std::string log = LogOf([&] { CHECK(!VulkanDevice::New(options)); });
    CHECK(log.find("vkGetInstanceProcAddr") != std::string::npos);
}

TEST(VulkanDevice, EachFunctionMissing)
{
#define X(name) if (strcmp(#name, "vkDestroyInstance") && strcmp(#name, "vkDestroyDevice")) CHECK(FailsWith({.Missing = #name}, "not supported: " #name));
    MELONDS_VK_GLOBAL_FUNCTIONS(X)
    MELONDS_VK_INSTANCE_FUNCTIONS(X)
    MELONDS_VK_DEVICE_FUNCTIONS(X)
#undef X
}

TEST(VulkanDevice, EachSetupCallFailing)
{
    CHECK(FailsWith({.Failing = "vkCreateInstance", .Result = VK_ERROR_INCOMPATIBLE_DRIVER}, "not supported: vkCreateInstance"));
    CHECK(FailsWith({.Failing = "vkEnumeratePhysicalDevices", .Result = VK_ERROR_OUT_OF_HOST_MEMORY}, "out of memory: vkEnumeratePhysicalDevices"));
    CHECK(FailsWith({.Failing = "vkEnumerateDeviceExtensionProperties", .Result = VK_ERROR_OUT_OF_HOST_MEMORY},
        "out of memory: vkEnumerateDeviceExtensionProperties"));
    CHECK(FailsWith({.Failing = "vkGetPhysicalDeviceImageFormatProperties2", .Result = VK_ERROR_FORMAT_NOT_SUPPORTED},
        "not supported: vkGetPhysicalDeviceImageFormatProperties2"));
    CHECK(FailsWith({.Failing = "vkCreateDevice", .Result = VK_ERROR_DEVICE_LOST}, "device lost: vkCreateDevice"));
}

TEST(VulkanDevice, EachNeedOfTheGpuMissing)
{
    CHECK(FailsWith({.Lacks = "library 1.1"}, "not supported: Vulkan 1.1"));
    CHECK(FailsWith({.Lacks = "GPU 1.1"}, "not supported: a GPU with Vulkan 1.1"));
    CHECK_EQ(0, Fault.Calls11);
    CHECK(FailsWith({.Lacks = "graphics"}, "not supported: a queue for graphics and compute"));
    CHECK(FailsWith({.Lacks = "independentBlend"}, "not supported: independentBlend"));
    CHECK(FailsWith({.Lacks = "depth"}, "not supported: a depth and stencil format"));
    CHECK(FailsWith({.LacksFormat = kVkColorFormat}, "not supported: R8G8B8A8_UNORM targets"));
    CHECK(FailsWith({.LacksFormat = VK_FORMAT_R8_UINT}, "not supported: R8_UINT textures"));
    CHECK(FailsWith({.LacksFormat = VK_FORMAT_A1R5G5B5_UNORM_PACK16}, "not supported: A1R5G5B5_UNORM_PACK16 textures"));
    VulkanDeviceOptions options = FaultyOptions();
    options.Gpu = 99;
    Fault = {};
    CHECK(!VulkanDevice::New(options));
    CHECK_EQ(0, Fault.Live);
}

TEST(VulkanDevice, AsksForNoPriorityByItself)
{
    VulkanDeviceOptions options = FaultyOptions();
    options.HighPriority = false;
    Fault = {};
    const std::string log = LogOf([&] { CHECK(VulkanDevice::New(options)); });
    CHECK_EQ(0, Fault.PriorityCalls);
    CHECK(log.find("VKPRIORITY") == std::string::npos);
}

// NVIDIA isn't asked, as its driver crashes
bool AsksForPriority(const VulkanDevice& device)
{
    return device.Caps.VendorID != 0x10de;
}

TEST(VulkanDevice, HighPriority)
{
    VulkanDeviceOptions options = FaultyOptions();
    options.HighPriority = true;
    Fault = {};
    bool asks = false;
    const std::string log = LogOf([&] {
        auto device = VulkanDevice::New(options);
        CHECK(device && !device->HasFailed());
        CHECK_EQ(0, (int)device->ValidationErrors);
        asks = AsksForPriority(*device);
    });
    CHECK_EQ(asks ? 1 : 0, Fault.PriorityCalls);
    const bool granted = log.find("VKPRIORITY asked for high, got high (0)") != std::string::npos;
    // Linux drivers want a privilege for it
    const std::string refused = "VKPRIORITY asked for high, got the default (" + std::to_string(asks ? VK_ERROR_NOT_PERMITTED_EXT : -7) + ")";
    CHECK(granted ? asks : log.find(refused) != std::string::npos);
    CHECK_EQ(0, Fault.Live);
}

// the driver says no, or doesn't know the extension: a device all the same, and one line about it
TEST(VulkanDevice, HighPriorityRefused)
{
    const Faults faults[] = {{.Refusal = VK_ERROR_NOT_PERMITTED_EXT}, {.Refusal = VK_ERROR_INITIALIZATION_FAILED}, {.Lacks = "priority"}};
    for (const Faults& fault : faults)
    {
        VulkanDeviceOptions options = FaultyOptions();
        options.HighPriority = true;
        Fault = fault;
        bool asks = false;
        const std::string log = LogOf([&] {
            auto device = VulkanDevice::New(options);
            CHECK(device && !device->HasFailed());
            CHECK_EQ(0, (int)device->ValidationErrors);
            asks = AsksForPriority(*device) && fault.Lacks.empty();
        });
        CHECK_EQ(asks ? 1 : 0, Fault.PriorityCalls);
        const size_t at = log.find("VKPRIORITY asked for high, got the default (-");
        CHECK(at != std::string::npos && log.find("VKPRIORITY", at + 1) == std::string::npos);
        CHECK_EQ(0, Fault.Live);
    }
}

TEST(VulkanDevice, DepthFormatWithoutD24)
{
    auto device = MakeFaultyDevice({.LacksFormat = VK_FORMAT_D24_UNORM_S8_UINT});
    CHECK(device);
    CHECK(device->Caps.DepthFormat == VK_FORMAT_D32_SFLOAT_S8_UINT);
}

TEST(VulkanDevice, EachStepOfAnImageFailing)
{
    for (const char* step : {"vkCreateImage", "vkAllocateMemory", "vkBindImageMemory", "vkCreateImageView"})
    {
        auto device = MakeFaultyDevice({});
        CHECK(device);
        const int before = Fault.Live;
        Fault.Failing = step;
        Fault.Result = VK_ERROR_OUT_OF_DEVICE_MEMORY;
        VulkanImage image;
        CHECK(!device->CreateImage(image, 64, 64, kVkColorFormat, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
        CHECK(!image.Image && !image.Memory && !image.View && !image.Width);
        CHECK(device->GetError() == VulkanError::OutOfMemory && device->CanDestroy());
        CHECK_EQ(before, Fault.Live);
        CHECK_EQ(0, (int)device->ValidationErrors);
        device.reset();
        CHECK_EQ(0, Fault.Live);
    }
}

TEST(VulkanDevice, EachStepOfABufferFailing)
{
    for (const char* step : {"vkCreateBuffer", "vkAllocateMemory", "vkBindBufferMemory", "vkMapMemory"})
    {
        auto device = MakeFaultyDevice({});
        CHECK(device);
        const int before = Fault.Live;
        Fault.Failing = step;
        Fault.Result = VK_ERROR_OUT_OF_HOST_MEMORY;
        VulkanBuffer buffer;
        CHECK(!device->CreateBuffer(buffer, 4096, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Readback));
        CHECK(!buffer.Buffer && !buffer.Memory && !buffer.Mapped && !buffer.Size);
        CHECK(device->GetError() == VulkanError::OutOfMemory);
        CHECK_EQ(before, Fault.Live);
        CHECK_EQ(0, (int)device->ValidationErrors);
        device.reset();
        CHECK_EQ(0, Fault.Live);
    }
}

TEST(VulkanDevice, SizesOutsideTheLimits)
{
    auto device = MakeTestDevice();
    CHECK(device);
    VulkanImage image;
    CHECK(!device->CreateImage(image, device->Caps.MaxWidth + 1, 16, kVkColorFormat, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
    CHECK(!device->CreateImage(image, 0, 16, kVkColorFormat, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
    VulkanBuffer buffer;
    CHECK(!device->CreateBuffer(buffer, 0, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Upload));
    CHECK_EQ(0, (int)device->ValidationErrors);
}

TEST(VulkanDevice, MemoryThatIsntCoherent)
{
    auto device = MakeFaultyDevice({.Lacks = "coherent"});
    CHECK(device);
    VulkanBuffer buffer;
    CHECK(device->CreateBuffer(buffer, 4096, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Readback));
    CHECK(!buffer.Coherent && device->InvalidateBuffer(buffer));
    VulkanBuffer upload;
    CHECK(!device->CreateBuffer(upload, 4096, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VulkanDevice::BufferKind::Upload));
    CHECK(device->GetError() == VulkanError::NotSupported);
    Fault.Failing = "vkInvalidateMappedMemoryRanges";
    Fault.Result = VK_ERROR_OUT_OF_HOST_MEMORY;
    CHECK(!device->InvalidateBuffer(buffer));
    device->DestroyBuffer(buffer);
    CHECK_EQ(0, (int)device->ValidationErrors);
    device.reset();
    CHECK_EQ(0, Fault.Live);
}

TEST(VulkanDevice, OnlyTheFirstFailureIsKept)
{
    auto device = MakeTestDevice();
    CHECK(device);
    const std::string log = LogOf([&] {
        CHECK(!device->Check(VK_ERROR_DEVICE_LOST, "first"));
        CHECK(!device->Fail(VulkanError::Pipeline, "second"));
    });
    CHECK(device->GetError() == VulkanError::DeviceLost && !strcmp(device->GetErrorPlace(), "first"));
    CHECK(log.find("device lost: first") != std::string::npos && log.find("second") == std::string::npos);
    CHECK(device->CanDestroy());
    device->Check(VK_TIMEOUT, "third");
    CHECK(!device->CanDestroy() && device->GetError() == VulkanError::DeviceLost);
}

TEST(VulkanDevice, AFenceThatNeverComes)
{
    auto device = MakeFaultyDevice({});
    CHECK(device);
    const VkFenceCreateInfo info {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence = VK_NULL_HANDLE;
    CHECK(device->Vk.vkCreateFence(device->Device, &info, nullptr, &fence) == VK_SUCCESS);
    VulkanImage image;
    CHECK(device->CreateImage(image, 64, 64, kVkColorFormat, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
    const auto start = std::chrono::steady_clock::now();
    CHECK(!device->WaitFence(fence, "a fence nobody signals"));
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    // AMD's driver answers at once for a fence that no submit has
    CHECK(ms < 1000 * VulkanDevice::kWaitTries + 500);
    CHECK(device->GetError() == VulkanError::Timeout && !device->CanDestroy());
    // all but the messenger stays: the GPU may still use it
    const int before = Fault.Live;
    const bool messenger = std::getenv("VK_ADD_LAYER_PATH") != nullptr;
    device->DestroyImage(image);
    CHECK(!image.Image);
    device.reset();
    CHECK_EQ(before - messenger, Fault.Live);
}

// the GPU may still be drawing the frame, so nothing goes
TEST(VulkanDevice, AWaitThatRunsOutOfMemory)
{
    for (const VkResult result : {VK_ERROR_OUT_OF_HOST_MEMORY, VK_ERROR_OUT_OF_DEVICE_MEMORY})
    {
        auto device = MakeFaultyDevice({});
        CHECK(device);
        VulkanPipelines pipelines;
        VulkanTextures textures;
        VulkanFrames frames;
        for (VulkanImage* image : {&textures.Memory, &textures.Palette, &textures.HeapRecords, &textures.HeapColors})
            CHECK(device->CreateImage(*image, 16, 16, kVkColorFormat, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
        CHECK(pipelines.Create(*device, "") && frames.Create(*device, pipelines, textures));
        VkFrame* frame = frames.Begin();
        CHECK(frame && frames.Submit(*frame, VK_NULL_HANDLE, VK_NULL_HANDLE));
        Fault.Failing = "vkWaitForFences";
        Fault.Result = result;
        CHECK(!frames.WaitAll());
        CHECK(device->GetError() == VulkanError::OutOfMemory && !device->CanDestroy() && frame->Pending);
        const int before = Fault.Live;
        frames.Destroy();
        for (VulkanImage* image : {&textures.Memory, &textures.Palette, &textures.HeapRecords, &textures.HeapColors})
            device->DestroyImage(*image);
        pipelines.Destroy();
        CHECK_EQ(before, Fault.Live);
        CHECK_EQ(0, (int)device->ValidationErrors);
        const bool messenger = std::getenv("VK_ADD_LAYER_PATH") != nullptr;
        device.reset();
        CHECK_EQ(before - messenger, Fault.Live);
    }
}

// a lost device uses nothing anymore, so everything goes
TEST(VulkanDevice, AWaitThatLosesTheDevice)
{
    auto device = MakeFaultyDevice({});
    CHECK(device);
    VulkanImage image;
    CHECK(device->CreateImage(image, 64, 64, kVkColorFormat, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
    Fault.Failing = "vkWaitForFences";
    Fault.Result = VK_ERROR_DEVICE_LOST;
    CHECK(!device->WaitFence(VK_NULL_HANDLE, "the test"));
    CHECK(device->GetError() == VulkanError::DeviceLost && device->CanDestroy());
    device->DestroyImage(image);
    device.reset();
    CHECK_EQ(0, Fault.Live);
}

TEST(VulkanDevice, AllocatedBytesFollowWhatIsHeld)
{
    auto device = MakeTestDevice();
    CHECK(device);
    const u64 before = VulkanDevice::GetAllocatedBytes();
    VulkanBuffer buffer;
    CHECK(device->CreateBuffer(buffer, 4096, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VulkanDevice::BufferKind::Upload));
    CHECK(VulkanDevice::GetAllocatedBytes() >= before + 4096);
    VulkanImage image;
    CHECK(device->CreateImage(image, 256, 192, kVkColorFormat, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
    CHECK(VulkanDevice::GetAllocatedBytes() >= before + 4096 + 256 * 192 * 4);
    device->DestroyImage(image);
    device->DestroyBuffer(buffer);
    CHECK(VulkanDevice::GetAllocatedBytes() == before);
}

TEST(VulkanDevice, ValidationSeesMistakes)
{
    auto device = MakeTestDevice();
    CHECK(device);
    if (!std::getenv("VK_ADD_LAYER_PATH"))
        return;
    VulkanBuffer from, to;
    CHECK(device->CreateBuffer(from, 4096, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VulkanDevice::BufferKind::Upload));
    CHECK(device->CreateBuffer(to, 4096, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Upload));
    VulkanImage image;
    CHECK(device->CreateImage(image, 16, 16, kVkColorFormat, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
    const VkBufferImageCopy copy {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {16, 16, 1}};
    VkImageMemoryBarrier barrier {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image.Image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    // two writes of the same texels with nothing between them, which only synchronization validation sees
    CHECK(RunOnGpu(*device, [&](VkCommandBuffer cmd) {
        device->Vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        for (int i = 0; i < 2; i++)
            device->Vk.vkCmdCopyBufferToImage(cmd, from.Buffer, image.Image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    }));
    device->DestroyImage(image);
    device->DestroyBuffer(from);
    device->DestroyBuffer(to);
    CHECK(device->ValidationErrors > 0);
}

}

// this program as a Vulkan library, for VulkanDeviceOptions::Library
extern "C" EXPORTED PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char* name)
{
    using namespace Tests;
    if (!RealInstanceProcAddr)
        RealInstanceProcAddr = Exported<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
    if (!RealInstanceProcAddr)
        return nullptr;
    if (instance)
        RealDeviceProcAddr = (PFN_vkGetDeviceProcAddr)RealInstanceProcAddr(instance, "vkGetDeviceProcAddr");
    return Substitute(name, RealInstanceProcAddr(instance, name));
}
