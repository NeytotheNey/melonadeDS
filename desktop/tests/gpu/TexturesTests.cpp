// The core's VulkanTextures and VulkanReadback on a real GPU
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "GpuTest.h"
#include "GPU3D_Vulkan_Readback.h"
#include "shaders_vk/Quad.vert.h"

namespace Tests
{

namespace
{

using namespace melonDS;

/* Fragment shader of the texture tests, for a 1024 x 560 target: a texel of both images as the shaders of the scene fetch it.
    layout(set = 0, binding = 1) uniform usampler2D TexMem;
    layout(set = 0, binding = 2) uniform sampler2D TexPalMem;
    layout(location = 0) out uvec4 oValue;
    ivec2 coord = ivec2(gl_FragCoord.xy);
    oValue = coord.y < 512 ? texelFetch(TexMem, coord, 0) : floatBitsToUint(texelFetch(TexPalMem, coord - ivec2(0, 512), 0));
*/
constexpr u32 kReadTexturesFrag[] = {
    0x07230203, 0x00010300, 0x000d000a, 0x00000039, 0x00000000, 0x00020011, 0x00000001, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
    0x00000000, 0x0003000e, 0x00000000, 0x00000001, 0x0007000f, 0x00000004, 0x00000004, 0x6e69616d, 0x00000000, 0x0000000d, 0x00000015, 0x00030010,
    0x00000004, 0x00000007, 0x00040047, 0x0000000d, 0x0000000b, 0x0000000f, 0x00040047, 0x00000015, 0x0000001e, 0x00000000, 0x00040047, 0x00000024,
    0x00000022, 0x00000000, 0x00040047, 0x00000024, 0x00000021, 0x00000001, 0x00040047, 0x0000002e, 0x00000022, 0x00000000, 0x00040047, 0x0000002e,
    0x00000021, 0x00000002, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00040015, 0x00000006, 0x00000020, 0x00000001, 0x00040017,
    0x00000007, 0x00000006, 0x00000002, 0x00030016, 0x0000000a, 0x00000020, 0x00040017, 0x0000000b, 0x0000000a, 0x00000004, 0x00040020, 0x0000000c,
    0x00000001, 0x0000000b, 0x0004003b, 0x0000000c, 0x0000000d, 0x00000001, 0x00040017, 0x0000000e, 0x0000000a, 0x00000002, 0x00040015, 0x00000012,
    0x00000020, 0x00000000, 0x00040017, 0x00000013, 0x00000012, 0x00000004, 0x00040020, 0x00000014, 0x00000003, 0x00000013, 0x0004003b, 0x00000014,
    0x00000015, 0x00000003, 0x0004002b, 0x00000006, 0x0000001a, 0x00000200, 0x00020014, 0x0000001b, 0x00090019, 0x00000021, 0x00000012, 0x00000001,
    0x00000000, 0x00000000, 0x00000000, 0x00000001, 0x00000000, 0x0003001b, 0x00000022, 0x00000021, 0x00040020, 0x00000023, 0x00000000, 0x00000022,
    0x0004003b, 0x00000023, 0x00000024, 0x00000000, 0x0004002b, 0x00000006, 0x00000027, 0x00000000, 0x00090019, 0x0000002b, 0x0000000a, 0x00000001,
    0x00000000, 0x00000000, 0x00000000, 0x00000001, 0x00000000, 0x0003001b, 0x0000002c, 0x0000002b, 0x00040020, 0x0000002d, 0x00000000, 0x0000002c,
    0x0004003b, 0x0000002d, 0x0000002e, 0x00000000, 0x0005002c, 0x00000007, 0x00000031, 0x00000027, 0x0000001a, 0x00050036, 0x00000002, 0x00000004,
    0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x0004003d, 0x0000000b, 0x0000000f, 0x0000000d, 0x0007004f, 0x0000000e, 0x00000010, 0x0000000f,
    0x0000000f, 0x00000000, 0x00000001, 0x0004006e, 0x00000007, 0x00000011, 0x00000010, 0x00050051, 0x00000006, 0x00000019, 0x00000011, 0x00000001,
    0x000500b1, 0x0000001b, 0x0000001c, 0x00000019, 0x0000001a, 0x000300f7, 0x00000020, 0x00000000, 0x000400fa, 0x0000001c, 0x0000001f, 0x0000002a,
    0x000200f8, 0x0000001f, 0x0004003d, 0x00000022, 0x00000025, 0x00000024, 0x00040064, 0x00000021, 0x00000028, 0x00000025, 0x0007005f, 0x00000013,
    0x00000029, 0x00000028, 0x00000011, 0x00000002, 0x00000027, 0x000200f9, 0x00000020, 0x000200f8, 0x0000002a, 0x0004003d, 0x0000002c, 0x0000002f,
    0x0000002e, 0x00050082, 0x00000007, 0x00000032, 0x00000011, 0x00000031, 0x00040064, 0x0000002b, 0x00000033, 0x0000002f, 0x0007005f, 0x0000000b,
    0x00000034, 0x00000033, 0x00000032, 0x00000002, 0x00000027, 0x0004007c, 0x00000013, 0x00000035, 0x00000034, 0x000200f9, 0x00000020, 0x000200f8,
    0x00000020, 0x000700f5, 0x00000013, 0x00000038, 0x00000029, 0x0000001f, 0x00000035, 0x0000002a, 0x0003003e, 0x00000015, 0x00000038, 0x000100fd,
    0x00010038,
};

/* Fragment shader of the upscaled textures' test: a texel of their image.
    layout(set = 0, binding = 6) uniform usampler2D TexUpscaled;
    layout(location = 0) out uvec4 oValue;
    oValue = texelFetch(TexUpscaled, ivec2(gl_FragCoord.xy), 0);
*/
constexpr u32 kReadUpscaledFrag[] = {
    0x07230203, 0x00010300, 0x000d000a, 0x0000001c, 0x00000000, 0x00020011, 0x00000001, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
    0x00000000, 0x0003000e, 0x00000000, 0x00000001, 0x0007000f, 0x00000004, 0x00000004, 0x6e69616d, 0x00000000, 0x00000009, 0x00000012, 0x00030010,
    0x00000004, 0x00000007, 0x00040047, 0x00000009, 0x0000001e, 0x00000000, 0x00040047, 0x0000000d, 0x00000022, 0x00000000, 0x00040047, 0x0000000d,
    0x00000021, 0x00000006, 0x00040047, 0x00000012, 0x0000000b, 0x0000000f, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00040015,
    0x00000006, 0x00000020, 0x00000000, 0x00040017, 0x00000007, 0x00000006, 0x00000004, 0x00040020, 0x00000008, 0x00000003, 0x00000007, 0x0004003b,
    0x00000008, 0x00000009, 0x00000003, 0x00090019, 0x0000000a, 0x00000006, 0x00000001, 0x00000000, 0x00000000, 0x00000000, 0x00000001, 0x00000000,
    0x0003001b, 0x0000000b, 0x0000000a, 0x00040020, 0x0000000c, 0x00000000, 0x0000000b, 0x0004003b, 0x0000000c, 0x0000000d, 0x00000000, 0x00030016,
    0x0000000f, 0x00000020, 0x00040017, 0x00000010, 0x0000000f, 0x00000004, 0x00040020, 0x00000011, 0x00000001, 0x00000010, 0x0004003b, 0x00000011,
    0x00000012, 0x00000001, 0x00040017, 0x00000013, 0x0000000f, 0x00000002, 0x00040015, 0x00000016, 0x00000020, 0x00000001, 0x00040017, 0x00000017,
    0x00000016, 0x00000002, 0x0004002b, 0x00000016, 0x00000019, 0x00000000, 0x00050036, 0x00000002, 0x00000004, 0x00000000, 0x00000003, 0x000200f8,
    0x00000005, 0x0004003d, 0x0000000b, 0x0000000e, 0x0000000d, 0x0004003d, 0x00000010, 0x00000014, 0x00000012, 0x0007004f, 0x00000013, 0x00000015,
    0x00000014, 0x00000014, 0x00000000, 0x00000001, 0x0004006e, 0x00000017, 0x00000018, 0x00000015, 0x00040064, 0x0000000a, 0x0000001a, 0x0000000e,
    0x0007005f, 0x00000007, 0x0000001b, 0x0000001a, 0x00000018, 0x00000002, 0x00000019, 0x0003003e, 0x00000009, 0x0000001b, 0x000100fd, 0x00010038,
};

/* Fragment shader of the readback tests: PatternAt of each pixel.
    layout(push_constant) uniform uPush { uint uSeed; };
    layout(location = 0) out vec4 oColor;
    uvec2 p = uvec2(gl_FragCoord.xy);
    uint id = ((p.x & 0x7FFu) | (p.y & 0xFFFu) << 11) ^ uSeed;
    uint low = p.x * 7u + p.y * 13u;
    oColor = unpackUnorm4x8((id & 0x3Fu) << 2 | (id & 0xFC0u) << 4 | (id & 0x3F000u) << 6 | (id & 0x7C0000u) << 9
        | (low & 3u) | (low & 0xCu) << 6 | (low & 0x30u) << 12 | (low & 7u) << 24);
*/
constexpr u32 kPatternFrag[] = {
    0x07230203, 0x00010300, 0x000d000a, 0x00000062, 0x00000000, 0x00020011, 0x00000001, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
    0x00000000, 0x0003000e, 0x00000000, 0x00000001, 0x0007000f, 0x00000004, 0x00000004, 0x6e69616d, 0x00000000, 0x0000000d, 0x00000035, 0x00030010,
    0x00000004, 0x00000007, 0x00040047, 0x0000000d, 0x0000000b, 0x0000000f, 0x00050048, 0x00000022, 0x00000000, 0x00000023, 0x00000000, 0x00030047,
    0x00000022, 0x00000002, 0x00040047, 0x00000035, 0x0000001e, 0x00000000, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00040015,
    0x00000006, 0x00000020, 0x00000000, 0x00040017, 0x00000007, 0x00000006, 0x00000002, 0x00030016, 0x0000000a, 0x00000020, 0x00040017, 0x0000000b,
    0x0000000a, 0x00000004, 0x00040020, 0x0000000c, 0x00000001, 0x0000000b, 0x0004003b, 0x0000000c, 0x0000000d, 0x00000001, 0x00040017, 0x0000000e,
    0x0000000a, 0x00000002, 0x0004002b, 0x00000006, 0x00000017, 0x000007ff, 0x0004002b, 0x00000006, 0x0000001c, 0x00000fff, 0x00040015, 0x0000001e,
    0x00000020, 0x00000001, 0x0004002b, 0x0000001e, 0x0000001f, 0x0000000b, 0x0003001e, 0x00000022, 0x00000006, 0x00040020, 0x00000023, 0x00000009,
    0x00000022, 0x0004003b, 0x00000023, 0x00000024, 0x00000009, 0x0004002b, 0x0000001e, 0x00000025, 0x00000000, 0x00040020, 0x00000026, 0x00000009,
    0x00000006, 0x0004002b, 0x00000006, 0x0000002d, 0x00000007, 0x0004002b, 0x00000006, 0x00000031, 0x0000000d, 0x00040020, 0x00000034, 0x00000003,
    0x0000000b, 0x0004003b, 0x00000034, 0x00000035, 0x00000003, 0x0004002b, 0x00000006, 0x00000037, 0x0000003f, 0x0004002b, 0x0000001e, 0x00000039,
    0x00000002, 0x0004002b, 0x00000006, 0x0000003c, 0x00000fc0, 0x0004002b, 0x0000001e, 0x0000003e, 0x00000004, 0x0004002b, 0x00000006, 0x00000042,
    0x0003f000, 0x0004002b, 0x0000001e, 0x00000044, 0x00000006, 0x0004002b, 0x00000006, 0x00000048, 0x007c0000, 0x0004002b, 0x0000001e, 0x0000004a,
    0x00000009, 0x0004002b, 0x00000006, 0x0000004e, 0x00000003, 0x0004002b, 0x00000006, 0x00000052, 0x0000000c, 0x0004002b, 0x00000006, 0x00000057,
    0x00000030, 0x0004002b, 0x0000001e, 0x00000059, 0x0000000c, 0x0004002b, 0x0000001e, 0x0000005e, 0x00000018, 0x00050036, 0x00000002, 0x00000004,
    0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x0004003d, 0x0000000b, 0x0000000f, 0x0000000d, 0x0007004f, 0x0000000e, 0x00000010, 0x0000000f,
    0x0000000f, 0x00000000, 0x00000001, 0x0004006d, 0x00000007, 0x00000011, 0x00000010, 0x00050051, 0x00000006, 0x00000016, 0x00000011, 0x00000000,
    0x000500c7, 0x00000006, 0x00000018, 0x00000016, 0x00000017, 0x00050051, 0x00000006, 0x0000001b, 0x00000011, 0x00000001, 0x000500c7, 0x00000006,
    0x0000001d, 0x0000001b, 0x0000001c, 0x000500c4, 0x00000006, 0x00000020, 0x0000001d, 0x0000001f, 0x000500c5, 0x00000006, 0x00000021, 0x00000018,
    0x00000020, 0x00050041, 0x00000026, 0x00000027, 0x00000024, 0x00000025, 0x0004003d, 0x00000006, 0x00000028, 0x00000027, 0x000500c6, 0x00000006,
    0x00000029, 0x00000021, 0x00000028, 0x00050084, 0x00000006, 0x0000002e, 0x00000016, 0x0000002d, 0x00050084, 0x00000006, 0x00000032, 0x0000001b,
    0x00000031, 0x00050080, 0x00000006, 0x00000033, 0x0000002e, 0x00000032, 0x000500c7, 0x00000006, 0x00000038, 0x00000029, 0x00000037, 0x000500c4,
    0x00000006, 0x0000003a, 0x00000038, 0x00000039, 0x000500c7, 0x00000006, 0x0000003d, 0x00000029, 0x0000003c, 0x000500c4, 0x00000006, 0x0000003f,
    0x0000003d, 0x0000003e, 0x000500c5, 0x00000006, 0x00000040, 0x0000003a, 0x0000003f, 0x000500c7, 0x00000006, 0x00000043, 0x00000029, 0x00000042,
    0x000500c4, 0x00000006, 0x00000045, 0x00000043, 0x00000044, 0x000500c5, 0x00000006, 0x00000046, 0x00000040, 0x00000045, 0x000500c7, 0x00000006,
    0x00000049, 0x00000029, 0x00000048, 0x000500c4, 0x00000006, 0x0000004b, 0x00000049, 0x0000004a, 0x000500c5, 0x00000006, 0x0000004c, 0x00000046,
    0x0000004b, 0x000500c7, 0x00000006, 0x0000004f, 0x00000033, 0x0000004e, 0x000500c5, 0x00000006, 0x00000050, 0x0000004c, 0x0000004f, 0x000500c7,
    0x00000006, 0x00000053, 0x00000033, 0x00000052, 0x000500c4, 0x00000006, 0x00000054, 0x00000053, 0x00000044, 0x000500c5, 0x00000006, 0x00000055,
    0x00000050, 0x00000054, 0x000500c7, 0x00000006, 0x00000058, 0x00000033, 0x00000057, 0x000500c4, 0x00000006, 0x0000005a, 0x00000058, 0x00000059,
    0x000500c5, 0x00000006, 0x0000005b, 0x00000055, 0x0000005a, 0x000500c7, 0x00000006, 0x0000005d, 0x00000033, 0x0000002d, 0x000500c4, 0x00000006,
    0x0000005f, 0x0000005d, 0x0000005e, 0x000500c5, 0x00000006, 0x00000060, 0x0000005b, 0x0000005f, 0x0006000c, 0x0000000b, 0x00000061, 0x00000001,
    0x00000040, 0x00000060, 0x0003003e, 0x00000035, 0x00000061, 0x000100fd, 0x00010038,
};

struct Target
{
    VulkanImage Image;
    VkFramebuffer Framebuffer = VK_NULL_HANDLE;
};

// Draws a triangle over a whole target with the renderer's frames and layout, and a pass and a fragment shader of the test.
class Drawer
{
public:
    Drawer(VulkanDevice& device, const VulkanTextures& textures, const u32* shader, size_t shaderSize, VkFormat format)
        : Dev(device), Vk(device.Vk), Format(format)
    {
        Ok = Pipelines.Create(device, "") && Frames.Create(device, Pipelines, textures) && MakePass() && MakePipeline(shader, shaderSize);
    }

    ~Drawer()
    {
        if (!Frames.WaitAll() || !Dev.CanDestroy())
            return;
        Vk.vkDestroyPipeline(Dev.Device, Pipeline, nullptr);
        Vk.vkDestroyRenderPass(Dev.Device, Pass, nullptr);
    }

    Drawer(const Drawer&) = delete;
    Drawer& operator=(const Drawer&) = delete;

    bool MakeTarget(Target& target, u32 width, u32 height)
    {
        if (!Dev.CreateImage(target.Image, width, height, Format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                | (Format == kVkColorFormat ? VK_IMAGE_USAGE_SAMPLED_BIT : 0), VK_IMAGE_ASPECT_COLOR_BIT))
            return false;
        const VkFramebufferCreateInfo info {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, Pass, 1, &target.Image.View, width, height, 1};
        return Dev.Check(Vk.vkCreateFramebuffer(Dev.Device, &info, nullptr, &target.Framebuffer), "vkCreateFramebuffer");
    }

    void DestroyTarget(Target& target)
    {
        if (Dev.CanDestroy())
            Vk.vkDestroyFramebuffer(Dev.Device, target.Framebuffer, nullptr);
        Dev.DestroyImage(target.Image);
    }

    // leaves the target in COLOR_ATTACHMENT_OPTIMAL; repeats draw the same again, to keep the GPU busy
    void Draw(const VkFrame& frame, const Target& target, u32 seed, u32 repeats)
    {
        const u32 width = target.Image.Width, height = target.Image.Height;
        const VkRenderPassBeginInfo begin {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, Pass, target.Framebuffer, {{0, 0}, {width, height}}};
        const VkViewport viewport {0, 0, (float)width, (float)height, 0, 1};
        Vk.vkCmdBeginRenderPass(frame.Cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
        Vk.vkCmdBindPipeline(frame.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipeline);
        Vk.vkCmdBindDescriptorSets(frame.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipelines.Layout, VkSet_Scene, 1, &frame.Set, 0, nullptr);
        Vk.vkCmdPushConstants(frame.Cmd, Pipelines.Layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(seed), &seed);
        Vk.vkCmdSetViewport(frame.Cmd, 0, 1, &viewport);
        Vk.vkCmdSetScissor(frame.Cmd, 0, 1, &begin.renderArea);
        Vk.vkCmdDraw(frame.Cmd, 3, repeats, 0, 0);
        Vk.vkCmdEndRenderPass(frame.Cmd);
    }

    bool Submit(VkFrame& frame)
    {
        if (!Frames.Submit(frame, VK_NULL_HANDLE, VK_NULL_HANDLE))
            return false;
        const VkFrame& other = Frames.Frames[frame.Index ^ 1];
        Overlaps += other.Pending && Vk.vkGetFenceStatus(Dev.Device, other.Done) == VK_NOT_READY;
        return true;
    }

    bool Ok = false;
    VulkanPipelines Pipelines;
    VulkanFrames Frames;
    // submits made with the one before still running
    int Overlaps = 0;

private:
    bool MakePass()
    {
        const VkAttachmentDescription color {0, Format, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        const VkAttachmentReference reference {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        const VkSubpassDescription subpass {0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, nullptr, 1, &reference};
        constexpr VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        constexpr VkAccessFlags write = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        const VkSubpassDependency before {VK_SUBPASS_EXTERNAL, 0, stage | VK_PIPELINE_STAGE_TRANSFER_BIT, stage, write, write};
        const VkRenderPassCreateInfo info {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 1, &color, 1, &subpass, 1, &before};
        return Dev.Check(Vk.vkCreateRenderPass(Dev.Device, &info, nullptr, &Pass), "vkCreateRenderPass");
    }

    VkShaderModule MakeShader(const u32* code, size_t size)
    {
        const VkShaderModuleCreateInfo info {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, size, code};
        VkShaderModule shader = VK_NULL_HANDLE;
        return Dev.Check(Vk.vkCreateShaderModule(Dev.Device, &info, nullptr, &shader), "vkCreateShaderModule") ? shader : VK_NULL_HANDLE;
    }

    bool MakePipeline(const u32* shader, size_t shaderSize)
    {
        const VkShaderModule vertex = MakeShader(kQuadVert, sizeof(kQuadVert)), fragment = MakeShader(shader, shaderSize);
        const VkPipelineShaderStageCreateInfo stages[] {
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertex, "main"},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fragment, "main"}};
        const VkPipelineVertexInputStateCreateInfo input {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        const VkPipelineInputAssemblyStateCreateInfo assembly {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0,
            VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
        const VkPipelineViewportStateCreateInfo viewport {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1};
        VkPipelineRasterizationStateCreateInfo raster {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.lineWidth = 1;
        const VkPipelineMultisampleStateCreateInfo samples {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, nullptr, 0, VK_SAMPLE_COUNT_1_BIT};
        VkPipelineColorBlendAttachmentState channels {};
        channels.colorWriteMask = 0xF;
        const VkPipelineColorBlendStateCreateInfo blend {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, nullptr, 0, VK_FALSE,
            VK_LOGIC_OP_CLEAR, 1, &channels};
        const VkDynamicState dynamics[] {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        const VkPipelineDynamicStateCreateInfo dynamic {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynamics};
        const VkGraphicsPipelineCreateInfo info {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, nullptr, 0, 2, stages, &input, &assembly, nullptr,
            &viewport, &raster, &samples, nullptr, &blend, &dynamic, Pipelines.Layout, Pass};
        const bool ok = vertex && fragment
            && Dev.Check(Vk.vkCreateGraphicsPipelines(Dev.Device, VK_NULL_HANDLE, 1, &info, nullptr, &Pipeline), "vkCreateGraphicsPipelines");
        Vk.vkDestroyShaderModule(Dev.Device, vertex, nullptr);
        Vk.vkDestroyShaderModule(Dev.Device, fragment, nullptr);
        return ok;
    }

    VulkanDevice& Dev;
    const VulkanApi& Vk;
    const VkFormat Format;
    VkRenderPass Pass = VK_NULL_HANDLE;
    VkPipeline Pipeline = VK_NULL_HANDLE;
};

// ---- textures

constexpr u32 kTextureSize = 512 * 1024, kPaletteSize = 96 * 1024, kChunk = 512;
constexpr u32 kReadWidth = 1024, kReadHeight = 560;

// What the DS's texture memory holds, and what changed in it.
struct Memory
{
    std::vector<u8> Texture = std::vector<u8>(kTextureSize), Palette = std::vector<u8>(128 * 1024);
    VkTextureDirty Dirty;

    static void Fill(u8* chunk, u32 value)
    {
        for (u32 i = 0; i < kChunk; i += 4, value = value * 1664525 + 1013904223)
            memcpy(chunk + i, &value, 4);
    }

    void ChangeTexture(u32 chunk, u32 value)
    {
        Fill(&Texture[chunk * kChunk], value);
        Dirty.Texture[chunk] = true;
        Dirty.TextureChanged = true;
    }

    void ChangePalette(u32 chunk, u32 value)
    {
        Fill(&Palette[chunk * kChunk], value);
        Dirty.Palette[chunk] = true;
        Dirty.PaletteChanged = true;
    }

    // One of the ways a game changes its memory, from nothing to all of it.
    void Change(u32 kind, std::mt19937& random)
    {
        constexpr u32 textureChunks = kTextureSize / kChunk, paletteChunks = kPaletteSize / kChunk;
        // chunks first up to end, every step
        u32 texture[3] {0, textureChunks, 1}, palette[3] {0, paletteChunks, 1};
        switch (kind)
        {
        case 0:
            return;
        case 1:
            ChangeTexture(random() % textureChunks, random());
            return;
        case 2:
            ChangePalette(random() % paletteChunks, random());
            return;
        case 3:
            for (u32 i = 0; i < 60; i++)
                ChangeTexture(random() % textureChunks, random());
            for (u32 i = 0; i < 20; i++)
                ChangePalette(random() % paletteChunks, random());
            return;
        case 4:
            // a chunk in every second row, the most runs there can be
            texture[0] = random() % 4, texture[2] = 4;
            palette[0] = random() % 8, palette[2] = 8;
            break;
        case 5:
            texture[0] = random() % textureChunks;
            texture[1] = std::min(texture[0] + (u32)random() % 300, textureChunks);
            palette[1] = 0;
            break;
        default:
            break;
        }
        for (u32 i = texture[0]; i < texture[1]; i += texture[2])
            ChangeTexture(i, random());
        for (u32 i = palette[0]; i < palette[1]; i += palette[2])
            ChangePalette(i, random());
    }
};

// A draw of the texture tests, which reads their images, and the target into a buffer.
void RecordRead(const VulkanDevice& device, Drawer& drawer, const VkFrame& frame, const Target& target, const VulkanBuffer& result, u32 repeats)
{
    drawer.Draw(frame, target, 0, repeats);
    const VkImageMemoryBarrier drawn {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED,
        VK_QUEUE_FAMILY_IGNORED, target.Image.Image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    device.Vk.vkCmdPipelineBarrier(frame.Cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
        nullptr, 1, &drawn);
    const VkBufferImageCopy copy {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {kReadWidth, kReadHeight, 1}};
    device.Vk.vkCmdCopyImageToBuffer(frame.Cmd, target.Image.Image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, result.Buffer, 1, &copy);
    const VkMemoryBarrier toCpu {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
    device.Vk.vkCmdPipelineBarrier(frame.Cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &toCpu, 0, nullptr, 0, nullptr);
}

void RecordTextures(const VulkanDevice& device, VulkanTextures& textures, Drawer& drawer, const VkFrame& frame, const Target& target,
                    const VulkanBuffer& result, const Memory& memory, u32 repeats)
{
    textures.Upload(frame.Cmd, frame.Index, memory.Texture.data(), memory.Palette.data(), memory.Dirty);
    RecordRead(device, drawer, frame, target, result, repeats);
}

// The texels that differ from the memory; worst becomes the most a palette color is off its v / 31, which NVIDIA rounds to 8 bits, as in OpenGL.
int CountWrong(const VulkanBuffer& result, const Memory& memory, float& worst)
{
    const u32* texels = (const u32*)result.Mapped;
    int wrong = 0;
    for (u32 i = 0; i < kTextureSize; i++)
        wrong += texels[i * 4] != memory.Texture[i];
    const float* colors = (const float*)result.Mapped + kTextureSize * 4;
    for (u32 i = 0; i < kPaletteSize / 2; i++)
    {
        const u32 word = memory.Palette[i * 2] | memory.Palette[i * 2 + 1] << 8;
        for (int c = 0; c < 3; c++)
        {
            const float off = std::fabs(colors[i * 4 + c] - (word >> 5 * c & 0x1F) / 31.0f);
            worst = std::max(worst, off);
            wrong += !(off < 1 / 255.0f);
        }
        wrong += colors[i * 4 + 3] != word >> 15;
    }
    return wrong;
}

// ---- readback

// A pixel of kPatternFrag's picture: its place in the bits a DS color keeps, and noise in the others.
u32 PatternAt(u32 x, u32 y, u32 seed)
{
    const u32 id = ((x & 0x7FF) | (y & 0xFFF) << 11) ^ seed;
    const u32 low = x * 7 + y * 13;
    return (id & 0x3F) << 2 | (id & 0xFC0) << 4 | (id & 0x3F000) << 6 | (id & 0x7C0000) << 9
        | (low & 3) | (low & 0xC) << 6 | (low & 0x30) << 12 | (low & 7) << 24;
}

// Renderer3D::GetLine's pixel for a stored one of B, G, R, A: 6 bits a color and 5 of alpha, red lowest.
u32 LinePixel(u32 stored)
{
    const u32 blue = (stored & 0xFF) >> 2, green = (stored >> 8 & 0xFF) >> 2, red = (stored >> 16 & 0xFF) >> 2;
    return red | green << 8 | blue << 16 | stored >> 27 << 24;
}

struct View
{
    int Width, Margin, ShiftX, ShiftY;

    [[nodiscard]] int Left() const { return (Width - 256) / 2 + ShiftX; }
    [[nodiscard]] int Top() const { return Margin + ShiftY; }
};

// The pixels that aren't the texel at offset texel of their DS pixel.
int CountWrong(VulkanReadback& readback, const View& view, int scale, VkOffset2D texel, u32 seed)
{
    int wrong = 0;
    for (int line = 0; line < 192; line++)
    {
        const u32* pixels = readback.GetLine(line);
        for (int x = 0; x < 256; x++)
            wrong += pixels[x] != LinePixel(PatternAt((view.Left() + x) * scale + texel.x, (view.Top() + line) * scale + texel.y, seed));
    }
    return wrong;
}

// ---- failures

// the allocation that fails, and the ones that worked less the ones freed
int AllocationsLeft, Allocated;
PFN_vkAllocateMemory RealAllocate;
PFN_vkFreeMemory RealFree;

VKAPI_ATTR VkResult VKAPI_CALL FailingAllocate(VkDevice device, const VkMemoryAllocateInfo* info, const VkAllocationCallbacks* callbacks,
                                               VkDeviceMemory* memory)
{
    if (AllocationsLeft-- == 0)
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    Allocated++;
    return RealAllocate(device, info, callbacks, memory);
}

VKAPI_ATTR void VKAPI_CALL CountingFree(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks* callbacks)
{
    Allocated--;
    RealFree(device, memory, callbacks);
}

VKAPI_ATTR VkResult VKAPI_CALL LostWait(VkDevice, u32, const VkFence*, VkBool32, u64)
{
    return VK_ERROR_DEVICE_LOST;
}

VKAPI_ATTR VkResult VKAPI_CALL LostSubmit(VkQueue, u32, const VkSubmitInfo*, VkFence)
{
    return VK_ERROR_DEVICE_LOST;
}

// Whether a part's Create fails cleanly at its nth allocation.
template <class Part>
bool FailsCleanly(int nth)
{
    const auto device = MakeTestDevice();
    if (!device)
        return false;
    RealAllocate = device->Vk.vkAllocateMemory;
    RealFree = device->Vk.vkFreeMemory;
    device->Vk.vkAllocateMemory = FailingAllocate;
    device->Vk.vkFreeMemory = CountingFree;
    AllocationsLeft = nth;
    Allocated = 0;
    Part part;
    const bool failed = !part.Create(*device) && device->GetError() == VulkanError::OutOfMemory && Allocated == nth;
    part.Destroy();
    part.Destroy();
    return failed && !Allocated && !device->ValidationErrors;
}

}

TEST(VulkanTextures, KeepTheMemoryOfEachFrameInFlight)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    {
        VulkanTextures textures;
        CHECK(textures.Create(*device));
        Drawer drawer(*device, textures, kReadTexturesFrag, sizeof(kReadTexturesFrag), VK_FORMAT_R32G32B32A32_UINT);
        CHECK(drawer.Ok);
        Target targets[kVkFrames];
        VulkanBuffer results[kVkFrames];
        for (u32 i = 0; i < kVkFrames; i++)
        {
            CHECK(drawer.MakeTarget(targets[i], kReadWidth, kReadHeight));
            CHECK(device->CreateBuffer(results[i], kReadWidth * kReadHeight * 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Readback));
        }

        std::mt19937 random(1);
        Memory memory, expected[kVkFrames];
        float worst = 0;
        constexpr u32 frames = 210;
        // doubled until a frame is still drawing when the next is submitted
        u32 repeats = 16;
        for (u32 n = 0; n < frames + kVkFrames; n++)
        {
            VkFrame* frame = drawer.Frames.Begin();
            CHECK(frame);
            const u32 i = frame->Index;
            if (n >= kVkFrames)
            {
                CHECK(device->InvalidateBuffer(results[i]));
                CHECK_EQ(0, CountWrong(results[i], expected[i], worst));
            }
            // the last two rounds only check
            if (n < frames)
            {
                memory.Dirty = {};
                memory.Change(n ? random() % 7 : 6, random);
                expected[i] = memory;
                RecordTextures(*device, textures, drawer, *frame, targets[i], results[i], memory, repeats);
            }
            const int overlaps = drawer.Overlaps;
            CHECK(drawer.Submit(*frame));
            if (n && drawer.Overlaps == overlaps && repeats < 2048)
                repeats *= 2;
        }
        std::printf("%s: %d of %u submits with the one before still running, palette off by at most %g\n", device->Caps.Name, drawer.Overlaps,
            frames, worst);
        CHECK(drawer.Frames.WaitAll());
        for (u32 i = 0; i < kVkFrames; i++)
        {
            drawer.DestroyTarget(targets[i]);
            device->DestroyBuffer(results[i]);
        }
        CHECK(drawer.Overlaps > (int)frames / 2);
    }
    CHECK(!device->HasFailed());
    CHECK_EQ(0, (int)device->ValidationErrors);
}

TEST(VulkanTextures, ReadEveryPaletteWord)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    {
        VulkanTextures textures;
        CHECK(textures.Create(*device));
        Drawer drawer(*device, textures, kReadTexturesFrag, sizeof(kReadTexturesFrag), VK_FORMAT_R32G32B32A32_UINT);
        CHECK(drawer.Ok);
        Target target;
        VulkanBuffer result;
        CHECK(drawer.MakeTarget(target, kReadWidth, kReadHeight));
        CHECK(device->CreateBuffer(result, kReadWidth * kReadHeight * 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Readback));

        Memory memory;
        float worst = 0;
        for (u32 part = 0; part < 2; part++)
        {
            // the first upload takes everything, also what isn't marked
            memory.Dirty.Palette.SetRange(0, part * kPaletteSize / kChunk);
            memory.Dirty.PaletteChanged = part;
            for (u32 i = 0; i < kPaletteSize / 2; i++)
            {
                const u16 word = (u16)(part * 0x8000 + i);
                memcpy(&memory.Palette[i * 2], &word, 2);
            }
            VkFrame* frame = drawer.Frames.Begin();
            CHECK(frame);
            RecordTextures(*device, textures, drawer, *frame, target, result, memory, 1);
            CHECK(drawer.Submit(*frame));
            CHECK(drawer.Frames.WaitAll());
            CHECK(device->InvalidateBuffer(result));
            CHECK_EQ(0, CountWrong(result, memory, worst));
        }
        drawer.DestroyTarget(target);
        device->DestroyBuffer(result);
    }
    CHECK(!device->HasFailed());
    CHECK_EQ(0, (int)device->ValidationErrors);
}

// Each frame has another picture in the same tiles while the frame before it is still drawn.
TEST(VulkanTextures, KeepTheUpscaledTexturesOfEachFrameInFlight)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    {
        VulkanTextures textures;
        CHECK(textures.Create(*device) && textures.CreateUpscaled());
        Drawer drawer(*device, textures, kReadUpscaledFrag, sizeof(kReadUpscaledFrag), VK_FORMAT_R32G32B32A32_UINT);
        CHECK(drawer.Ok);
        drawer.Frames.UseUpscaled(textures);
        Target targets[kVkFrames];
        VulkanBuffer results[kVkFrames];
        for (u32 i = 0; i < kVkFrames; i++)
        {
            CHECK(drawer.MakeTarget(targets[i], kReadWidth, kReadHeight));
            CHECK(device->CreateBuffer(results[i], kReadWidth * kReadHeight * 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VulkanDevice::BufferKind::Readback));
        }

        // as wide as the image, so that its left part is what the shader reads
        constexpr u32 width = VkUpscaledTextures::kWidth, height = 512, frames = 60;
        VkUpscaledTextures upscaled(TexUpscale_xBRZ);
        UpscaledPictures::Picture expected[kVkFrames];
        u32 repeats = 256;
        for (u32 n = 0; n < frames + kVkFrames; n++)
        {
            VkFrame* frame = drawer.Frames.Begin();
            CHECK(frame);
            const u32 i = frame->Index;
            if (n >= kVkFrames)
            {
                CHECK(device->InvalidateBuffer(results[i]));
                const u8* values = (const u8*)results[i].Mapped;
                int wrong = 0;
                for (u32 y = 0; y < height; y++)
                    for (u32 x = 0; x < kReadWidth; x++)
                        for (u32 c = 0; c < 4; c++)
                            wrong += values[(y * kReadWidth + x) * 16 + c * 4] != ((*expected[i])[y * width + x] >> c * 8 & 0xFF);
                CHECK_EQ(0, wrong);
            }
            if (n < frames)
            {
                std::vector<u32> texels(width * height);
                for (u32 t = 0; t < texels.size(); t++)
                    texels[t] = (t + n * 1000003) * 2654435761u;
                expected[i] = std::make_shared<const std::vector<u32>>(std::move(texels));
                upscaled.Loads = {{0, width, height, expected[i]}};
                textures.UploadUpscaled(frame->Cmd, i, upscaled);
                RecordRead(*device, drawer, *frame, targets[i], results[i], repeats);
            }
            const int overlaps = drawer.Overlaps;
            CHECK(drawer.Submit(*frame));
            if (n && drawer.Overlaps == overlaps && repeats < 4096)
                repeats *= 2;
        }
        CHECK(drawer.Frames.WaitAll());
        for (u32 i = 0; i < kVkFrames; i++)
        {
            drawer.DestroyTarget(targets[i]);
            device->DestroyBuffer(results[i]);
        }
        CHECK(drawer.Overlaps > (int)frames / 2);
    }
    CHECK(!device->HasFailed());
    CHECK_EQ(0, (int)device->ValidationErrors);
}

TEST(VulkanTextures, CreateFailsCleanly)
{
    for (int nth = 0; nth < 4; nth++)
        CHECK(FailsCleanly<VulkanTextures>(nth));
}

// at even scales either of the two in the middle, as OpenGL drivers differ, and not the same on x and y
TEST(VulkanReadback, TakesTheTexelAskedFor)
{
    const auto device = MakeTestDevice();
    CHECK(device);
    {
        VulkanTextures textures;
        CHECK(textures.Create(*device));
        Drawer drawer(*device, textures, kPatternFrag, sizeof(kPatternFrag), kVkColorFormat);
        CHECK(drawer.Ok);
        VulkanReadback readback;
        CHECK(readback.Create(*device));
        const View views[] {{256, 0, 0, 0}, {342, 0, 0, 0}, {400, 24, 0, 0}, {438, 31, -91, 31}, {438, 31, 91, -31}};
        u32 seed = 0;
        int wrongViews = 0;
        for (int scale = 1; scale <= 16; scale++)
        {
            const VkOffset2D texel {scale / 2, (scale - 1) / 2};
            for (const View& view : views)
            {
                Target targets[kVkFrames];
                for (Target& target : targets)
                    CHECK(drawer.MakeTarget(target, view.Width * scale, (192 + 2 * view.Margin) * scale));
                int wrong = 0;
                for (u32 n = 0; n < 5; n++)
                {
                    VkFrame* frame = drawer.Frames.Begin();
                    CHECK(frame);
                    const Target& target = targets[frame->Index];
                    seed = seed * 1664525 + 1013904223;
                    drawer.Draw(*frame, target, seed & 0x7FFFFF, 1);
                    readback.Record(*frame, target.Image.Image, target.Image.View, view.Left(), view.Top(), scale, texel);
                    CHECK(drawer.Submit(*frame));
                    // no capture in the first two, so later ones overlap
                    if (n >= kVkFrames)
                        wrong += CountWrong(readback, view, scale, texel, seed & 0x7FFFFF);
                }
                if (wrong)
                    std::printf("scale %d, target %u x %u: %d wrong\n", scale, targets[0].Image.Width, targets[0].Image.Height, wrong);
                wrongViews += wrong != 0;
                CHECK(drawer.Frames.WaitAll());
                for (Target& target : targets)
                    drawer.DestroyTarget(target);
            }
        }
        std::printf("%s: %d submits with the one before still running\n", device->Caps.Name, drawer.Overlaps);
        CHECK_EQ(0, wrongViews);
    }
    CHECK(!device->HasFailed());
    CHECK_EQ(0, (int)device->ValidationErrors);
}

TEST(VulkanReadback, CreateFailsCleanly)
{
    for (int nth = 0; nth < 2; nth++)
        CHECK(FailsCleanly<VulkanReadback>(nth));
}

TEST(VulkanReadback, KeepsThePictureAfterAFailure)
{
    // the next render never gets to the GPU without anyone noticing, or its submit fails, or the GPU goes away
    enum { NoSubmit, SubmitFails, WaitFails };
    for (const int failure : {NoSubmit, SubmitFails, WaitFails})
    {
        const auto device = MakeTestDevice();
        CHECK(device);
        VulkanTextures textures;
        CHECK(textures.Create(*device));
        Drawer drawer(*device, textures, kPatternFrag, sizeof(kPatternFrag), kVkColorFormat);
        CHECK(drawer.Ok);
        VulkanReadback readback;
        CHECK(readback.Create(*device));
        const View view {256, 0, 0, 0};
        Target target;
        CHECK(drawer.MakeTarget(target, 512, 384));
        for (int line = 0; line < 192; line++)
            CHECK(!readback.GetLine(line)[line]);

        VkFrame* frame = drawer.Frames.Begin();
        CHECK(frame);
        drawer.Draw(*frame, target, 1, 1);
        readback.Record(*frame, target.Image.Image, target.Image.View, 0, 0, 2, {1, 1});
        CHECK(drawer.Submit(*frame));
        CHECK_EQ(0, CountWrong(readback, view, 2, {1, 1}, 1));
        CHECK(drawer.Frames.WaitAll());

        frame = drawer.Frames.Begin();
        CHECK(frame);
        drawer.Draw(*frame, target, 2, 1);
        readback.Record(*frame, target.Image.Image, target.Image.View, 0, 0, 2, {1, 1});
        if (failure == WaitFails)
            device->Vk.vkWaitForFences = LostWait;
        if (failure == SubmitFails)
        {
            device->Vk.vkQueueSubmit = LostSubmit;
            CHECK(!drawer.Submit(*frame));
        }
        const auto start = std::chrono::steady_clock::now();
        for (int captures = 0; captures < 5; captures++)
            CHECK_EQ(0, CountWrong(readback, view, 2, {1, 1}, 1));
        const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
        // AMD's driver doesn't even wait for a fence without a submit
        CHECK(seconds < (failure == NoSubmit ? VulkanDevice::kWaitTries + 0.5f : 0.3f));
        CHECK(device->GetError() == (failure == NoSubmit ? VulkanError::Timeout : VulkanError::DeviceLost));
        CHECK_EQ(failure != NoSubmit, device->CanDestroy());
        CHECK_EQ(0, (int)device->ValidationErrors);
        drawer.DestroyTarget(target);
    }
}

}
