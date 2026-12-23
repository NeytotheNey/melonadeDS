// The Vulkan renderer's shared tables and packing (GPU3D_Vulkan_Types.h) against the OpenGL renderer's calls
#include "GPU3D_Vulkan_Scene.h"
#include "Test.h"

namespace Tests
{

using namespace melonDS;

// compare, reference, read mask, fail, depth fail, pass, write mask: glStencilFunc, glStencilOp and glStencilMask for polygon ID 5
struct StencilCall
{
    VkStencil Preset;
    int Values[7];
};
static constexpr StencilCall STENCIL_CALLS[] = {
    {VkStencil_Opaque, {VkCompare_Always, 5, 0xFF, 0, 0, 2, 0xFF}},
    {VkStencil_Skirt, {VkCompare_Less, 5, 0x80, 0, 0, 2, 0xFF}},
    {VkStencil_Clear0Mask, {VkCompare_Equal, 0xFF, 0xFF, 0, 5, 0, 0x01}},
    {VkStencil_Clear0Shadow, {VkCompare_Equal, 0xFE, 0xFF, 0, 0, 5, 0xBA}},
    {VkStencil_Clear0Trans, {VkCompare_Equal, 0xFF, 0xFE, 0, 0, 5, 0xBA}},
    {VkStencil_Mask, {VkCompare_Always, 0x80, 0x80, 0, 2, 0, 0x80}},
    {VkStencil_MaskEqual, {VkCompare_Always, 0x80, 0x80, 0, 0, 2, 0x80}},
    {VkStencil_ShadowCut, {VkCompare_Equal, 5, 0x3F, 0, 0, 1, 0x80}},
    {VkStencil_ShadowDraw, {VkCompare_Equal, 0xC5, 0x80, 0, 0, 2, 0x7F}},
    {VkStencil_Trans, {VkCompare_NotEqual, 0x45, 0x7F, 0, 0, 2, 0x7F}},
    {VkStencil_MaskClear, {VkCompare_Always, 0, 0xFF, 2, 2, 2, 0x80}},
    {VkStencil_ClearBitmap, {VkCompare_Always, 0xFF, 0xFF, 2, 2, 2, 0xFF}},
};

TEST(VulkanTypes, stencilPresetsAreOpenGLsCalls)
{
    for (const StencilCall& call : STENCIL_CALLS)
    {
        const VkStencilState& state = kVkStencilStates[call.Preset];
        const int values[7] = {(int)state.Compare, VkStencilRef(call.Preset, 5), state.ReadMask, (int)state.Fail, (int)state.DepthFail,
            (int)state.Pass, VkStencilWriteMask(call.Preset, 5)};
        for (int i = 0; i < 7; i++)
            CHECK_EQ(call.Values[i], values[i]);
    }
}

TEST(VulkanTypes, everyKeyFieldCountsInThePackedKey)
{
    CHECK(VkPipelineKey {}.Packed() == 0);
    VkPipelineKey a {}, b {};
    a.Stencil = VkStencil_ClearBitmap;
    CHECK(a != b);
    b.Stencil = VkStencil_ClearBitmap;
    CHECK(a == b);
    b.AttrMask = VkAttrMask_Fog;
    CHECK(a != b);
}

TEST(VulkanTypes, packedDepthKeepsTheBitsItDrops)
{
    u32 z, attr;
    VkPackDepth(0xABCDEF, false, z, attr);
    CHECK(z == 0xABCD && attr == 8u << 16);
    VkPackDepth(0xABCDEF, true, z, attr);
    CHECK(z == 0xABCD && attr == (8u << 16 | 0xE0u << 16 | 0xF));
    VkPackDepth(0x1234, true, z, attr);
    CHECK(z == 0x1234 && attr == 0);
}

}
