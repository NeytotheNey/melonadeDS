// The core's texture upscaling filters (GPU3D_TexUpscale), plain texels in and out with no GPU
#include <random>
#include <vector>

#include "GPU3D_TexUpscale.h"
#include "Test.h"

namespace Tests
{

namespace
{

using namespace melonDS;

constexpr int kFilters[] = {TexUpscale_xBRZ, TexUpscale_Painted};
constexpr u32 kSize = 16;
constexpr u32 kRepeatBoth = 3;

// A picture with edges, not only noise: blocks of 2x2 texels in a few colors, with [alphas] to pick from.
std::vector<u32> Blocks(const std::vector<u32>& alphas)
{
    std::mt19937 random(1);
    const u32 colors[] = {0x3F0000, 0x003F00, 0x202020, 0x3F3F3F};
    std::vector<u32> texels(kSize * kSize);
    for (u32 y = 0; y < kSize; y += 2)
    {
        for (u32 x = 0; x < kSize; x += 2)
        {
            const u32 texel = colors[random() % 4] | alphas[random() % alphas.size()] << 24;
            for (u32 i = 0; i < 4; i++)
                texels[(y + i / 2) * kSize + x + i % 2] = texel;
        }
    }
    return texels;
}

// [texels] of a [size] x [size] picture moved right by half its width, where what leaves comes back in on the left
std::vector<u32> HalfTurn(const std::vector<u32>& texels, u32 size)
{
    std::vector<u32> moved(texels.size());
    for (u32 y = 0; y < size; y++)
    {
        for (u32 x = 0; x < size; x++)
            moved[y * size + (x + size / 2) % size] = texels[y * size + x];
    }
    return moved;
}

}

TEST(TexUpscale, hardAlphaStaysHard)
{
    for (int filter : kFilters)
    {
        int clear = 0, opaque = 0;
        for (u32 texel : UpscaleTexture(Blocks({0, 31}).data(), kSize, kSize, 0, false, filter))
        {
            clear += texel >> 24 == 0;
            opaque += texel >> 24 == 31;
        }
        CHECK(clear > 0 && opaque > 0);
        CHECK_EQ((int)(kSize * kSize * 16), clear + opaque);
    }
}

TEST(TexUpscale, flatTextureStaysFlat)
{
    const u32 texel = 0x1F10203F;
    const std::vector<u32> flat(8 * 32, texel);
    for (int filter : kFilters)
        CHECK(UpscaleTexture(flat.data(), 8, 32, 0, false, filter) == std::vector<u32>(8 * 32 * 16, texel));
}

TEST(TexUpscale, repeatingTextureHasNoSeam)
{
    const std::vector<u32> texels = Blocks({0, 12, 31});
    for (int filter : kFilters)
    {
        const std::vector<u32> scaled = UpscaleTexture(texels.data(), kSize, kSize, kRepeatBoth, true, filter);
        const std::vector<u32> scaledMoved = UpscaleTexture(HalfTurn(texels, kSize).data(), kSize, kSize, kRepeatBoth, true, filter);
        CHECK(scaledMoved == HalfTurn(scaled, kSize * TexUpscaleFactor));
    }
}

TEST(TexUpscale, clearTexelsGiveNoColor)
{
    // clear texels in full red next to opaque blue ones
    std::vector<u32> texels = Blocks({0, 31});
    for (u32& texel : texels)
        texel = texel >> 24 ? 0x1F3F0000 : 0x0000003F;
    for (int filter : kFilters)
    {
        for (bool softAlpha : {false, true})
        {
            for (u32 texel : UpscaleTexture(texels.data(), kSize, kSize, 0, softAlpha, filter))
                CHECK_EQ(0, (int)(texel & 0x3F));
        }
    }
}

}
