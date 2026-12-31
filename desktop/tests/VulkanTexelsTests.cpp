// The core's VkTextureScan, VkTexelHeap and VkUpscaledTextures against texels decoded here one at a time, with no GPU
#include <cstring>
#include <memory>
#include <random>
#include <vector>

#include "GPU3D_Texcache.h"
#include "GPU3D_Vulkan_TexScan.h"
#include "GPU3D_Vulkan_TexUpscale.h"
#include "GPU3D_Vulkan_TexelHeap.h"
#include "Test.h"

namespace Tests
{

namespace
{

using namespace melonDS;

constexpr u32 kColor0Clear = 1 << 29;

u32 TexParam(u32 format, u32 addr, u32 widthShift, u32 heightShift, u32 flags = 0)
{
    return (addr >> 3) | (widthShift << 20) | (heightShift << 23) | (format << 26) | flags;
}

VkTextureDirty AllDirty()
{
    VkTextureDirty dirty;
    dirty.Texture.SetRange(0, 1024);
    dirty.Palette.SetRange(0, 256);
    dirty.TextureChanged = dirty.PaletteChanged = true;
    return dirty;
}

struct Memory
{
    std::vector<u8> Texture = std::vector<u8>(512*1024), Palette = std::vector<u8>(128*1024);

    explicit Memory(u32 seed)
    {
        std::mt19937 random(seed);
        for (u8& b : Texture) b = (u8)random();
        for (u8& b : Palette) b = (u8)random();
    }
    u16 Word(u32 index) const
    {
        u16 word;
        memcpy(&word, &Palette[index * 2], 2);
        return word;
    }
};

// A texel of the formats with one palette word each: that word and the alpha of 0 to 31.
struct Texel
{
    u32 Word, Alpha;
};

Texel Decode(const Memory& memory, u32 param, u32 palette, u32 texel)
{
    const u8* data = &memory.Texture[TextureAddr(param)];
    const u32 alpha0 = (param & kColor0Clear) ? 0 : 31;
    u32 index;
    switch (TextureFormat(param))
    {
    case 1: return {palette * 8 + (data[texel] & 0x1Fu), (data[texel] >> 5) * 4u + (data[texel] >> 6)};
    case 6: return {palette * 8 + (data[texel] & 0x7u), data[texel] >> 3u};
    case 2:
        index = (data[texel / 4] >> (texel % 4 * 2)) & 3;
        return {palette * 4 + index, index ? 31 : alpha0};
    case 3:
        index = (data[texel / 2] >> (texel % 2 * 4)) & 15;
        return {palette * 8 + index, index ? 31 : alpha0};
    default:
        index = data[texel];
        return {palette * 8 + index, index ? 31 : alpha0};
    }
}

// The heap's images as the uploads leave them.
struct Images
{
    std::vector<u32> Records = std::vector<u32>(VkTexelHeap::kWidth * VkTexelHeap::kRows);
    std::vector<u16> Colors = std::vector<u16>(VkTexelHeap::kWidth * VkTexelHeap::kRows);

    template <class T>
    static void Copy(const VkTexelHeap::Decoded<T>& from, std::vector<T>& to)
    {
        for (const VkTexelHeap::Rect& r : from.Rects)
            for (u32 y = 0; y < r.Height; y++)
                memcpy(&to[(r.Y + y) * VkTexelHeap::kWidth + r.X], &from.Texels[r.First + y * r.Width], r.Width * sizeof(T));
    }
    void Upload(const VkTexelHeap& heap)
    {
        Copy(heap.Records, Records);
        Copy(heap.Colors, Colors);
    }
};

// What the shader makes of a heap word with a color plane has to be what the texture says.
bool SameTexels(const Memory& memory, const Images& images, u32 word, u32 param, u32 palette)
{
    if (!(word & kVkTexWordHeap) || !(word & kVkTexWordColor))
        return false;
    const u32 first = word & 0x3FFFFF;
    for (u32 i = 0; i < TextureWidth(param) * TextureHeight(param); i++)
    {
        const Texel want = Decode(memory, param, palette, i);
        const u16 color = images.Colors[first + i];
        const u32 record = images.Records[first + i];
        const u32 alpha = (word & kVkTexWordAlpha) ? (record >> 16) & 0xFF : (color >> 15) * 31u;
        if ((color & 0x7FFF) != (memory.Word(want.Word) & 0x7FFF) || alpha != want.Alpha || (record & 0xFFFF) != want.Word)
            return false;
    }
    return true;
}

}

namespace
{

// VkUpscaledTextures' image as its uploads leave it, read as the shader does.
struct UpscaledImage
{
    static constexpr u32 kTile = VkUpscaledTextures::kTile, kTilesAcross = VkUpscaledTextures::kWidth / kTile;
    std::vector<u32> Texels = std::vector<u32>(VkUpscaledTextures::kWidth * VkUpscaledTextures::kRows);

    static u32 At(u32 firstTile, u32 width, u32 x, u32 y)
    {
        const u32 tile = firstTile + y / kTile * (width / kTile) + x / kTile;
        return (tile / kTilesAcross * kTile + y % kTile) * VkUpscaledTextures::kWidth + tile % kTilesAcross * kTile + x % kTile;
    }
    void Upload(const VkUpscaledTextures& textures)
    {
        for (const VkUpscaledTextures::Load& load : textures.Loads)
            for (u32 i = 0; i < load.Width * load.Height; i++)
                Texels[At(load.FirstTile, load.Width, i % load.Width, i / load.Width)] = (*load.Texels)[i];
    }
    bool Holds(const Memory& memory, int firstTile, u32 param, u32 palette, int filter) const
    {
        if (firstTile < 0)
            return false;
        const u32 width = TextureWidth(param), height = TextureHeight(param), format = TextureFormat(param);
        std::vector<u32> texels(width * height);
        DecodeTexture(param, palette, texels.data(), {memory.Texture.data(), memory.Palette.data()});
        const std::vector<u32> want = UpscaleTexture(texels.data(), width, height, (param >> 16) & 0xF, format == 1 || format == 6, filter);
        for (u32 i = 0; i < want.size(); i++)
            if (Texels[At(firstTile, width * 4, i % (width * 4), i / (width * 4))] != want[i])
                return false;
        return true;
    }
};

// Changes the first texels, and says so.
VkTextureDirty ChangeTexture(Memory& memory, u32 addr, u32 value)
{
    memcpy(&memory.Texture[addr], &value, sizeof(value));
    VkTextureDirty dirty;
    dirty.Texture[addr / 512] = true;
    dirty.TextureChanged = true;
    return dirty;
}

}

TEST(VulkanUpscaledTextures, holdWhatTheFilterMakes)
{
    for (int filter : {TexUpscale_xBRZ, TexUpscale_xBRZOutlines})
    {
        Memory memory(5);
        UpscaledImage image;
        VkUpscaledTextures textures(filter);
        textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), AllDirty(), 0);
        struct Used { u32 Param, Palette; int Tile; };
        std::vector<Used> used;
        for (u32 format = 1; format < 8; format++)
            // clamped, repeated both ways, mirrored across
            for (u32 wrap : {0u, 3u, 5u})
            {
                const u32 param = TexParam(format, 0x1230 * format, format % 4, wrap % 4, wrap << 16 | kColor0Clear);
                used.push_back({param, 16 * format, textures.Use(param, 16 * format)});
            }
        image.Upload(textures);
        for (const Used& u : used)
            CHECK(image.Holds(memory, u.Tile, u.Param, u.Palette, filter));

        // the next frame has them already, and later ones only upload what changed, into its place
        textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), {}, 1);
        for (const Used& u : used)
            CHECK_EQ(u.Tile, textures.Use(u.Param, u.Palette));
        CHECK(textures.Loads.empty() && !textures.WantsRedraw(100));
        const Used& changed = used[9];
        textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), ChangeTexture(memory, TextureAddr(changed.Param), 0x12345678), 2);
        CHECK_EQ(changed.Tile, textures.Use(changed.Param, changed.Palette));
        CHECK_EQ(1, (int)textures.Loads.size());
        image.Upload(textures);
        CHECK(image.Holds(memory, changed.Tile, changed.Param, changed.Palette, filter));
        VkTextureDirty dirty;
        memory.Palette[changed.Palette * 16 + 2] ^= 0x1F;
        dirty.Palette[changed.Palette * 16 / 512] = true;
        dirty.PaletteChanged = true;
        textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), dirty, 3);
        CHECK_EQ(changed.Tile, textures.Use(changed.Param, changed.Palette));
        image.Upload(textures);
        CHECK(image.Holds(memory, changed.Tile, changed.Param, changed.Palette, filter));
    }
}

// A frame's textures always have their own tiles, through many changes of what is drawn.
TEST(VulkanUpscaledTextures, neverShareTiles)
{
    std::mt19937 random(6);
    const Memory memory(6);
    UpscaledImage image;
    VkUpscaledTextures textures(TexUpscale_xBRZ);
    int refused = 0;
    for (u32 frame = 0; frame < 60; frame++)
    {
        textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), frame ? VkTextureDirty {} : AllDirty(), frame);
        struct Used { u32 Param, Palette; int Tile; };
        std::vector<Used> used;
        u32 texels = 0;
        for (int i = 0; i < 12; i++)
        {
            // palettes tell them apart, so the image is full after some frames
            const u32 param = TexParam(4, 0, random() % 6, random() % 6), palette = random() % 500;
            texels += TextureWidth(param) * TextureHeight(param);
            used.push_back({param, palette, textures.Use(param, palette)});
            refused += used.back().Tile < 0;
        }
        CHECK(texels > VkUpscaledTextures::kFrameTexels || used.back().Tile >= 0);
        image.Upload(textures);
        for (size_t i = frame % 4; i < used.size(); i += 4)
            CHECK(used[i].Tile < 0 || image.Holds(memory, used[i].Tile, used[i].Param, used[i].Palette, TexUpscale_xBRZ));
        // and each tile has one texture
        std::vector<int> owner(VkUpscaledTextures::kWidth * VkUpscaledTextures::kRows / 1024, -1);
        for (size_t i = 0; i < used.size(); i++)
            for (u32 tile = 0; used[i].Tile >= 0 && tile < TextureWidth(used[i].Param) * TextureHeight(used[i].Param) / 64; tile++)
            {
                int& o = owner[used[i].Tile + tile];
                CHECK(o < 0 || (used[o].Param == used[i].Param && used[o].Palette == used[i].Palette));
                o = (int)i;
            }
    }
    CHECK(refused < 60);
}

TEST(VulkanUpscaledTextures, leaveWhatDoesntFitAtItsOwnSize)
{
    const Memory memory(7);
    VkUpscaledTextures textures(TexUpscale_xBRZ);
    u32 frame = 0;
    const auto begin = [&] { textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), frame ? VkTextureDirty {} : AllDirty(), frame); frame++; };
    // 512 x 256 texels are the most, an eighth of the image and half of a frame's budget
    const u32 largest = TexParam(2, 0, 6, 5);
    begin();
    CHECK(textures.Use(TexParam(2, 0, 6, 6), 0) < 0 && !textures.WantsRedraw(frame));
    CHECK(textures.Use(largest, 0) >= 0 && textures.Use(largest, 1) >= 0 && textures.Use(largest, 2) < 0);
    // which a scene that stands still is drawn again for
    CHECK(textures.WantsRedraw(frame));

    // ten that are always drawn, for which there is no room
    int served = 0;
    for (int i = 0; i < 10; i++)
    {
        begin();
        served = 0;
        for (u32 palette = 0; palette < 10; palette++)
            served += textures.Use(largest, palette) >= 0;
    }
    CHECK_EQ(8, served);
    CHECK(textures.Loads.empty() && !textures.WantsRedraw(frame));

    // the next scene gets it, but not in its first frame, as the last one's textures could still be drawn in it
    begin();
    CHECK(textures.Use(largest, 20) < 0 && textures.WantsRedraw(frame));
    begin();
    CHECK(textures.Use(largest, 20) >= 0 && !textures.WantsRedraw(frame));
}

TEST(VulkanUpscaledTextures, leaveAVideoAtItsOwnSizeUntilItStops)
{
    Memory memory(8);
    UpscaledImage image;
    VkUpscaledTextures textures(TexUpscale_xBRZ);
    const u32 video = TexParam(7, 0x40000, 2, 2), still = TexParam(4, 0, 1, 1);
    u32 frame = 0;
    for (; frame < 20; frame++)
    {
        const VkTextureDirty dirty = ChangeTexture(memory, 0x40000, frame + 1);
        textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), frame ? dirty : AllDirty(), frame);
        CHECK_EQ(frame < TexUpscaleGuard::MaxNewPictures, textures.Use(video, 0) >= 0);
        CHECK(textures.Use(still, 0) >= 0);
        CHECK(!textures.WantsRedraw(frame + 1));
    }
    // a scene that stands still isn't drawn until it is time
    const u32 settled = frame + TexUpscaleGuard::SoonFrames;
    CHECK(!textures.WantsRedraw(settled - 1) && textures.WantsRedraw(settled));
    textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), {}, settled);
    const int tile = textures.Use(video, 0);
    image.Upload(textures);
    CHECK(image.Holds(memory, tile, video, 0, TexUpscale_xBRZ));
    CHECK(!textures.WantsRedraw(settled + 100));
}

// 3D on both screens draws two scenes in turn, so a video in one of them is in every other frame.
TEST(VulkanUpscaledTextures, leaveAVideoInEveryOtherFrameAtItsOwnSize)
{
    Memory memory(9);
    VkUpscaledTextures textures(TexUpscale_xBRZ);
    const u32 video = TexParam(7, 0x40000, 2, 2), still = TexParam(4, 0, 1, 1);
    constexpr u32 kFramesEach = 4;
    u32 frame = 0;
    for (; frame < 30 * kFramesEach; frame++)
    {
        const VkTextureDirty dirty = frame % kFramesEach ? VkTextureDirty {} : ChangeTexture(memory, 0x40000, frame + 1);
        textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), frame ? dirty : AllDirty(), frame);
        if (frame % 2)
            CHECK(textures.Use(still, 0) >= 0);
        else
            CHECK_EQ(frame / kFramesEach < TexUpscaleGuard::MaxNewPictures, textures.Use(video, 0) >= 0);
        CHECK(!textures.WantsRedraw(frame + 1));
    }
    // once it stopped it is upscaled when it is drawn again
    frame += TexUpscaleGuard::SoonFrames;
    textures.BeginFrame(memory.Texture.data(), memory.Palette.data(), {}, frame);
    CHECK(textures.Use(video, 0) >= 0);
}

TEST(VulkanTexelHeap, holdsWhatTheTexturesSay)
{
    Memory memory(1);
    Images images;
    const auto heap = std::make_unique<VkTexelHeap>();
    heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), AllDirty());
    std::vector<std::pair<u32, u32>> words;
    for (const u32 format : {1u, 2u, 3u, 4u, 6u})
        for (const u32 flags : {0u, kColor0Clear})
        {
            const u32 param = TexParam(format, 0x1230 * format, 3, 2, flags);
            words.push_back({param, heap->Use(param, 16 * format)});
        }
    images.Upload(*heap);
    for (size_t i = 0; i < words.size(); i++)
        CHECK(SameTexels(memory, images, words[i].second, words[i].first, 16 * TextureFormat(words[i].first)));

    // the next frame has them already
    heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), {});
    for (const auto& [param, word] : words)
        CHECK_EQ((int)word, (int)heap->Use(param, 16 * TextureFormat(param)));
    CHECK(heap->Records.Rects.empty() && heap->Colors.Rects.empty());
}

TEST(VulkanTexelHeap, followsTheTexturesAndPalettes)
{
    Memory memory(2);
    Images images;
    const auto heap = std::make_unique<VkTexelHeap>();
    const u32 param = TexParam(4, 0x8000, 2, 2, kColor0Clear), palette = 64;
    heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), AllDirty());
    CHECK(heap->Use(param, palette));
    images.Upload(*heap);

    VkTextureDirty dirty;
    memory.Texture[0x8000 + 5] ^= 0xFF;
    dirty.Texture[0x8000 / 512] = true;
    dirty.TextureChanged = true;
    heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), dirty);
    u32 word = heap->Use(param, palette);
    images.Upload(*heap);
    CHECK(SameTexels(memory, images, word, param, palette));

    // only the color plane is made again for new palette words
    dirty = {};
    memory.Palette[(palette * 8 + memory.Texture[0x8000]) * 2] ^= 0x1F;
    dirty.Palette[(palette * 8 + memory.Texture[0x8000]) / 256] = true;
    dirty.PaletteChanged = true;
    heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), dirty);
    word = heap->Use(param, palette);
    CHECK(heap->Records.Rects.empty() && !heap->Colors.Rects.empty());
    images.Upload(*heap);
    CHECK(SameTexels(memory, images, word, param, palette));
}

TEST(VulkanTexelHeap, leavesToTheShaderWhatDoesntFit)
{
    const Memory memory(3);
    const auto heap = std::make_unique<VkTexelHeap>();
    heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), AllDirty());
    // 1024 x 512 texels are more than a frame may decode, and one past the texture memory or the palettes can't be decoded
    CHECK_EQ(0, (int)heap->Use(TexParam(2, 0, 7, 6), 0));
    CHECK_EQ(0, (int)heap->Use(TexParam(4, 0x7F000, 5, 5), 0));
    CHECK_EQ(0, (int)heap->Use(TexParam(4, 0, 2, 2), 0x1FFF));
    CHECK(heap->Records.Rects.empty());

    // four of 256 x 256 are all of a frame's budget
    int served = 0;
    for (u32 i = 0; i < 6; i++)
        served += heap->Use(TexParam(4, i * 0x10000, 5, 5), 0) != 0;
    CHECK_EQ(4, served);
    CHECK_EQ((int)VkTexelHeap::kFrameTexels, (int)heap->Records.NumTexels);
    heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), {});
    CHECK(heap->Use(TexParam(4, 5 * 0x10000, 5, 5), 0) != 0);

    // 4x4 and direct colors have records only
    const u32 direct = heap->Use(TexParam(7, 0x40000, 0, 0), 0);
    CHECK((direct & kVkTexWordHeap) && !(direct & kVkTexWordColor));
}

TEST(VulkanTexelHeap, makesRoomForNewTextures)
{
    const Memory memory(4);
    Images images;
    const auto heap = std::make_unique<VkTexelHeap>();
    // 64 of 256 x 256 texels, told apart by their palettes, are the whole heap
    const u32 param = TexParam(4, 0x10000, 5, 5);
    const auto palette = [](u32 i) { return i * 32; };
    std::vector<u32> words;
    for (u32 i = 0; i < 64; i++)
    {
        // a frame each, so that one of them is the oldest
        heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), i ? VkTextureDirty {} : AllDirty());
        words.push_back(heap->Use(param, palette(i)));
        CHECK(words.back());
        images.Upload(*heap);
    }

    // one more takes the place of the one used longest ago, which is no longer the first
    heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), {});
    CHECK_EQ((int)words[0], (int)heap->Use(param, palette(0)));
    CHECK(heap->Records.Rects.empty());
    CHECK_EQ((int)words[1], (int)heap->Use(param, palette(64)));
    images.Upload(*heap);
    CHECK(SameTexels(memory, images, words[0], param, palette(0)) && SameTexels(memory, images, words[1], param, palette(64)));

    // and the one that had to go comes back in the next one's
    heap->BeginFrame(memory.Texture.data(), memory.Palette.data(), {});
    CHECK_EQ((int)words[2], (int)heap->Use(param, palette(1)));
    images.Upload(*heap);
    CHECK(SameTexels(memory, images, words[2], param, palette(1)) && SameTexels(memory, images, words[63], param, palette(63)));
}

TEST(VulkanTextureScan, findsClearTexels)
{
    // a byte, or a word for direct colors, that has none and one that has
    struct { u32 Format; u8 Opaque[2], Clear[2]; } const cases[] =
    {
        {2, {0x55, 0xFF}, {0x55, 0xFC}},
        {3, {0x11, 0xF8}, {0x11, 0x0F}},
        {4, {0x01, 0x80}, {0x01, 0x00}},
        {7, {0x00, 0x80}, {0xFF, 0x7F}},
    };
    const auto scan = std::make_unique<VkTextureScan>();
    std::vector<u8> memory(512*1024);
    for (const auto& c : cases)
    {
        const u32 param = TexParam(c.Format, 0x2000, 1, 1, kColor0Clear);
        for (size_t i = 0; i < memory.size(); i++)
            memory[i] = c.Opaque[i & 1];
        scan->BeginFrame(memory.data(), AllDirty());
        CHECK(scan->IsOpaque(param));

        // remembered until its own memory changes
        const u32 last = 0x2000 + 16 * 16 * (c.Format == 2 ? 1 : c.Format == 3 ? 2 : c.Format == 4 ? 4 : 8) / 4 - 2;
        memcpy(&memory[last], c.Clear, 2);
        VkTextureDirty dirty;
        dirty.TextureChanged = true;
        dirty.Texture[0x4000 / 512] = true;
        scan->BeginFrame(memory.data(), dirty);
        CHECK(scan->IsOpaque(param));
        dirty.Texture[last / 512] = true;
        scan->BeginFrame(memory.data(), dirty);
        CHECK(!scan->IsOpaque(param));
    }
    // formats with an alpha for each texel are never sure, nor is what reaches past the memory
    CHECK(!scan->IsOpaque(TexParam(1, 0, 0, 0)) && !scan->IsOpaque(TexParam(6, 0, 0, 0)));
    CHECK(!scan->IsOpaque(TexParam(4, 0x7FF00, 2, 2)));
}

TEST(VulkanTextureScan, findsTheAlphasOfA3I5AndA5I3)
{
    const auto scan = std::make_unique<VkTextureScan>();
    std::vector<u8> memory(512*1024);
    for (u32 format : {1u, 6u})
    {
        const u32 param = TexParam(format, 0x2000, 1, 1);
        for (int b = 0; b < 256; b++)
        {
            // one byte among clear ones, and last
            std::fill(memory.begin(), memory.end(), (u8)0);
            memory[0x20FF] = (u8)b;
            scan->BeginFrame(memory.data(), AllDirty());
            const u32 alpha = format == 6 ? b >> 3 : (b >> 5) * 4 + (b >> 5) / 2;
            CHECK_EQ(alpha == 31 ? VkAlphaClass_Full : alpha > 0 ? VkAlphaClass_Partial : 0, (int)scan->AlphaClass(param));
        }

        // the last byte is 0xFF; remembered until its own memory changes
        memory[0x2000] = 0x80;
        VkTextureDirty dirty;
        dirty.TextureChanged = true;
        dirty.Texture[0x2200 / 512] = true;
        scan->BeginFrame(memory.data(), dirty);
        CHECK_EQ((int)VkAlphaClass_Full, (int)scan->AlphaClass(param));
        dirty.Texture[0x2000 / 512] = true;
        scan->BeginFrame(memory.data(), dirty);
        CHECK_EQ(VkAlphaClass_Full | VkAlphaClass_Partial, (int)scan->AlphaClass(param));
        // what reaches past the memory is never sure
        CHECK_EQ(VkAlphaClass_Full | VkAlphaClass_Partial, (int)scan->AlphaClass(TexParam(format, 0x7FF00, 2, 2)));
    }
    CHECK_EQ(VkAlphaClass_Full | VkAlphaClass_Partial, (int)scan->AlphaClass(TexParam(4, 0x2000, 1, 1)));
}

TEST(VulkanTextureScan, readsTheModesOf4x4Blocks)
{
    const auto scan = std::make_unique<VkTextureScan>();
    std::vector<u8> memory(512*1024);
    const u32 param = TexParam(5, 0x1000, 0, 0);  // four blocks, whose palette words are at 0x20800
    memory[0x1000 + 9] = 0x0C;                    // index 3 in the third
    const auto opaque = [&] {
        scan->BeginFrame(memory.data(), AllDirty());
        return scan->IsOpaque(param);
    };
    CHECK(!opaque());
    memory[0x20800 + 2 * 2 + 1] = 0x40;
    CHECK(!opaque());
    // modes 2 and 3 have a fourth color
    memory[0x20800 + 2 * 2 + 1] = 0x80;
    CHECK(opaque());
    memory[0x20800 + 2 * 2 + 1] = 0xC0;
    CHECK(opaque());

    // and a change of only that word counts
    memory[0x20800 + 2 * 2 + 1] = 0;
    VkTextureDirty dirty;
    dirty.TextureChanged = true;
    dirty.Texture[0x20800 / 512] = true;
    scan->BeginFrame(memory.data(), dirty);
    CHECK(!scan->IsOpaque(param));
}

TEST(VulkanTextureScan, startsOverWhenItIsFull)
{
    const auto scan = std::make_unique<VkTextureScan>();
    std::vector<u8> memory(512*1024, 0x11);
    memory[8 * 1500] = 0;
    scan->BeginFrame(memory.data(), AllDirty());
    for (int round = 0; round < 2; round++)
        for (u32 i = 0; i < 3000; i++)
            CHECK_EQ(i > 1500 || i + 8 <= 1500, scan->IsOpaque(TexParam(4, i * 8, 0, 0, kColor0Clear)));
}

}
