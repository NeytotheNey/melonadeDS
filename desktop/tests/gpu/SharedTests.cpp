// The core's images shared between Vulkan and OpenGL, in a hidden window's context
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <pdh.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "GpuTest.h"
#include "GPU3D_Vulkan_Frames.h"
#include "GPU3D_Vulkan_Readback.h"
#include "VulkanShared.h"
#ifdef _WIN32
#include <vulkan/vulkan_win32.h>
#endif

using namespace melonDS;

namespace Tests
{

namespace
{

#ifdef _WIN32
using Handle = HANDLE;
using MemoryGetInfo = VkMemoryGetWin32HandleInfoKHR;
using SemaphoreGetInfo = VkSemaphoreGetWin32HandleInfoKHR;
#define MEMORY_EXPORT vkGetMemoryWin32HandleKHR
#define SEMAPHORE_EXPORT vkGetSemaphoreWin32HandleKHR
#define MEMORY_IMPORT glImportMemoryWin32HandleEXT
#define SEMAPHORE_IMPORT glImportSemaphoreWin32HandleEXT
using MemoryImport = PFNGLIMPORTMEMORYWIN32HANDLEEXTPROC;
using SemaphoreImport = PFNGLIMPORTSEMAPHOREWIN32HANDLEEXTPROC;
constexpr const char* kSemaphoreExtension = "GL_EXT_semaphore_win32";

bool IsOpen(Handle handle)
{
    DWORD flags;
    return GetHandleInformation(handle, &flags);
}

int OpenHandles()
{
    DWORD count = 0;
    GetProcessHandleCount(GetCurrentProcess(), &count);
    return (int)count;
}

// MB of GPU memory this process holds, or -1; not the "Dedicated Usage" counter, which never goes down for an image imported into OpenGL
int GpuMemory()
{
    const std::string path = "\\GPU Process Memory(pid_" + std::to_string(GetCurrentProcessId()) + "_*)\\Total Committed";
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER counter = nullptr;
    if (PdhOpenQueryA(nullptr, 0, &query) != ERROR_SUCCESS)
        return -1;
    // one entry for each GPU
    PDH_FMT_COUNTERVALUE_ITEM_A items[64];
    DWORD bytes = sizeof(items), count = 0;
    LONGLONG sum = -1;
    if (PdhAddEnglishCounterA(query, path.c_str(), 0, &counter) == ERROR_SUCCESS && PdhCollectQueryData(query) == ERROR_SUCCESS
        && PdhGetFormattedCounterArrayA(counter, PDH_FMT_LARGE, &bytes, &count, items) == ERROR_SUCCESS)
    {
        sum = 0;
        for (DWORD i = 0; i < count; i++)
            sum += items[i].FmtValue.largeValue;
    }
    PdhCloseQuery(query);
    return sum < 0 ? -1 : (int)(sum >> 20);
}

// ---- OpenGL on the GPU MELONADE_VK_GPU names

struct AdapterFromHdc { HDC Dc; UINT Adapter; LUID Luid; UINT Source; };
struct AdapterFromLuid { LUID Luid; UINT Adapter; };
LUID WantedLuid;
LONG (APIENTRY* RealFromHdc)(AdapterFromHdc*);
LONG (APIENTRY* RealFromLuid)(AdapterFromLuid*);

LONG APIENTRY RedirectedFromHdc(AdapterFromHdc* open)
{
    const LONG result = RealFromHdc(open);
    AdapterFromLuid other {WantedLuid, 0};
    if (result == 0 && RealFromLuid(&other) == 0)
    {
        open->Adapter = other.Adapter;
        open->Luid = WantedLuid;
    }
    return result;
}

// Windows has no setting for a process's OpenGL GPU, so this changes what opengl32.dll hears about a window's, in this process only.
bool RedirectOpenGL()
{
    HMODULE gdi = LoadLibraryA("gdi32.dll");
    BYTE* base = (BYTE*)LoadLibraryA("opengl32.dll");
    if (!gdi || !base)
        return false;
    RealFromHdc = (decltype(RealFromHdc))(void*)GetProcAddress(gdi, "D3DKMTOpenAdapterFromHdc");
    RealFromLuid = (decltype(RealFromLuid))(void*)GetProcAddress(gdi, "D3DKMTOpenAdapterFromLuid");
    if (!RealFromHdc || !RealFromLuid)
        return false;
    auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto* dll = (IMAGE_IMPORT_DESCRIPTOR*)(base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; dll->Name; dll++)
    {
        auto* name = (IMAGE_THUNK_DATA*)(base + dll->OriginalFirstThunk);
        auto* slot = (IMAGE_THUNK_DATA*)(base + dll->FirstThunk);
        for (; name->u1.AddressOfData; name++, slot++)
        {
            if ((name->u1.Ordinal & IMAGE_ORDINAL_FLAG)
                || std::strcmp((char*)((IMAGE_IMPORT_BY_NAME*)(base + name->u1.AddressOfData))->Name, "D3DKMTOpenAdapterFromHdc"))
                continue;
            DWORD old;
            if (!VirtualProtect(&slot->u1.Function, sizeof(void*), PAGE_READWRITE, &old))
                return false;
            slot->u1.Function = (ULONGLONG)RedirectedFromHdc;
            VirtualProtect(&slot->u1.Function, sizeof(void*), old, &old);
            return true;
        }
    }
    return false;
}

LUID GetLuid(const VulkanDevice& device)
{
    VkPhysicalDeviceIDProperties id {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
    VkPhysicalDeviceProperties2 properties {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id};
    device.Vk.vkGetPhysicalDeviceProperties2(device.Physical, &properties);
    LUID luid;
    std::memcpy(&luid, id.deviceLUID, sizeof(luid));
    return luid;
}

bool MoveOpenGLTo(const VulkanDevice& device)
{
    WantedLuid = GetLuid(device);
    return RedirectOpenGL();
}

bool IsWantedGpu(const VulkanDevice& device)
{
    const LUID luid = GetLuid(device);
    return !std::memcmp(&luid, &WantedLuid, sizeof(luid));
}
#else
using Handle = int;
using MemoryGetInfo = VkMemoryGetFdInfoKHR;
using SemaphoreGetInfo = VkSemaphoreGetFdInfoKHR;
#define MEMORY_EXPORT vkGetMemoryFdKHR
#define SEMAPHORE_EXPORT vkGetSemaphoreFdKHR
#define MEMORY_IMPORT glImportMemoryFdEXT
#define SEMAPHORE_IMPORT glImportSemaphoreFdEXT
using MemoryImport = PFNGLIMPORTMEMORYFDEXTPROC;
using SemaphoreImport = PFNGLIMPORTSEMAPHOREFDEXTPROC;
constexpr const char* kSemaphoreExtension = "GL_EXT_semaphore_fd";

bool IsOpen(Handle handle)
{
    return fcntl(handle, F_GETFD) != -1;
}

int OpenHandles()
{
    const std::filesystem::directory_iterator files("/proc/self/fd");
    return (int)std::distance(begin(files), end(files));
}

// MB of VRAM and system memory this process's GPU clients hold, or -1 when the driver doesn't say
int GpuMemory()
{
    // a client can have several descriptors
    std::map<std::string, long long> clients;
    for (const auto& entry : std::filesystem::directory_iterator("/proc/self/fdinfo"))
    {
        std::ifstream file(entry.path());
        std::string line, client;
        long long total = 0;
        while (std::getline(file, line))
        {
            std::istringstream words(line);
            std::string key, unit;
            words >> key;
            long long size = 0;
            if (key == "drm-client-id:")
                words >> client;
            else if ((key == "drm-total-vram:" || key == "drm-total-gtt:") && words >> size >> unit)
                total += unit == "MiB" ? size << 10 : size;
        }
        if (!client.empty())
            clients[client] = total;
    }
    long long sum = 0;
    for (const auto& [client, total] : clients)
        sum += total;
    return sum ? (int)(sum >> 10) : -1;
}

// Mesa's DRI_PRIME does it before the process starts, and PicksOpenGLsGpu sees whether they match.
bool MoveOpenGLTo(const VulkanDevice&)
{
    return true;
}

bool IsWantedGpu(const VulkanDevice&)
{
    return true;
}
#endif
#define NAME_OF_(function) #function
#define NAME_OF(function) NAME_OF_(function)

// ---- failures on demand: the function Name says fails, the others go through and are counted

struct FaultState
{
    std::string Name;
    // made and not destroyed yet, by kind
    std::map<std::string, int> Live;
    // every handle Vulkan exported
    std::vector<Handle> Handles;
    // glWaitSemaphoreEXT's calls, and the texture of the last
    int Waits = 0;
    GLuint WaitedTexture = 0;
    VulkanApi Real;
    std::map<std::string, void*> RealGL;
};

FaultState& Faults()
{
    static FaultState state;
    return state;
}

bool Fails(const std::string& name)
{
    return Faults().Name == name;
}

// a failed create may leave anything in its handle
template <class Handle>
VkResult FailWithGarbage(Handle* handle)
{
    std::memset(handle, 0x5A, sizeof(*handle));
    return VK_ERROR_OUT_OF_DEVICE_MEMORY;
}

VkResult CountMade(VkResult result, const char* kind)
{
    Faults().Live[kind] += result == VK_SUCCESS;
    return result;
}

#define FAKE_CREATE(name, Info, Handle, kind) \
    VkResult VKAPI_CALL Fake_##name(VkDevice device, const Info* info, const VkAllocationCallbacks* allocator, Handle* handle) \
    { \
        return Fails(#name) ? FailWithGarbage(handle) : CountMade(Faults().Real.name(device, info, allocator, handle), kind); \
    }
#define FAKE_DESTROY(name, Handle, kind) \
    void VKAPI_CALL Fake_##name(VkDevice device, Handle handle, const VkAllocationCallbacks* allocator) \
    { \
        Faults().Live[kind] -= handle != VK_NULL_HANDLE; \
        Faults().Real.name(device, handle, allocator); \
    }
FAKE_CREATE(vkCreateImage, VkImageCreateInfo, VkImage, "image")
FAKE_CREATE(vkAllocateMemory, VkMemoryAllocateInfo, VkDeviceMemory, "memory")
FAKE_CREATE(vkCreateImageView, VkImageViewCreateInfo, VkImageView, "view")
FAKE_CREATE(vkCreateSemaphore, VkSemaphoreCreateInfo, VkSemaphore, "semaphore")
FAKE_DESTROY(vkDestroyImage, VkImage, "image")
FAKE_DESTROY(vkFreeMemory, VkDeviceMemory, "memory")
FAKE_DESTROY(vkDestroyImageView, VkImageView, "view")
FAKE_DESTROY(vkDestroySemaphore, VkSemaphore, "semaphore")
#undef FAKE_CREATE
#undef FAKE_DESTROY

VkResult VKAPI_CALL Fake_vkBindImageMemory(VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize offset)
{
    return Fails("vkBindImageMemory") ? VK_ERROR_OUT_OF_DEVICE_MEMORY : Faults().Real.vkBindImageMemory(device, image, memory, offset);
}

void VKAPI_CALL Fake_vkGetImageMemoryRequirements(VkDevice device, VkImage image, VkMemoryRequirements* needs)
{
    Faults().Real.vkGetImageMemoryRequirements(device, image, needs);
    if (Fails("vkGetImageMemoryRequirements"))
        needs->memoryTypeBits = 0;
}

template <class Get, class Info>
VkResult ExportHandle(const char* name, VkDevice device, const Info* info, Handle* handle)
{
    if (Fails(name))
        return FailWithGarbage(handle);
    const VkResult result = ((Get)Faults().Real.vkGetDeviceProcAddr(device, name))(device, info, handle);
    if (result == VK_SUCCESS)
        Faults().Handles.push_back(*handle);
    return result;
}

VkResult VKAPI_CALL Fake_GetMemoryHandle(VkDevice device, const MemoryGetInfo* info, Handle* handle)
{
    return ExportHandle<decltype(&Fake_GetMemoryHandle)>(NAME_OF(MEMORY_EXPORT), device, info, handle);
}

VkResult VKAPI_CALL Fake_GetSemaphoreHandle(VkDevice device, const SemaphoreGetInfo* info, Handle* handle)
{
    return ExportHandle<decltype(&Fake_GetSemaphoreHandle)>(NAME_OF(SEMAPHORE_EXPORT), device, info, handle);
}

PFN_vkVoidFunction VKAPI_CALL Fake_vkGetDeviceProcAddr(VkDevice device, const char* name)
{
    if (Fails(std::string("no ") + name))
        return nullptr;
    if (!std::strcmp(name, NAME_OF(MEMORY_EXPORT)))
        return (PFN_vkVoidFunction)Fake_GetMemoryHandle;
    if (!std::strcmp(name, NAME_OF(SEMAPHORE_EXPORT)))
        return (PFN_vkVoidFunction)Fake_GetSemaphoreHandle;
    return Faults().Real.vkGetDeviceProcAddr(device, name);
}

// a failing GL call isn't made and leaves an error behind
template <class Function, class... Args>
void CallGL(const char* name, Args... args)
{
    if (Fails(name))
        glEnable(0xFFFF);
    else
        ((Function)Faults().RealGL[name])(args...);
}

void GL_APIENTRY Fake_ImportMemory(GLuint memory, GLuint64 size, GLenum type, Handle handle)
{
    CallGL<MemoryImport>(NAME_OF(MEMORY_IMPORT), memory, size, type, handle);
}

void GL_APIENTRY Fake_glTexStorageMem2DEXT(GLenum target, GLsizei levels, GLenum format, GLsizei width, GLsizei height, GLuint memory,
    GLuint64 offset)
{
    CallGL<PFNGLTEXSTORAGEMEM2DEXTPROC>("glTexStorageMem2DEXT", target, levels, format, width, height, memory, offset);
}

void GL_APIENTRY Fake_ImportSemaphore(GLuint semaphore, GLenum type, Handle handle)
{
    CallGL<SemaphoreImport>(NAME_OF(SEMAPHORE_IMPORT), semaphore, type, handle);
}

void GL_APIENTRY Fake_glCreateMemoryObjectsEXT(GLsizei count, GLuint* names)
{
    Faults().Live["GL memory"] += count;
    CallGL<PFNGLCREATEMEMORYOBJECTSEXTPROC>("glCreateMemoryObjectsEXT", count, names);
}

void GL_APIENTRY Fake_glDeleteMemoryObjectsEXT(GLsizei count, const GLuint* names)
{
    Faults().Live["GL memory"] -= count;
    CallGL<PFNGLDELETEMEMORYOBJECTSEXTPROC>("glDeleteMemoryObjectsEXT", count, names);
}

void GL_APIENTRY Fake_glGenSemaphoresEXT(GLsizei count, GLuint* names)
{
    Faults().Live["GL semaphore"] += count;
    CallGL<PFNGLGENSEMAPHORESEXTPROC>("glGenSemaphoresEXT", count, names);
}

void GL_APIENTRY Fake_glDeleteSemaphoresEXT(GLsizei count, const GLuint* names)
{
    Faults().Live["GL semaphore"] -= count;
    CallGL<PFNGLDELETESEMAPHORESEXTPROC>("glDeleteSemaphoresEXT", count, names);
}

void GL_APIENTRY Fake_glWaitSemaphoreEXT(GLuint semaphore, GLuint buffers, const GLuint* bufferNames, GLuint textures, const GLuint* textureNames,
    const GLenum* layouts)
{
    Faults().Waits++;
    Faults().WaitedTexture = textures == 1 ? textureNames[0] : 0;
    CallGL<PFNGLWAITSEMAPHOREEXTPROC>("glWaitSemaphoreEXT", semaphore, buffers, bufferNames, textures, textureNames, layouts);
}

// the same for OpenGL's own functions, and the real ones back at the end
struct SwapGL
{
    SwapGL()
    {
        GenTextures = pcgl_glGenTextures;
        DeleteTextures = pcgl_glDeleteTextures;
        FenceSync = pcgl_glFenceSync;
        ClientWaitSync = pcgl_glClientWaitSync;
        GetStringi = pcgl_glGetStringi;
        pcgl_glGenTextures = [](GLsizei count, GLuint* names) {
            Faults().Live["texture"] += count;
            GenTextures(count, names);
        };
        pcgl_glDeleteTextures = [](GLsizei count, const GLuint* names) {
            for (GLsizei i = 0; i < count; i++)
                Faults().Live["texture"] -= names[i] != 0;
            DeleteTextures(count, names);
        };
        pcgl_glFenceSync = [](GLenum condition, GLbitfield flags) { return Fails("glFenceSync") ? (GLsync)nullptr : FenceSync(condition, flags); };
        pcgl_glClientWaitSync = [](GLsync sync, GLbitfield flags, GLuint64 ns) {
            const bool once = Fails("glClientWaitSync once");
            if (once)
                Faults().Name.clear();
            return once || Fails("glClientWaitSync") ? (GLenum)GL_TIMEOUT_EXPIRED : ClientWaitSync(sync, flags, ns);
        };
        pcgl_glGetStringi = [](GLenum name, GLuint index) {
            const GLubyte* text = GetStringi(name, index);
            const bool hidden = Fails("no extension") && text && !std::strcmp((const char*)text, kSemaphoreExtension);
            return hidden ? (const GLubyte*)"" : text;
        };
    }
    ~SwapGL()
    {
        pcgl_glGenTextures = GenTextures;
        pcgl_glDeleteTextures = DeleteTextures;
        pcgl_glFenceSync = FenceSync;
        pcgl_glClientWaitSync = ClientWaitSync;
        pcgl_glGetStringi = GetStringi;
    }

    static inline PFNGLGENTEXTURESPROC GenTextures;
    static inline PFNGLDELETETEXTURESPROC DeleteTextures;
    static inline PFNGLFENCESYNCPROC FenceSync;
    static inline PFNGLCLIENTWAITSYNCPROC ClientWaitSync;
    static inline PFNGLGETSTRINGIPROC GetStringi;
};

void SwapVulkan(VulkanApi& vk)
{
    Faults().Real = vk;
#define X(name) vk.name = Fake_##name;
    X(vkCreateImage) X(vkDestroyImage) X(vkAllocateMemory) X(vkFreeMemory) X(vkCreateImageView) X(vkDestroyImageView)
    X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkBindImageMemory) X(vkGetImageMemoryRequirements) X(vkGetDeviceProcAddr)
#undef X
}

bool NothingLeft()
{
    bool nothing = true;
    for (const auto& [kind, count] : Faults().Live)
    {
        if (count)
            std::printf("    %d of %s left\n", count, kind.c_str());
        nothing &= !count;
    }
    for (Handle handle : Faults().Handles)
        nothing &= !IsOpen(handle);
    return nothing;
}

// ---- OpenGL

bool MakeContext()
{
    if (std::getenv("MELONADE_VK_GPU"))
    {
        auto device = MakeTestDevice();
        if (!device)
            return false;
        if (!MoveOpenGLTo(*device))
        {
            std::printf("shared images: can't move OpenGL to that GPU\n");
            return false;
        }
    }
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO))
        return false;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_Window* window = SDL_CreateWindow("vktest", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 64, 64,
        SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!window || !SDL_GL_CreateContext(window))
    {
        std::printf("shared images: no OpenGL ES 3.2 context: %s\n", SDL_GetError());
        return false;
    }
    const int missing = PcGl_Load([](const char* name) { return SDL_GL_GetProcAddress(name); });
    std::printf("shared images: OpenGL on %s, %d functions missing\n", glGetString(GL_RENDERER), missing);
    GLuint vao;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    return true;
}

}

bool HasContext()
{
    static const bool made = MakeContext();
    return made;
}

namespace
{

std::unique_ptr<VulkanDevice> MakeSharingDevice()
{
    VulkanDeviceOptions options;
    options.Validation = true;
    options.HighPriority = TestHighPriority();
    return HasContext() ? VulkanDevice::New(options) : nullptr;
}

// ---- the pattern: a base color and 8 bands, each the lower half of an eighth of the height; every channel changes with the frame

constexpr int kBands = 8;
using Color = std::array<u8, 4>;

// part 0 is the base, 1 to 8 the bands
Color PatternColor(int frame, int part)
{
    return {u8(frame * 7 + part * 31), u8(frame * 13 + part * 17 + 85), u8(frame * 29 + part * 53 + 170), u8(frame * 3 + part * 11 + 40)};
}

VkClearValue PatternClear(int frame, int part)
{
    VkClearValue value;
    const Color color = PatternColor(frame, part);
    for (int i = 0; i < 4; i++)
        value.color.float32[i] = color[i] / 255.0f;
    return value;
}

Color PatternAt(int y, int height, int frame)
{
    const int band = y * kBands / height;
    // a band's first row is rounded down, so the row before the next band can already be in it
    const int next = band + 1 < kBands && y >= (band + 1) * height / kBands ? band + 1 : band;
    return PatternColor(frame, y - next * height / kBands < height / kBands / 2 ? next + 1 : 0);
}

bool IsPattern(const u8* pixels, int width, int height, int frame)
{
    for (int y = 0; y < height; y++)
    {
        const Color want = PatternAt(y, height, frame);
        for (int x = 0; x < width; x++, pixels += 4)
        {
            if (std::memcmp(pixels, want.data(), 4))
                return false;
        }
    }
    return true;
}

GLuint MakeProgram(const char* fragment)
{
    const char* header = "#version 320 es\nprecision highp float;\nprecision highp int;\n";
    const char* vertex = "void main() { gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0); }";
    const GLuint program = glCreateProgram();
    for (GLenum type : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER})
    {
        const char* source[] = {header, type == GL_VERTEX_SHADER ? vertex : fragment};
        const GLuint shader = glCreateShader(type);
        glShaderSource(shader, 2, source, nullptr);
        glCompileShader(shader);
        glAttachShader(program, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    return program;
}

bool IsLinked(GLuint program)
{
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    return linked;
}

// Two shared images with what a renderer and a compositor have around them, and GPU work on demand to make either side late.
class Handoff
{
public:
    ~Handoff()
    {
        if (!Device)
            return;
        (void)WaitVulkan();
        FreeImages();
        glDeleteFramebuffers(1, &Output);
        glDeleteTextures(1, &OutputTexture);
        glDeleteProgram(Sample);
        glDeleteProgram(Load);
        if (!Device->CanDestroy())
            return;
        const VulkanApi& vk = Device->Vk;
        vk.vkDestroyRenderPass(Device->Device, Pass, nullptr);
        for (const VkFrame& frame : Frames)
            vk.vkDestroyFence(Device->Device, frame.Done, nullptr);
        vk.vkDestroyCommandPool(Device->Device, Pool, nullptr);
        Device->DestroyBuffer(LoadBuffer);
    }

    bool Create()
    {
        Device = MakeSharingDevice();
        return Device && (Sharing = VulkanSharing::New(*Device)) && CreateVulkan() && CreateGL();
    }

    // The old images go first, as in a size change, with OpenGL maybe still at work on them.
    bool Resize(int width, int height)
    {
        if (!WaitVulkan())
            return false;
        FreeImages();
        Width = width;
        Height = height;
        for (int i = 0; i < 2; i++)
        {
            if (!(Images[i] = Sharing->CreateImage(width, height)))
                return false;
            const VkFramebufferCreateInfo info {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, Pass, 1, &Images[i]->View,
                (u32)width, (u32)height, 1};
            if (!Device->Check(Device->Vk.vkCreateFramebuffer(Device->Device, &info, nullptr, &Framebuffers[i]), "test framebuffer"))
                return false;
        }
        glDeleteTextures(1, &OutputTexture);
        glGenTextures(1, &OutputTexture);
        glBindTexture(GL_TEXTURE_2D, OutputTexture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
        glBindFramebuffer(GL_FRAMEBUFFER, Output);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, OutputTexture, 0);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }

    // Draws frame's pattern into image i with the renderer's readback; without the piece's calls and semaphores when synced is false.
    bool Render(int i, int frame, bool synced = true)
    {
        const VulkanApi& vk = Device->Vk;
        VkSemaphore wait = VK_NULL_HANDLE, signal = VK_NULL_HANDLE;
        if (!WaitVulkan() || (synced && !Images[i]->BeforeSubmit(wait, signal)))
            return false;
        const VkCommandBuffer cmd = Frames[i].Cmd;
        const VkCommandBufferBeginInfo begin {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        if (!Device->Check(vk.vkBeginCommandBuffer(cmd, &begin), "test begin"))
            return false;
        Images[i]->RecordAcquire(cmd);
        RecordPattern(cmd, i, frame);
        if (LateReadback)
            Readback.Skip(0, 0, Height / 192);
        else
            Readback.Record(Frames[i], Images[i]->Image, Images[i]->View, 0, 0, Height / 192, {Height / 192 / 2, Height / 192 / 2});
        Images[i]->RecordRelease(cmd);

        const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        const VkSubmitInfo submit {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, wait != VK_NULL_HANDLE, &wait, &stage, 1, &cmd,
            signal != VK_NULL_HANDLE, &signal};
        if (!Device->Check(vk.vkEndCommandBuffer(cmd), "test end") || !SubmitLoad()
            || !Device->Check(vk.vkQueueSubmit(Device->Queue, 1, &submit, Frames[i].Done), "test submit"))
            return false;
        Frames[i].Pending = true;
        LastRender = frame;
        return !synced || Images[i]->AfterSubmit();
    }

    // Draws frame's pattern into image 0 and the next one's into image 1 with one submit, as a picture's color and depth.
    bool RenderBoth(VulkanFrames& frames, int frame)
    {
        VkFrame* begun = frames.WaitAll() ? frames.Begin() : nullptr;
        if (!begun)
            return false;
        VkSemaphore waits[2] {}, signals[2] {};
        for (int i = 0; i < 2; i++)
        {
            Images[i]->RecordAcquire(begun->Cmd);
            RecordPattern(begun->Cmd, i, frame + i);
            Images[i]->RecordRelease(begun->Cmd);
            if (!Images[i]->BeforeSubmit(waits[i], signals[i]))
                return false;
        }
        return SubmitLoad() && frames.Submit(*begun, waits[0], signals[0], waits[1], signals[1]) && Images[0]->AfterSubmit() && Images[1]->AfterSubmit();
    }

    // What the compositor does, into a texture of its own; without the piece's wait and fence when synced is false.
    bool Blit(int i, bool synced = true)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, Output);
        glViewport(0, 0, Width, Height);
        glUseProgram(Load);
        for (int draw = 0; draw < GLDraws; draw++)
        {
            glDrawArrays(GL_TRIANGLES, 0, 3);
            // in several pieces, as Windows runs a single one to its end before Vulkan's next
            glFlush();
        }
        glActiveTexture(GL_TEXTURE0);
        if (!synced)
            glBindTexture(GL_TEXTURE_2D, Images[i]->Texture);
        else if (!Images[i]->BindForGL())
            return false;
        glUseProgram(Sample);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        return !synced || Images[i]->EndGLUse();
    }

    // Whether the last Blit shows all of frame; waits for GL.
    bool Shows(int frame)
    {
        Pixels.resize((size_t)Width * Height * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, Output);
        glReadPixels(0, 0, Width, Height, GL_RGBA, GL_UNSIGNED_BYTE, Pixels.data());
        return IsPattern(Pixels.data(), Width, Height, frame);
    }

    // Whether display capture gets the last render, which is in image i; before the next render, as that resets the fence.
    bool ReadsBack(int i)
    {
        if (Readback.IsMissing())
            Readback.ReadShown(*Images[i]);
        for (int y = 0; y < 192; y++)
        {
            const Color color = PatternAt(y, 192, LastRender);
            const u32 want = color[2] >> 2 | color[1] >> 2 << 8 | color[0] >> 2 << 16 | (u32)(color[3] >> 3) << 24;
            const u32* line = Frames[i].Pending ? Readback.GetLine(y) : nullptr;
            for (int x = 0; x < 256; x++)
            {
                if (!line || line[x] != want)
                    return false;
            }
        }
        return !Device->HasFailed();
    }

    // Every render, or every Blit, takes at least ms of GPU time from here on.
    bool MakeVulkanLate(double ms)
    {
        for (VulkanFills = 1; VulkanFills < 65536; VulkanFills *= 2)
        {
            const Uint64 start = SDL_GetPerformanceCounter();
            if (!Render(0, 0, false) || !WaitVulkan())
                return false;
            if (MsSince(start) >= ms)
                return true;
        }
        return false;
    }
    bool MakeGLLate(double ms)
    {
        for (GLDraws = 1; GLDraws < 65536; GLDraws *= 2)
        {
            glFinish();
            const Uint64 start = SDL_GetPerformanceCounter();
            (void)Blit(0, false);
            glFinish();
            if (MsSince(start) >= ms)
                return true;
        }
        return false;
    }

    bool WaitVulkan()
    {
        for (VkFrame& frame : Frames)
        {
            if (!frame.Pending)
                continue;
            if (!Device->WaitFence(frame.Done, "test fence")
                || !Device->Check(Device->Vk.vkResetFences(Device->Device, 1, &frame.Done), "test reset"))
                return false;
            frame.Pending = false;
        }
        return true;
    }

    std::unique_ptr<VulkanDevice> Device;
    std::unique_ptr<VulkanSharing> Sharing;
    std::unique_ptr<VulkanSharedImage> Images[2];
    int VulkanFills = 0, GLDraws = 0;
    // renders have no readback of their own, so ReadsBack has OpenGL read the image
    bool LateReadback = false;

private:
    static double MsSince(Uint64 start)
    {
        return 1000.0 * (double)(SDL_GetPerformanceCounter() - start) / (double)SDL_GetPerformanceFrequency();
    }

    bool CreateVulkan()
    {
        const VulkanApi& vk = Device->Vk;
        const VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        const VkAttachmentDescription color {0, kVkColorFormat, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, layout, layout};
        const VkAttachmentReference reference {0, layout};
        VkSubpassDescription subpass {};
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &reference;
        const VkRenderPassCreateInfo pass {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 1, &color, 1, &subpass};
        const VkCommandPoolCreateInfo pool {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
            VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, Device->QueueFamily};
        const VkFenceCreateInfo fence {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (!Device->Check(vk.vkCreateRenderPass(Device->Device, &pass, nullptr, &Pass), "test pass")
            || !Device->Check(vk.vkCreateCommandPool(Device->Device, &pool, nullptr, &Pool), "test pool")
            || !Device->Check(vk.vkCreateFence(Device->Device, &fence, nullptr, &Frames[0].Done), "test fence")
            || !Device->Check(vk.vkCreateFence(Device->Device, &fence, nullptr, &Frames[1].Done), "test fence"))
            return false;
        const VkCommandBufferAllocateInfo allocate {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, Pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 3};
        ClearAttachments = (PFN_vkCmdClearAttachments)vk.vkGetDeviceProcAddr(Device->Device, "vkCmdClearAttachments");
        FillBuffer = (PFN_vkCmdFillBuffer)vk.vkGetDeviceProcAddr(Device->Device, "vkCmdFillBuffer");
        VkCommandBuffer commands[3] {};
        if (!ClearAttachments || !FillBuffer || !Device->Check(vk.vkAllocateCommandBuffers(Device->Device, &allocate, commands), "test commands"))
            return false;
        for (u32 i = 0; i < 2; i++)
        {
            Frames[i].Index = i;
            Frames[i].Cmd = commands[i];
        }
        LoadCmd = commands[2];
        return Readback.Create(*Device)
            && Device->CreateBuffer(LoadBuffer, 64 << 20, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Readback) && RecordLoad(LoadCmd);
    }

    bool CreateGL()
    {
        glGenFramebuffers(1, &Output);
        Sample = MakeProgram("uniform highp sampler2D tex; layout(location = 0) out vec4 color;\n"
            "void main() { color = texelFetch(tex, ivec2(gl_FragCoord.xy), 0); }");
        Load = MakeProgram("layout(location = 0) out vec4 color;\n"
            "void main() { vec2 v = gl_FragCoord.xy; for (int i = 0; i < 400; i++) v = fract(sin(v.yx * 1.7 + float(i)) * 43.1);\n"
            "color = vec4(v, 0.0, 1.0); }");
        return IsLinked(Sample) && IsLinked(Load);
    }

    void FreeImages()
    {
        for (int i = 0; i < 2; i++)
        {
            if (Device->CanDestroy())
                Device->Vk.vkDestroyFramebuffer(Device->Device, Framebuffers[i], nullptr);
            Framebuffers[i] = VK_NULL_HANDLE;
            Images[i].reset();
        }
    }

    // work the pattern has to wait for
    bool RecordLoad(VkCommandBuffer cmd)
    {
        const VulkanApi& vk = Device->Vk;
        const VkCommandBufferBeginInfo begin {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT};
        if (!Device->Check(vk.vkBeginCommandBuffer(cmd, &begin), "test begin"))
            return false;
        FillBuffer(cmd, LoadBuffer.Buffer, 0, VK_WHOLE_SIZE, 0);
        const VkMemoryBarrier barrier {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT};
        vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            0, 1, &barrier, 0, nullptr, 0, nullptr);
        return Device->Check(vk.vkEndCommandBuffer(cmd), "test end");
    }

    // One submit each, so OpenGL's work can get between them as the GPU runs a submit to its end.
    bool SubmitLoad()
    {
        const VkSubmitInfo submit {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &LoadCmd};
        for (int i = 0; i < VulkanFills; i++)
        {
            if (!Device->Check(Device->Vk.vkQueueSubmit(Device->Queue, 1, &submit, VK_NULL_HANDLE), "test load"))
                return false;
        }
        return true;
    }

    void RecordPattern(VkCommandBuffer cmd, int i, int frame)
    {
        const VkClearValue base = PatternClear(frame, 0);
        const VkRenderPassBeginInfo begin {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, Pass, Framebuffers[i],
            {{0, 0}, {(u32)Width, (u32)Height}}, 1, &base};
        Device->Vk.vkCmdBeginRenderPass(cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
        for (int band = 0; band < kBands; band++)
        {
            const VkClearAttachment clear {VK_IMAGE_ASPECT_COLOR_BIT, 0, PatternClear(frame, band + 1)};
            const VkClearRect rect {{{0, band * Height / kBands}, {(u32)Width, (u32)(Height / kBands / 2)}}, 0, 1};
            ClearAttachments(cmd, 1, &clear, 1, &rect);
        }
        Device->Vk.vkCmdEndRenderPass(cmd);
    }

    PFN_vkCmdClearAttachments ClearAttachments = nullptr;
    PFN_vkCmdFillBuffer FillBuffer = nullptr;
    VkRenderPass Pass = VK_NULL_HANDLE;
    VkCommandPool Pool = VK_NULL_HANDLE;
    VkCommandBuffer LoadCmd = VK_NULL_HANDLE;
    // one for each image
    VkFrame Frames[2];
    VkFramebuffer Framebuffers[2] {};
    VulkanBuffer LoadBuffer;
    VulkanReadback Readback;
    GLuint Output = 0, OutputTexture = 0, Sample = 0, Load = 0;
    int Width = 0, Height = 0, LastRender = 0;
    std::vector<u8> Pixels;
};

}

TEST(VulkanShared, PicksOpenGLsGpu)
{
    auto device = MakeSharingDevice();
    CHECK(device != nullptr);
    VkPhysicalDevice gpus[8];
    u32 count = 8;
    CHECK(device->Vk.vkEnumeratePhysicalDevices(device->Instance, &count, gpus) >= 0);
    int matches = 0;
    for (u32 i = 0; i < count; i++)
        matches += VulkanSharing::MatchesGL(device->Vk, gpus[i]);
    CHECK_EQ(1, matches);
    CHECK(VulkanSharing::MatchesGL(device->Vk, device->Physical));
    CHECK(VulkanSharing::CheckDevice(device->Vk, device->Physical));
    CHECK(VulkanDevice::IsSupported());
    CHECK(!std::getenv("MELONADE_VK_GPU") || IsWantedGpu(*device));
}

TEST(VulkanShared, ColorsAtEveryScale)
{
    Handoff handoff;
    CHECK(handoff.Create());
    for (int scale : {1, 2, 3, 4, 6, 8, 12, 16})
    {
        CHECK(handoff.Resize(256 * scale, 192 * scale));
        for (int frame = 0; frame < 8; frame++)
        {
            CHECK(handoff.Render(frame & 1, frame));
            CHECK(handoff.Blit(frame & 1));
            CHECK(handoff.Shows(frame));
            CHECK(handoff.ReadsBack(frame & 1));
        }
    }
    // an odd size, as a wide view can have
    CHECK(handoff.Resize(1371, 577));
    CHECK(handoff.Render(0, 5) && handoff.Blit(0) && handoff.Shows(5) && handoff.ReadsBack(0));
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
    CHECK_EQ(0, (int)glGetError());
}

TEST(VulkanShared, RightWhenVulkanIsLate)
{
    Handoff handoff;
    CHECK(handoff.Create() && handoff.Resize(1024, 768) && handoff.MakeVulkanLate(25));
    for (int frame = 10; frame < 30; frame++)
        CHECK(handoff.Render(frame & 1, frame) && handoff.Blit(frame & 1) && handoff.Shows(frame));
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
}

TEST(VulkanShared, RightWhenOpenGLIsLate)
{
    Handoff handoff;
    CHECK(handoff.Create() && handoff.Resize(1024, 768) && handoff.Render(0, 0) && handoff.MakeGLLate(25));
    for (int frame = 10; frame < 30; frame++)
    {
        CHECK(handoff.Render(frame & 1, frame) && handoff.Blit(frame & 1));
        // into the image the Blit still reads, which is looked at after
        CHECK(handoff.Render(frame & 1, frame + 100));
        CHECK(handoff.Shows(frame));
    }
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
}

// A capture that nobody expected (VulkanReadback::ReadShown), before and after the picture's Blit, and with either side late.
TEST(VulkanShared, LateReadback)
{
    Handoff handoff;
    CHECK(handoff.Create());
    handoff.LateReadback = true;
    int frame = 0;
    for (int scale : {1, 2, 3, 4, 8, 16})
    {
        CHECK(handoff.Resize(256 * scale, 192 * scale));
        for (int i = 0; i < 4; i++, frame++)
        {
            CHECK(handoff.Render(frame & 1, frame) && handoff.ReadsBack(frame & 1));
            CHECK(handoff.Blit(frame & 1) && handoff.Shows(frame));
            frame++;
            CHECK(handoff.Render(frame & 1, frame) && handoff.Blit(frame & 1) && handoff.ReadsBack(frame & 1) && handoff.Shows(frame));
        }
    }
    CHECK(handoff.Resize(1024, 768) && handoff.MakeVulkanLate(25));
    for (int i = 0; i < 10; i++, frame++)
        CHECK(handoff.Render(frame & 1, frame) && handoff.ReadsBack(frame & 1) && handoff.Blit(frame & 1) && handoff.Shows(frame));
    handoff.VulkanFills = 0;
    CHECK(handoff.MakeGLLate(25));
    for (int i = 0; i < 10; i++, frame++)
        CHECK(handoff.Render(frame & 1, frame) && handoff.Blit(frame & 1) && handoff.ReadsBack(frame & 1) && handoff.Shows(frame));

    // the GL state it finds is there again after it
    glActiveTexture(GL_TEXTURE1);
    GLuint names[4];
    glGenTextures(1, names);
    glBindTexture(GL_TEXTURE_2D, names[0]);
    glGenFramebuffers(2, names + 1);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, names[1]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, names[2]);
    glGenBuffers(1, names + 3);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, names[3]);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 1, 1);
    CHECK(handoff.Render(frame & 1, frame));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, names[0]);
    CHECK(handoff.ReadsBack(frame & 1));
    constexpr GLenum bindings[] = {GL_TEXTURE_BINDING_2D, GL_READ_FRAMEBUFFER_BINDING, GL_DRAW_FRAMEBUFFER_BINDING, GL_PIXEL_PACK_BUFFER_BINDING};
    for (int i = 0; i < 4; i++)
    {
        GLint bound = 0;
        glGetIntegerv(bindings[i], &bound);
        CHECK_EQ((int)names[i], (int)bound);
    }
    CHECK(glIsEnabled(GL_SCISSOR_TEST));
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glDeleteTextures(1, names);
    glDeleteFramebuffers(2, names + 1);
    glDeleteBuffers(1, names + 3);
    CHECK_EQ(0, (int)glGetError());
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
}

// The Blit after the next render reads the picture that render left alone (VulkanRenderer::KeepFrameForBlit), however late either side is.
TEST(VulkanShared, KeptPictureIsWhole)
{
    Handoff handoff;
    CHECK(handoff.Create() && handoff.Resize(1024, 768) && handoff.Render(1, 9));
    const auto run = [&handoff](int first) {
        for (int frame = first; frame < first + 20; frame++)
        {
            const int kept = (frame - 1) & 1;
            if (!handoff.Render(kept ^ 1, frame) || !handoff.Blit(kept) || !handoff.Shows(frame - 1))
                return false;
        }
        return true;
    };
    CHECK(run(10));
    CHECK(handoff.MakeVulkanLate(25) && handoff.Render(1, 29) && run(30));
    handoff.VulkanFills = 0;
    CHECK(handoff.MakeGLLate(25) && handoff.Render(1, 49) && run(50));
    // the render after the next one draws into the picture that a Blit still reads
    for (int frame = 70; frame < 90; frame++)
    {
        const int kept = (frame - 1) & 1;
        CHECK(handoff.Render(kept ^ 1, frame) && handoff.Blit(kept) && handoff.Render(kept, frame + 100));
        CHECK(handoff.Shows(frame - 1));
        CHECK(handoff.Render(kept ^ 1, frame));
    }
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
}

// Whichever of a submit's two images OpenGL reads, each one's semaphore is signaled and waited for once, which the validation layer checks.
TEST(VulkanShared, TwoImagesOfOneSubmit)
{
    Handoff handoff;
    CHECK(handoff.Create() && handoff.Resize(1024, 768) && handoff.MakeVulkanLate(5));
    VulkanPipelines pipelines;
    VulkanTextures textures;
    VulkanFrames frames;
    CHECK(pipelines.Create(*handoff.Device, "") && textures.Create(*handoff.Device) && frames.Create(*handoff.Device, pipelines, textures));
    bool ok = true;
    for (int frame = 0; frame < 64 && ok; frame++)
    {
        ok = handoff.RenderBoth(frames, frame);
        // both, one of them, none, or both twice
        for (int blit = 0; blit < (frame % 5 == 4 ? 2 : 1); blit++)
            for (int i = 0; i < 2; i++)
                if (frame % 5 == 4 || frame % 5 & (1 << i))
                    ok = ok && handoff.Blit(i) && handoff.Shows(frame + i);
    }
    ok = frames.WaitAll() && ok;
    CHECK(ok);
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
    CHECK_EQ(0, (int)glGetError());
}

VkDriverId DriverOf(const VulkanDevice& device)
{
    VkPhysicalDeviceDriverProperties driver {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 properties {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
    device.Vk.vkGetPhysicalDeviceProperties2(device.Physical, &properties);
    return driver.driverID;
}

// The two tests above see a missing wait: without the piece's calls their pictures are wrong.
TEST(VulkanShared, MissingWaitsAreCaught)
{
    Handoff handoff;
    CHECK(handoff.Create() && handoff.Resize(1024, 768) && handoff.MakeVulkanLate(25));
    int noSemaphore = 0, noFence = 0;
    for (int frame = 10; frame < 30; frame++)
    {
        CHECK(handoff.Render(frame & 1, frame) && handoff.Blit(frame & 1, false));
        noSemaphore += !handoff.Shows(frame);
        CHECK(handoff.Blit(frame & 1));
    }
    handoff.VulkanFills = 0;
    CHECK(handoff.MakeGLLate(25));
    for (int frame = 10; frame < 30; frame++)
    {
        CHECK(handoff.Render(frame & 1, frame) && handoff.Blit(frame & 1));
        CHECK(handoff.Render(frame & 1, frame + 100, false));
        noFence += !handoff.Shows(frame);
    }
    std::printf("shared images: %d of 20 wrong without the semaphore, %d of 20 without the fence\n", noSemaphore, noFence);
    // RADV and radeonsi share a GPU queue that runs Vulkan's work first; SemaphoreHoldsOpenGLBack has another
    CHECK(noSemaphore >= 10 || DriverOf(*handoff.Device) == VK_DRIVER_ID_MESA_RADV);
    CHECK(noFence >= 10);
}

#ifndef _WIN32
// A device with only a compute queue, which the GPU runs next to OpenGL's work, and one submit on it that takes a while.
struct ComputeLoad
{
    explicit ComputeLoad(const VulkanDevice& device) : Vk(device.Vk)
    {
        VkQueueFamilyProperties families[16];
        u32 count = 16;
        Vk.vkGetPhysicalDeviceQueueFamilyProperties(device.Physical, &count, families);
        while (Family < count && (families[Family].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) != VK_QUEUE_COMPUTE_BIT)
            Family++;
        Exists = Family < count;
        if (Exists)
            Ok = CreateDevice(device.Physical) && CreateBuffer() && CreateSemaphore() && RecordFills();
    }
    ~ComputeLoad()
    {
        if (!Device)
            return;
        Vk.vkDestroyFence(Device, Done, nullptr);
        Vk.vkDestroySemaphore(Device, Signal, nullptr);
        Vk.vkDestroyCommandPool(Device, Pool, nullptr);
        Vk.vkDestroyBuffer(Device, Buffer, nullptr);
        Vk.vkFreeMemory(Device, Memory, nullptr);
        Vk.vkDestroyDevice(Device, nullptr);
    }

    bool CreateDevice(VkPhysicalDevice physical)
    {
        const float priority = 1;
        const VkDeviceQueueCreateInfo queue {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, Family, 1, &priority};
        const char* extension = VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME;
        const VkDeviceCreateInfo info {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, nullptr, 0, 1, &queue, 0, nullptr, 1, &extension, nullptr};
        if (Vk.vkCreateDevice(physical, &info, nullptr, &Device) != VK_SUCCESS || Vk.LoadDevice(Device))
            return false;
        Vk.vkGetDeviceQueue(Device, Family, 0, &Queue);
        return true;
    }

    bool CreateBuffer()
    {
        VkBufferCreateInfo info {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = 64 << 20;
        info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (Vk.vkCreateBuffer(Device, &info, nullptr, &Buffer) != VK_SUCCESS)
            return false;
        VkMemoryRequirements needs;
        Vk.vkGetBufferMemoryRequirements(Device, Buffer, &needs);
        u32 type = 0;
        while (!(needs.memoryTypeBits >> type & 1))
            type++;
        const VkMemoryAllocateInfo memory {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, needs.size, type};
        return Vk.vkAllocateMemory(Device, &memory, nullptr, &Memory) == VK_SUCCESS
            && Vk.vkBindBufferMemory(Device, Buffer, Memory, 0) == VK_SUCCESS;
    }

    // with Descriptor for OpenGL
    bool CreateSemaphore()
    {
        const VkExternalSemaphoreHandleTypeFlagBits type = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT;
        const VkExportSemaphoreCreateInfo exported {VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, nullptr, type};
        const VkSemaphoreCreateInfo info {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &exported};
        const VkFenceCreateInfo fence {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (Vk.vkCreateFence(Device, &fence, nullptr, &Done) != VK_SUCCESS || Vk.vkCreateSemaphore(Device, &info, nullptr, &Signal) != VK_SUCCESS)
            return false;
        const VkSemaphoreGetFdInfoKHR get {VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, nullptr, Signal, type};
        const auto getFd = (PFN_vkGetSemaphoreFdKHR)Vk.vkGetDeviceProcAddr(Device, "vkGetSemaphoreFdKHR");
        return getFd && getFd(Device, &get, &Descriptor) == VK_SUCCESS;
    }

    bool RecordFills()
    {
        const auto fill = (PFN_vkCmdFillBuffer)Vk.vkGetDeviceProcAddr(Device, "vkCmdFillBuffer");
        const VkCommandPoolCreateInfo pool {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, Family};
        if (!fill || Vk.vkCreateCommandPool(Device, &pool, nullptr, &Pool) != VK_SUCCESS)
            return false;
        const VkCommandBufferAllocateInfo info {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, Pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        const VkCommandBufferBeginInfo begin {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        if (Vk.vkAllocateCommandBuffers(Device, &info, &Cmd) != VK_SUCCESS || Vk.vkBeginCommandBuffer(Cmd, &begin) != VK_SUCCESS)
            return false;
        const VkMemoryBarrier barrier {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT};
        for (u32 i = 0; i < 60; i++)
        {
            fill(Cmd, Buffer, 0, VK_WHOLE_SIZE, i);
            Vk.vkCmdPipelineBarrier(Cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
        }
        return Vk.vkEndCommandBuffer(Cmd) == VK_SUCCESS;
    }

    bool Submit(bool signals)
    {
        const VkSubmitInfo submit {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &Cmd, signals, &Signal};
        return Vk.vkResetFences(Device, 1, &Done) == VK_SUCCESS && Vk.vkQueueSubmit(Queue, 1, &submit, Done) == VK_SUCCESS;
    }
    bool Wait()
    {
        return Vk.vkWaitForFences(Device, 1, &Done, VK_TRUE, 5000000000) == VK_SUCCESS;
    }

    VulkanApi Vk;
    // whether the GPU has such a queue, and whether everything was made
    bool Exists = false, Ok = false;
    u32 Family = 0;
    VkDevice Device = VK_NULL_HANDLE;
    VkQueue Queue = VK_NULL_HANDLE;
    VkBuffer Buffer = VK_NULL_HANDLE;
    VkDeviceMemory Memory = VK_NULL_HANDLE;
    VkCommandPool Pool = VK_NULL_HANDLE;
    VkCommandBuffer Cmd = VK_NULL_HANDLE;
    VkFence Done = VK_NULL_HANDLE;
    VkSemaphore Signal = VK_NULL_HANDLE;
    int Descriptor = -1;
};

// Linux only, as MissingWaitsAreCaught shows it on Windows: OpenGL's work ends after Vulkan's with the semaphore, and can end long before without.
TEST(VulkanShared, SemaphoreHoldsOpenGLBack)
{
    auto device = MakeSharingDevice();
    CHECK(device != nullptr);
    ComputeLoad load(*device);
    if (!load.Exists)
    {
        std::printf("shared images: no compute queue to try the semaphore on\n");
        return;
    }
    CHECK(load.Ok);
    const auto genSemaphores = (PFNGLGENSEMAPHORESEXTPROC)SDL_GL_GetProcAddress("glGenSemaphoresEXT");
    const auto deleteSemaphores = (PFNGLDELETESEMAPHORESEXTPROC)SDL_GL_GetProcAddress("glDeleteSemaphoresEXT");
    const auto import = (SemaphoreImport)SDL_GL_GetProcAddress(NAME_OF(SEMAPHORE_IMPORT));
    const auto wait = (PFNGLWAITSEMAPHOREEXTPROC)SDL_GL_GetProcAddress("glWaitSemaphoreEXT");
    GLuint semaphore, texture, framebuffer;
    genSemaphores(1, &semaphore);
    import(semaphore, GL_HANDLE_TYPE_OPAQUE_FD_EXT, load.Descriptor);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 64, 64);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    CHECK_EQ(0, (int)glGetError());
    // the part of Vulkan's time after which OpenGL is done, or -1
    const auto measure = [&](bool waits) {
        glFinish();
        const Uint64 start = SDL_GetPerformanceCounter();
        if (!load.Submit(waits))
            return -1.0;
        if (waits)
            wait(semaphore, 0, nullptr, 0, nullptr, nullptr);
        glClear(GL_COLOR_BUFFER_BIT);
        glFinish();
        const double gl = (double)(SDL_GetPerformanceCounter() - start);
        return load.Wait() ? gl / (double)(SDL_GetPerformanceCounter() - start) : -1.0;
    };
    // until one is early, as a game's frame on the same GPU can come between
    double without = 1;
    int rounds = 0;
    while (rounds < 40 && without > 0.5)
    {
        // what other programs queued during the last round has to run first
        SDL_Delay(50);
        without = measure(false);
        rounds++;
    }
    std::printf("shared images: without the semaphore OpenGL took %.2f of Vulkan's time in round %d\n", without, rounds);
    CHECK(without >= 0 && without <= 0.5);
    for (int round = 0; round < 5; round++)
        CHECK(measure(true) >= 0.9);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &texture);
    deleteSemaphores(1, &semaphore);
    CHECK_EQ(0, (int)glGetError());
}
#endif

// Whether a capture's blit takes this texel for every pixel, from RGBA8 as the renderer's.
bool BlitTakes(VkOffset2D texel, int scale)
{
    const int width = 256 * scale, height = 192 * scale;
    std::vector<u8> texels((size_t)width * height * 4), native(256 * 192 * 4);
    for (int i = 0; i < width * height; i++)
    {
        texels[i * 4] = u8(i % width % scale);
        texels[i * 4 + 1] = u8(i / width % scale);
    }
    GLuint textures[2], framebuffers[2];
    glGenTextures(2, textures);
    glGenFramebuffers(2, framebuffers);
    for (int i = 0; i < 2; i++)
    {
        const GLenum target = i ? GL_DRAW_FRAMEBUFFER : GL_READ_FRAMEBUFFER;
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, i ? 256 : width, i ? 192 : height);
        if (!i)
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
        glBindFramebuffer(target, framebuffers[i]);
        glFramebufferTexture2D(target, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[i], 0);
    }
    glBlitFramebuffer(0, 0, width, height, 0, 0, 256, 192, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[1]);
    glReadPixels(0, 0, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, native.data());
    glDeleteFramebuffers(2, framebuffers);
    glDeleteTextures(2, textures);
    int wrong = 0;
    for (int i = 0; i < 256 * 192; i++)
        wrong += native[i * 4] != texel.x || native[i * 4 + 1] != texel.y;
    if (wrong)
        std::printf("shared images: %d of a capture's pixels aren't texel %d,%d at scale %d\n", wrong, texel.x, texel.y, scale);
    return !wrong;
}

TEST(VulkanShared, BlitTexelIsOpenGLs)
{
    CHECK(HasContext());
    for (int scale = 1; scale <= 16; scale++)
    {
        const VkOffset2D texel = VulkanSharing::BlitTexel(scale);
        CHECK(BlitTakes(texel, scale));
    }
    CHECK_EQ(0, (int)glGetError());
}

TEST(VulkanShared, BlitTexelLeavesTheState)
{
    CHECK(HasContext());
    const GLenum names[] = {GL_READ_FRAMEBUFFER_BINDING, GL_DRAW_FRAMEBUFFER_BINDING, GL_TEXTURE_BINDING_2D, GL_PIXEL_UNPACK_BUFFER_BINDING,
        GL_PIXEL_PACK_BUFFER_BINDING, GL_ACTIVE_TEXTURE, GL_SCISSOR_TEST};
    GLuint framebuffers[2], buffers[2], texture;
    glGenFramebuffers(2, framebuffers);
    glGenBuffers(2, buffers);
    glGenTextures(1, &texture);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffers[1]);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffers[0]);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[1]);
    glBindTexture(GL_TEXTURE_2D, texture);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 1, 1);
    GLint before[std::size(names)], after[std::size(names)];
    for (size_t i = 0; i < std::size(names); i++)
        glGetIntegerv(names[i], &before[i]);
    const VkOffset2D texel = VulkanSharing::BlitTexel(4);
    for (size_t i = 0; i < std::size(names); i++)
        glGetIntegerv(names[i], &after[i]);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glDeleteFramebuffers(2, framebuffers);
    glDeleteBuffers(2, buffers);
    glDeleteTextures(1, &texture);
    CHECK(!std::memcmp(before, after, sizeof(before)));
    CHECK(BlitTakes(texel, 4));
    CHECK_EQ(0, (int)glGetError());
}

// The renderer draws again before a Blit: A, B, the Blit of B, then A once more with its first signal unused.
TEST(VulkanShared, RendersNoBlitReads)
{
    Handoff handoff;
    CHECK(handoff.Create() && handoff.Resize(1024, 768));
    for (int late = 0; late < 2; late++)
    {
        CHECK(!late || handoff.MakeVulkanLate(25));
        for (int frame = 0; frame < 30; frame += 3)
        {
            CHECK(handoff.Render(0, frame) && handoff.Render(1, frame + 1));
            CHECK(handoff.Blit(1) && handoff.Shows(frame + 1));
            CHECK(handoff.Render(0, frame + 2));
            CHECK(handoff.Blit(0) && handoff.Shows(frame + 2));
        }
    }
    handoff.VulkanFills = 0;
    for (int frame = 0; frame < 5; frame++)
        CHECK(handoff.Render(0, frame));
    for (int blit = 0; blit < 3; blit++)
        CHECK(handoff.Blit(0) && handoff.Shows(4));
    // a Blit that never gets to EndGLUse, and images that go with a signal unused
    CHECK(handoff.Images[0]->BindForGL());
    CHECK(handoff.Render(0, 5) && handoff.Render(1, 6));
    CHECK(handoff.Blit(0) && handoff.Shows(5));
    CHECK(handoff.Resize(256, 192));
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
}

TEST(VulkanShared, SizeChanges)
{
    Handoff handoff;
    CHECK(handoff.Create());
    int frame = 0;
    for (int change = 0; change < 30; change++)
    {
        const int scale = std::array {1, 4, 8, 16, 2, 6}[change % 6];
        CHECK(handoff.Resize(256 * scale, 192 * scale));
        for (int i = 0; i < 4; i++, frame++)
            CHECK(handoff.Render(frame & 1, frame) && handoff.Blit(frame & 1));
        // the other changes come with OpenGL still at work
        CHECK(change % 3 || handoff.Shows(frame - 1));
    }
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
}

TEST(VulkanShared, CreateAndDestroyLeavesNothing)
{
    Handoff handoff;
    CHECK(handoff.Create());
    int warm = 0, warmMemory = 0;
    for (int round = 1; round <= 200; round++)
    {
        CHECK(handoff.Resize(1024, 768));
        CHECK(round % 2 || (handoff.Render(0, round) && handoff.Blit(0) && handoff.Shows(round)));
        if (round == 50)
        {
            // first, as Windows' counters open handles of their own the first time
            warmMemory = GpuMemory();
            warm = OpenHandles();
        }
    }
    const int endMemory = GpuMemory(), end = OpenHandles();
    std::printf("shared images: %d handles after 50 rounds, %d after 200\n", warm, end);
    std::printf("shared images: %d MB of GPU memory after 50 rounds, %d after 200\n", warmMemory, endMemory);
    CHECK(warmMemory > 0 && endMemory > 0);
    // a leak of one image a round would be 450
    CHECK(endMemory <= warmMemory + 50);
    // and of one handle 150
    CHECK(end <= warm + 8);
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
}

TEST(VulkanShared, FailureAtEachStepLeavesNothing)
{
    const char* const steps[] = {"no " NAME_OF(MEMORY_EXPORT), "no " NAME_OF(SEMAPHORE_EXPORT), "no glWaitSemaphoreEXT", "no extension",
        "vkCreateImage", "vkGetImageMemoryRequirements", "vkAllocateMemory", "vkBindImageMemory", "vkCreateImageView", NAME_OF(MEMORY_EXPORT),
        NAME_OF(MEMORY_IMPORT), "glTexStorageMem2DEXT", "vkCreateSemaphore", NAME_OF(SEMAPHORE_EXPORT),
        NAME_OF(SEMAPHORE_IMPORT)};
    for (const char* step : steps)
    {
        auto device = MakeSharingDevice();
        CHECK(device != nullptr);
        Faults() = {};
        Faults().Name = step;
        SwapVulkan(device->Vk);
        {
            SwapGL swap;
            auto sharing = VulkanSharing::New(*device);
            CHECK_EQ(!std::strncmp(step, "no ", 3), !sharing);
            CHECK(!sharing || !sharing->CreateImage(256, 192));
        }
        std::printf("shared images: with %s: \"%s\", kind %d\n", step, device->GetErrorPlace(), (int)device->GetError());
        CHECK(device->HasFailed() && device->CanDestroy());
        CHECK(NothingLeft());
        CHECK_EQ(0, (int)glGetError());
        CHECK_EQ(0, (int)device->ValidationErrors);
        Faults().Name.clear();
    }
}

// through the core's own calls, as a missing one doesn't show in the pictures on a GPU that runs Vulkan's work first
TEST(VulkanShared, OpenGLWaitsOnceForEachRender)
{
    Handoff handoff;
    CHECK(handoff.Create() && handoff.Resize(256, 192));
    const int before = Faults().Waits;
    int renders = 0;
    for (int frame = 0; frame < 6; frame++)
    {
        const int i = frame & 1;
        CHECK(handoff.Render(i, frame));
        CHECK_EQ(before + renders, Faults().Waits);
        // the second Blit shows the same render
        CHECK(handoff.Blit(i) && handoff.Blit(i));
        CHECK_EQ(before + ++renders, Faults().Waits);
        CHECK_EQ((int)handoff.Images[i]->Texture, (int)Faults().WaitedTexture);
    }
    // the next render has OpenGL use up the signal of one that no Blit bound
    CHECK(handoff.Render(0, 6) && handoff.Render(0, 7));
    CHECK_EQ(before + ++renders, Faults().Waits);
    CHECK(handoff.Blit(0) && handoff.Shows(7));
    CHECK_EQ(before + ++renders, Faults().Waits);
    CHECK(handoff.Render(1, 8) && handoff.WaitVulkan());
    handoff.Device->Fail(VulkanError::DeviceLost, "a test's failure");
    CHECK(!handoff.Images[1]->BindForGL());
    CHECK_EQ(before + renders, Faults().Waits);
}

#ifndef _WIN32
// The import closes the descriptors, so an image that did it too would close files that got their numbers since.
TEST(VulkanShared, ImagesLeaveOthersDescriptorsOpen)
{
    auto device = MakeSharingDevice();
    CHECK(device != nullptr);
    Faults() = {};
    SwapVulkan(device->Vk);
    auto sharing = VulkanSharing::New(*device);
    CHECK(sharing != nullptr);
    // before the image, or it would take the number itself
    const int file = open("/dev/null", O_RDONLY | O_CLOEXEC);
    auto image = sharing->CreateImage(256, 192);
    CHECK(image != nullptr);
    std::vector<int> taken;
    for (const int handle : Faults().Handles)
    {
        // open again means the driver has it
        if (!IsOpen(handle) && dup2(file, handle) == handle)
            taken.push_back(handle);
    }
    CHECK(!taken.empty());
    image.reset();
    int closed = 0;
    for (const int handle : taken)
        closed += close(handle) != 0;
    close(file);
    CHECK_EQ(0, closed);
}
#endif

TEST(VulkanShared, NothingWaitsAfterAFailure)
{
    Handoff handoff;
    CHECK(handoff.Create() && handoff.Resize(256, 192));
    CHECK(handoff.Render(0, 1) && handoff.Blit(0) && handoff.Shows(1));
    CHECK(handoff.Render(1, 2) && handoff.WaitVulkan());
    handoff.Device->Fail(VulkanError::DeviceLost, "a test's failure");
    VkSemaphore wait, signal;
    CHECK(!handoff.Images[1]->BeforeSubmit(wait, signal));
    CHECK(wait == VK_NULL_HANDLE && signal == VK_NULL_HANDLE);
    CHECK(!handoff.Images[1]->AfterSubmit());
    CHECK(!handoff.Images[0]->BindForGL());
    GLint bound = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    CHECK_EQ((int)handoff.Images[0]->Texture, bound);
    CHECK(!handoff.Images[0]->EndGLUse());
    CHECK(!handoff.Sharing->CreateImage(256, 192));
}

// one timeout, as after the PC slept, isn't a failure
TEST(VulkanShared, WaitsAgainAfterATimeout)
{
    auto device = MakeSharingDevice();
    CHECK(device != nullptr);
    Faults() = {};
    SwapGL swap;
    auto sharing = VulkanSharing::New(*device);
    CHECK(sharing != nullptr);
    auto image = sharing->CreateImage(256, 192);
    CHECK(image != nullptr);
    CHECK(image->BindForGL() && image->EndGLUse());
    Faults().Name = "glClientWaitSync once";
    VkSemaphore wait, signal;
    CHECK(image->BeforeSubmit(wait, signal));
    CHECK(Faults().Name.empty() && !device->HasFailed());
}

// OpenGL never answers: the wait ends, and nothing it may still use is destroyed, which leaks in this test alone.
TEST(VulkanShared, TimeoutLeavesEverything)
{
    for (const char* step : {"glClientWaitSync", "glFenceSync"})
    {
        auto device = MakeSharingDevice();
        CHECK(device != nullptr);
        Faults() = {};
        SwapVulkan(device->Vk);
        {
            SwapGL swap;
            auto sharing = VulkanSharing::New(*device);
            CHECK(sharing != nullptr);
            auto image = sharing->CreateImage(256, 192);
            CHECK(image != nullptr);
            CHECK(image->BindForGL());
            Faults().Name = step;
            VkSemaphore wait, signal;
            CHECK(!image->BeforeSubmit(wait, signal));
            CHECK_EQ((int)VulkanError::Timeout, (int)device->GetError());
        }
        CHECK(!device->CanDestroy());
        for (const char* kind : {"image", "memory", "view", "semaphore", "texture", "GL memory", "GL semaphore"})
            CHECK_EQ(1, Faults().Live[kind]);
        Faults().Name.clear();
    }
}

}

// for the core's GL extension functions, with a context current
void* PcGl_GetProcAddress(const char* name)
{
    using namespace Tests;
    void* real = SDL_GL_GetProcAddress(name);
    Faults().RealGL[name] = real;
    if (Fails(std::string("no ") + name))
        return nullptr;
    if (real && !std::strcmp(name, NAME_OF(MEMORY_IMPORT)))
        return (void*)Fake_ImportMemory;
    if (real && !std::strcmp(name, NAME_OF(SEMAPHORE_IMPORT)))
        return (void*)Fake_ImportSemaphore;
#define X(function) \
    if (real && !std::strcmp(name, #function)) \
        return (void*)Fake_##function;
    X(glTexStorageMem2DEXT)
    X(glCreateMemoryObjectsEXT) X(glDeleteMemoryObjectsEXT) X(glGenSemaphoresEXT) X(glDeleteSemaphoresEXT)
    X(glWaitSemaphoreEXT)
#undef X
    return real;
}
