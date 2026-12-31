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

constexpr int kFilters[] = {TexUpscale_xBRZ, TexUpscale_xBRZOutlines};
constexpr u32 kSize = 16;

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

// The texel a wrap mode shows at [coord], for one picture's width past each border
u32 Shown(int coord, bool repeat, bool mirror)
{
    const int last = kSize - 1;
    if (coord >= 0 && coord <= last)
        return coord;
    if (!repeat)
        return coord < 0 ? 0 : last;
    if (mirror)
        return coord < 0 ? -1 - coord : 2 * last + 1 - coord;
    return coord < 0 ? coord + last + 1 : coord - last - 1;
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

// What a renderer finds out about a texture's alphas, to leave out draws, has to hold for the upscaled one.
TEST(TexUpscale, noNewAlphas)
{
    for (int filter : kFilters)
    {
        for (bool softAlpha : {false, true})
            for (u32 texel : UpscaleTexture(Blocks({31}).data(), kSize, kSize, 0, softAlpha, filter))
                CHECK_EQ(31, (int)(texel >> 24));
        for (u32 texel : UpscaleTexture(Blocks({0, 1, 17, 30}).data(), kSize, kSize, 0, true, filter))
            CHECK(texel >> 24 < 31);
    }
}

TEST(TexUpscale, flatTextureStaysFlat)
{
    const u32 texel = 0x1F10203F;
    const std::vector<u32> flat(8 * 32, texel);
    for (int filter : kFilters)
        CHECK(UpscaleTexture(flat.data(), 8, 32, 0, false, filter) == std::vector<u32>(8 * 32 * 16, texel));
}

TEST(TexUpscale, readsPastTheBordersAsTheTextureWraps)
{
    constexpr u32 kWide = kSize * 3;
    const std::vector<u32> texels = Blocks({0, 12, 31});
    // clamped, repeated across, repeated down, both, mirrored across, mirrored down
    for (u32 wrap : {0, 1, 2, 3, 5, 10})
    {
        // the same picture with its surroundings drawn in, of which the middle has to come out the same
        std::vector<u32> wide(kWide * kWide);
        for (u32 y = 0; y < kWide; y++)
        {
            for (u32 x = 0; x < kWide; x++)
                wide[y * kWide + x] = texels[Shown(y - kSize, wrap & 2, wrap & 8) * kSize + Shown(x - kSize, wrap & 1, wrap & 4)];
        }
        for (int filter : kFilters)
        {
            const std::vector<u32> scaled = UpscaleTexture(texels.data(), kSize, kSize, wrap, true, filter);
            const std::vector<u32> scaledWide = UpscaleTexture(wide.data(), kWide, kWide, 0, true, filter);
            int differ = 0;
            for (u32 y = 0; y < kSize * 4; y++)
            {
                for (u32 x = 0; x < kSize * 4; x++)
                    differ += scaled[y * kSize * 4 + x] != scaledWide[(y + kSize * 4) * kWide * 4 + x + kSize * 4];
            }
            CHECK_EQ(0, differ);
        }
    }
}

TEST(TexUpscale, outlinesStayTheTextures)
{
    constexpr u32 kOpaque = 0x1F10203F;
    std::vector<u32> dot(kSize * kSize), dither(kSize * kSize), stairs(kSize * kSize), hole(kSize * kSize, kOpaque);
    dot[5 * kSize + 5] = kOpaque;
    hole[5 * kSize + 5] = 0;
    for (u32 i = 0; i < kSize * kSize; i++)
    {
        dither[i] = i % 2 == 0 && i / kSize % 2 == 0 ? kOpaque : 0;
        stairs[i] = i % kSize > i / kSize ? kOpaque : 0;
    }
    for (const std::vector<u32>& texels : {dot, dither, stairs, hole})
    {
        // one color, so that each texel is a plain 4x4 block again
        const std::vector<u32> scaled = UpscaleTexture(texels.data(), kSize, kSize, 0, false, TexUpscale_xBRZOutlines);
        int differ = 0;
        for (u32 i = 0; i < scaled.size(); i++)
            differ += scaled[i] != texels[i / (kSize * 4) / 4 * kSize + i % (kSize * 4) / 4];
        CHECK_EQ(0, differ);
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

TEST(TexUpscale, guardStopsAPictureThatIsNewEveryFrame)
{
    constexpr u32 kLimit = TexUpscaleGuard::MaxNewPictures;
    // past the size of what it remembers of the refused pictures
    constexpr u32 kFrames = TexUpscaleGuard::MaxRefused * 2 + 100;
    TexUpscaleGuard guard;
    for (u32 frame = 0; frame < kFrames; frame++)
        CHECK_EQ(frame < kLimit, guard.NoteDecode(1, frame, frame, false));
    // another texture has a count of its own
    u32 picture = kFrames;
    CHECK(guard.NoteDecode(2, picture++, kFrames, false));
    // the last frame that counts as soon, then one past it
    const u32 late = kFrames - 1 + TexUpscaleGuard::SoonFrames;
    CHECK(!guard.NoteDecode(1, picture++, late, false));
    CHECK(guard.NoteDecode(1, picture++, late + TexUpscaleGuard::SoonFrames + 1, false));
    // a loaded state can take the frame count back
    for (u32 i = 0; i < kLimit; i++)
        guard.NoteDecode(3, picture++, 10000 + i, false);
    CHECK(!guard.NoteDecode(3, picture++, 10000 + kLimit, false));
    CHECK(guard.NoteDecode(3, picture++, 10, false));
}

TEST(TexUpscale, guardStopsAVideoInTwoTextures)
{
    // the second texture shows each picture one frame after the first
    constexpr u32 kLimit = TexUpscaleGuard::MaxNewPictures;
    constexpr u32 kPictures = 100;
    TexUpscaleGuard guard;
    std::vector<bool> upscaled(kPictures);
    for (u32 picture = 0; picture < kPictures; picture++)
    {
        for (u32 texture : {0u, 1u})
        {
            const bool upscale = guard.NoteDecode(1 + texture, picture, picture * 2 + texture, upscaled[picture]);
            upscaled[picture] = upscaled[picture] || upscale;
            // the first texture uses up its limit, then the second one
            CHECK_EQ(picture < kLimit || (texture == 1 && picture < kLimit * 2), upscale);
        }
    }
}

TEST(TexUpscale, guardLetsALoopFinish)
{
    // a loop from the start, and one after pictures that use up the limit and never come back
    for (u32 oneOffs : {0u, TexUpscaleGuard::MaxNewPictures})
    {
        for (u32 loop : {1u, 5u, 12u})
        {
            TexUpscaleGuard guard;
            std::vector<bool> upscaled(oneOffs + loop);
            u32 frame = 0;
            const auto show = [&](u32 picture)
            {
                const bool before = upscaled[picture];
                upscaled[picture] = guard.NoteDecode(1, picture, frame, before);
                frame += TexUpscaleGuard::SoonFrames;
                return upscaled[picture] || !before;
            };
            for (u32 picture = 0; picture < oneOffs; picture++)
                CHECK(show(picture));
            for (u32 i = 0; i < loop * 2; i++)
                CHECK(show(oneOffs + i % loop));
            for (bool done : upscaled)
                CHECK(done);
        }
    }
}

TEST(TexUpscale, guardForgetsTexturesPastItsLimit)
{
    TexUpscaleGuard guard;
    u64 picture = 0;
    for (u32 i = 0; i < TexUpscaleGuard::MaxNewPictures; i++)
        guard.NoteDecode(0, picture++, 0, false);
    // fills the bookkeeping, which the first texture's count is still in
    for (u32 key = 1; key < TexUpscaleGuard::MaxTextures; key++)
        CHECK(guard.NoteDecode(key, picture++, 0, false));
    CHECK(!guard.NoteDecode(0, picture++, 0, false));
    CHECK(guard.NoteDecode(TexUpscaleGuard::MaxTextures, picture++, 0, false));
    CHECK(guard.NoteDecode(0, picture++, 0, false));
}

}
