// The core's images shared between Vulkan and OpenGL, in a hidden window's context
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <map>

#include "GpuTest.h"
#include "VulkanShared.h"
#include <vulkan/vulkan_win32.h>

using namespace melonDS;

namespace Tests
{

namespace
{

// ---- failures on demand: the function Name says fails, the others go through and are counted

struct FaultState
{
    std::string Name;
    // made and not destroyed yet, by kind
    std::map<std::string, int> Live;
    // every handle Vulkan exported
    std::vector<HANDLE> Handles;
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
VkResult ExportHandle(const char* name, VkDevice device, const Info* info, HANDLE* handle)
{
    if (Fails(name))
        return FailWithGarbage(handle);
    const VkResult result = ((Get)Faults().Real.vkGetDeviceProcAddr(device, name))(device, info, handle);
    if (result == VK_SUCCESS)
        Faults().Handles.push_back(*handle);
    return result;
}

VkResult VKAPI_CALL Fake_vkGetMemoryWin32HandleKHR(VkDevice device, const VkMemoryGetWin32HandleInfoKHR* info, HANDLE* handle)
{
    return ExportHandle<PFN_vkGetMemoryWin32HandleKHR>("vkGetMemoryWin32HandleKHR", device, info, handle);
}

VkResult VKAPI_CALL Fake_vkGetSemaphoreWin32HandleKHR(VkDevice device, const VkSemaphoreGetWin32HandleInfoKHR* info, HANDLE* handle)
{
    return ExportHandle<PFN_vkGetSemaphoreWin32HandleKHR>("vkGetSemaphoreWin32HandleKHR", device, info, handle);
}

PFN_vkVoidFunction VKAPI_CALL Fake_vkGetDeviceProcAddr(VkDevice device, const char* name)
{
    if (Fails(std::string("no ") + name))
        return nullptr;
    if (!std::strcmp(name, "vkGetMemoryWin32HandleKHR"))
        return (PFN_vkVoidFunction)Fake_vkGetMemoryWin32HandleKHR;
    if (!std::strcmp(name, "vkGetSemaphoreWin32HandleKHR"))
        return (PFN_vkVoidFunction)Fake_vkGetSemaphoreWin32HandleKHR;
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

void GL_APIENTRY Fake_glImportMemoryWin32HandleEXT(GLuint memory, GLuint64 size, GLenum type, void* handle)
{
    CallGL<PFNGLIMPORTMEMORYWIN32HANDLEEXTPROC>("glImportMemoryWin32HandleEXT", memory, size, type, handle);
}

void GL_APIENTRY Fake_glTexStorageMem2DEXT(GLenum target, GLsizei levels, GLenum format, GLsizei width, GLsizei height, GLuint memory,
    GLuint64 offset)
{
    CallGL<PFNGLTEXSTORAGEMEM2DEXTPROC>("glTexStorageMem2DEXT", target, levels, format, width, height, memory, offset);
}

void GL_APIENTRY Fake_glImportSemaphoreWin32HandleEXT(GLuint semaphore, GLenum type, void* handle)
{
    CallGL<PFNGLIMPORTSEMAPHOREWIN32HANDLEEXTPROC>("glImportSemaphoreWin32HandleEXT", semaphore, type, handle);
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
            return Fails("glClientWaitSync") ? (GLenum)GL_TIMEOUT_EXPIRED : ClientWaitSync(sync, flags, ns);
        };
        pcgl_glGetStringi = [](GLenum name, GLuint index) {
            const GLubyte* text = GetStringi(name, index);
            const bool hidden = Fails("no extension") && text && !std::strcmp((const char*)text, "GL_EXT_semaphore_win32");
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
    DWORD flags;
    for (HANDLE handle : Faults().Handles)
        nothing &= !GetHandleInformation(handle, &flags);
    return nothing;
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

bool MakeContext()
{
    if (std::getenv("MELONADE_VK_GPU"))
    {
        auto device = MakeTestDevice();
        if (!device)
            return false;
        WantedLuid = GetLuid(*device);
        if (!RedirectOpenGL())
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

// the process's one context, made by the first test and never destroyed
bool HasContext()
{
    static const bool made = MakeContext();
    return made;
}

std::unique_ptr<VulkanDevice> MakeSharingDevice()
{
    VulkanDeviceOptions options;
    options.Validation = true;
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

bool IsPattern(const u8* pixels, int width, int height, int frame)
{
    for (int y = 0; y < height; y++)
    {
        const int band = y * kBands / height;
        // a band's first row is rounded down, so the row before the next band can already be in it
        const int next = band + 1 < kBands && y >= (band + 1) * height / kBands ? band + 1 : band;
        const Color want = PatternColor(frame, y - next * height / kBands < height / kBands / 2 ? next + 1 : 0);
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
        for (VkFence fence : Fences)
            vk.vkDestroyFence(Device->Device, fence, nullptr);
        vk.vkDestroyCommandPool(Device->Device, Pool, nullptr);
        Device->DestroyBuffer(LoadBuffer);
        Device->DestroyBuffer(Readback);
        Device->DestroyImage(Native);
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

    // Draws frame's pattern into image i and reads it back at 256x192; without BeforeSubmit, AfterSubmit and semaphores when synced is false.
    bool Render(int i, int frame, bool synced = true)
    {
        const VulkanApi& vk = Device->Vk;
        VkSemaphore wait = VK_NULL_HANDLE, signal = VK_NULL_HANDLE;
        if (!WaitVulkan() || (synced && !Images[i]->BeforeSubmit(wait, signal)))
            return false;
        const VkCommandBuffer cmd = Commands[i];
        const VkCommandBufferBeginInfo begin {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        if (!Device->Check(vk.vkBeginCommandBuffer(cmd, &begin), "test begin"))
            return false;
        Images[i]->RecordAcquire(cmd);
        RecordPattern(cmd, i, frame);
        RecordReadback(cmd, Images[i]->Image);
        Images[i]->RecordRelease(cmd);

        const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        const VkSubmitInfo submit {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, wait != VK_NULL_HANDLE, &wait, &stage, 1, &cmd,
            signal != VK_NULL_HANDLE, &signal};
        if (!Device->Check(vk.vkEndCommandBuffer(cmd), "test end") || !SubmitLoad()
            || !Device->Check(vk.vkQueueSubmit(Device->Queue, 1, &submit, Fences[i]), "test submit"))
            return false;
        Pending[i] = true;
        LastRender = frame;
        return !synced || Images[i]->AfterSubmit();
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

    // Whether the last render's readback shows it.
    bool ReadBack()
    {
        return WaitVulkan() && Device->InvalidateBuffer(Readback) && IsPattern((const u8*)Readback.Mapped, 256, 192, LastRender);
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
        for (int i = 0; i < 2; i++)
        {
            if (!Pending[i])
                continue;
            if (!Device->WaitFence(Fences[i], "test fence")
                || !Device->Check(Device->Vk.vkResetFences(Device->Device, 1, &Fences[i]), "test reset"))
                return false;
            Pending[i] = false;
        }
        return true;
    }

    std::unique_ptr<VulkanDevice> Device;
    std::unique_ptr<VulkanSharing> Sharing;
    std::unique_ptr<VulkanSharedImage> Images[2];
    int VulkanFills = 0, GLDraws = 0;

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
            || !Device->Check(vk.vkCreateFence(Device->Device, &fence, nullptr, &Fences[0]), "test fence")
            || !Device->Check(vk.vkCreateFence(Device->Device, &fence, nullptr, &Fences[1]), "test fence"))
            return false;
        const VkCommandBufferAllocateInfo commands {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, Pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 3};
        ClearAttachments = (PFN_vkCmdClearAttachments)vk.vkGetDeviceProcAddr(Device->Device, "vkCmdClearAttachments");
        FillBuffer = (PFN_vkCmdFillBuffer)vk.vkGetDeviceProcAddr(Device->Device, "vkCmdFillBuffer");
        const auto kind = VulkanDevice::BufferKind::Readback;
        // sampled only because CreateImage makes a view
        const VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        return ClearAttachments && FillBuffer
            && Device->Check(vk.vkAllocateCommandBuffers(Device->Device, &commands, Commands), "test commands")
            && Device->CreateBuffer(LoadBuffer, 64 << 20, VK_BUFFER_USAGE_TRANSFER_DST_BIT, kind)
            && Device->CreateBuffer(Readback, 256 * 192 * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, kind)
            && Device->CreateImage(Native, 256, 192, kVkColorFormat, usage, VK_IMAGE_ASPECT_COLOR_BIT)
            && RecordLoad(Commands[2]);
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

    void Barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags srcAccess, VkAccessFlags dstAccess,
        VkPipelineStageFlags src, VkPipelineStageFlags dst)
    {
        const VkImageMemoryBarrier barrier {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, srcAccess, dstAccess, from, to,
            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        Device->Vk.vkCmdPipelineBarrier(cmd, src, dst, 0, 0, nullptr, 0, nullptr, 1, &barrier);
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
        const VkSubmitInfo submit {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &Commands[2]};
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

    // as display capture's: color is in COLOR_ATTACHMENT_OPTIMAL before and after
    void RecordReadback(VkCommandBuffer cmd, VkImage color)
    {
        const VulkanApi& vk = Device->Vk;
        const VkPipelineStageFlags transfer = VK_PIPELINE_STAGE_TRANSFER_BIT, output = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        const VkImageLayout attachment = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        const VkImageLayout source = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        const VkImageSubresourceLayers layer {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        Barrier(cmd, color, attachment, source, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, output, transfer);
        Barrier(cmd, Native.Image, VK_IMAGE_LAYOUT_UNDEFINED, target, 0, VK_ACCESS_TRANSFER_WRITE_BIT, transfer, transfer);
        const VkImageBlit blit {layer, {{0, 0, 0}, {Width, Height, 1}}, layer, {{0, 0, 0}, {256, 192, 1}}};
        vk.vkCmdBlitImage(cmd, color, source, Native.Image, target, 1, &blit, VK_FILTER_NEAREST);
        Barrier(cmd, Native.Image, target, source, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, transfer, transfer);
        const VkBufferImageCopy copy {0, 0, 0, layer, {0, 0, 0}, {256, 192, 1}};
        vk.vkCmdCopyImageToBuffer(cmd, Native.Image, source, Readback.Buffer, 1, &copy);
        const VkMemoryBarrier host {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
        vk.vkCmdPipelineBarrier(cmd, transfer, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
        Barrier(cmd, color, source, attachment, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, transfer, output);
    }

    PFN_vkCmdClearAttachments ClearAttachments = nullptr;
    PFN_vkCmdFillBuffer FillBuffer = nullptr;
    VkRenderPass Pass = VK_NULL_HANDLE;
    VkCommandPool Pool = VK_NULL_HANDLE;
    // one for each image, and the load
    VkCommandBuffer Commands[3] {};
    VkFence Fences[2] {};
    VkFramebuffer Framebuffers[2] {};
    bool Pending[2] {};
    VulkanBuffer LoadBuffer, Readback;
    VulkanImage Native;
    GLuint Output = 0, OutputTexture = 0, Sample = 0, Load = 0;
    int Width = 0, Height = 0, LastRender = 0;
    std::vector<u8> Pixels;
};

int OpenHandles()
{
    DWORD count = 0;
    GetProcessHandleCount(GetCurrentProcess(), &count);
    return (int)count;
}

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
    const LUID luid = GetLuid(*device);
    CHECK(!std::getenv("MELONADE_VK_GPU") || !std::memcmp(&luid, &WantedLuid, sizeof(luid)));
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
            CHECK(handoff.ReadBack());
        }
    }
    // an odd size, as a wide view can have
    CHECK(handoff.Resize(1371, 577));
    CHECK(handoff.Render(0, 5) && handoff.Blit(0) && handoff.Shows(5));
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
    CHECK(noSemaphore >= 10);
    CHECK(noFence >= 10);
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

TEST(VulkanShared, CreateAndDestroyLeavesNoHandles)
{
    Handoff handoff;
    CHECK(handoff.Create());
    int warm = 0;
    for (int round = 1; round <= 200; round++)
    {
        CHECK(handoff.Resize(1024, 768));
        CHECK(round % 2 || (handoff.Render(0, round) && handoff.Blit(0) && handoff.Shows(round)));
        if (round == 50)
            warm = OpenHandles();
    }
    const int end = OpenHandles();
    std::printf("shared images: %d handles after 50 rounds, %d after 200\n", warm, end);
    // a leak of one handle a round would be 150
    CHECK(end <= warm + 8);
    CHECK_EQ(0, (int)handoff.Device->ValidationErrors);
}

TEST(VulkanShared, FailureAtEachStepLeavesNothing)
{
    const char* const steps[] = {"no vkGetMemoryWin32HandleKHR", "no vkGetSemaphoreWin32HandleKHR", "no glWaitSemaphoreEXT", "no extension",
        "vkCreateImage", "vkGetImageMemoryRequirements", "vkAllocateMemory", "vkBindImageMemory", "vkCreateImageView", "vkGetMemoryWin32HandleKHR",
        "glImportMemoryWin32HandleEXT", "glTexStorageMem2DEXT", "vkCreateSemaphore", "vkGetSemaphoreWin32HandleKHR",
        "glImportSemaphoreWin32HandleEXT"};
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
#define X(function) \
    if (real && !std::strcmp(name, #function)) \
        return (void*)Fake_##function;
    X(glImportMemoryWin32HandleEXT) X(glTexStorageMem2DEXT) X(glImportSemaphoreWin32HandleEXT)
    X(glCreateMemoryObjectsEXT) X(glDeleteMemoryObjectsEXT) X(glGenSemaphoresEXT) X(glDeleteSemaphoresEXT)
#undef X
    return real;
}
