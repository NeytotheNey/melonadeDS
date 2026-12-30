// The core's VkTextureSets and what BuildVkScene makes of it, with made polygons and textures and no GPU
#include <cstring>
#include <initializer_list>
#include <memory>
#include <vector>

#include "GPU3D_Vulkan_Scene.h"
#include "GPU3D_Vulkan_TexSets.h"
#include "Test.h"

namespace Tests
{

namespace
{

using namespace melonDS;

constexpr u32 kOpaque = 31 << 16, kHalf = 16 << 16;

// Textures 0 to 7: 8 x 8 texels with a palette of 16 colors, each in 512-byte chunks of its own.
constexpr u32 TexParam(u32 texture) { return (texture * 0x400 >> 3) | (3 << 26); }
constexpr u32 TexPalette(u32 texture) { return texture * 0x400 >> 4; }

struct Frames
{
    std::vector<u8> Texture = std::vector<u8>(512*1024), Palette = std::vector<u8>(128*1024);
    std::vector<std::unique_ptr<Vertex[]>> Vertices;
    std::vector<std::unique_ptr<Polygon>> Polygons;
    std::vector<const Polygon*> List;
    u16 Toon[32] {}, Edge[8] {};
    u8 FogDensity[34] {};
    VkSceneInput Input;
    VkTextureDirty Dirty;
    VkTextureSets Sets;
    std::unique_ptr<VkScene> Scene = std::make_unique<VkScene>();

    Frames()
    {
        for (u32 i = 0; i < 8; i++)
            Texture[i * 0x400] = (u8)(i + 1);
        Input.DispCnt = 1<<0;
    }

    // a rectangle with a texture, or without one for -1
    Polygon& Add(int texture, int x0, int y0, int x1, int y1, u32 attr = kOpaque)
    {
        auto polygon = std::make_unique<Polygon>();
        auto vertices = std::make_unique<Vertex[]>(4);
        const int corners[4][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        for (const auto& corner : corners)
        {
            Vertex& vertex = vertices[polygon->NumVertices];
            vertex.FinalPosition[0] = corner[0];
            vertex.FinalPosition[1] = corner[1];
            polygon->FinalW[polygon->NumVertices] = 0x1000;
            polygon->Vertices[polygon->NumVertices++] = &vertex;
        }
        polygon->Attr = attr;
        polygon->Translucent = attr == kHalf;
        if (texture >= 0)
        {
            polygon->TexParam = TexParam(texture);
            polygon->TexPalette = TexPalette(texture);
        }
        Vertices.push_back(std::move(vertices));
        Polygons.push_back(std::move(polygon));
        List.push_back(Polygons.back().get());
        return *Polygons.back();
    }

    void SetByte(std::vector<u8>& memory, u32 address)
    {
        memory[address] ^= 0x55;
        if (&memory == &Texture)
            Dirty.Texture[address / 512] = Dirty.TextureChanged = true;
        else
            Dirty.Palette[address / 512] = Dirty.PaletteChanged = true;
    }

    // a frame that only syncs the texture memory
    void Sync()
    {
        Sets.BeginFrame(Texture.data(), Palette.data(), Dirty);
        Dirty = {};
    }

    // and a drawn one, as VulkanRenderer does it
    const VkScene& Draw()
    {
        Sync();
        Sets.BeginScene();
        Input.Polygons = List.data();
        Input.NumPolygons = (u32)List.size();
        Input.ToonTable = Toon;
        Input.EdgeTable = Edge;
        Input.FogDensityTable = FogDensity;
        Input.Sets = Sets.IsActive() ? &Sets : nullptr;
        BuildVkScene(Input, *Scene);
        return *Scene;
    }

    u32 Hash(u32 texture)
    {
        return GLTexHashes().Hash(Texture.data(), Palette.data(), TexParam(texture), TexPalette(texture));
    }
};

using SetFunction = void (VkTextureSets::*)(const u32*, u32);
void Set(VkTextureSets& sets, SetFunction function, std::initializer_list<u32> hashes)
{
    (sets.*function)(hashes.begin(), (u32)hashes.size());
}

bool Draws(const VkScene& scene, std::initializer_list<const Polygon*> polygons)
{
    if (scene.NumPolygons != polygons.size())
        return false;
    u32 i = 0;
    for (const Polygon* polygon : polygons)
        if (scene.Polygons[i++].PolyData != polygon)
            return false;
    return true;
}

}

TEST(VulkanTextureSets, leavesOutHiddenPolygons)
{
    Frames frames;
    const Polygon& shadow = frames.Add(0, 0, 0, 8, 8, kHalf);
    const Polygon& plain = frames.Add(-1, 0, 0, 8, 8);
    const Polygon& house = frames.Add(1, 0, 0, 8, 8);
    const Polygon& window = frames.Add(2, 0, 0, 8, 8, kHalf);
    CHECK(Draws(frames.Draw(), {&shadow, &plain, &house, &window}));
    CHECK(!frames.Sets.IsActive() && frames.Scene->FirstTranslucent == 0);

    Set(frames.Sets, &VkTextureSets::SetHidden, {frames.Hash(0), frames.Hash(1)});
    CHECK(Draws(frames.Draw(), {&plain, &window}));
    CHECK_EQ(1, frames.Scene->FirstTranslucent);
    CHECK_EQ(8, (int)frames.Scene->NumVertices);

    // no texture is one while DISP3DCNT turns them off
    frames.Input.DispCnt = 0;
    CHECK(Draws(frames.Draw(), {&shadow, &plain, &house, &window}));

    frames.Input.DispCnt = 1<<0;
    Set(frames.Sets, &VkTextureSets::SetHidden, {});
    CHECK(Draws(frames.Draw(), {&shadow, &plain, &house, &window}));
    CHECK(!frames.Sets.IsActive());
}

TEST(VulkanTextureSets, aSceneWithAllHiddenKeepsItsPasses)
{
    Frames frames;
    frames.Add(0, 0, 0, 8, 8).WBuffer = true;
    frames.Add(0, 0, 0, 8, 8, kHalf).WBuffer = true;
    Set(frames.Sets, &VkTextureSets::SetHidden, {frames.Hash(0)});
    frames.Input.DispCnt = 1<<0 | 1<<5 | 1<<7;
    const VkScene& scene = frames.Draw();
    CHECK(scene.NumPolygons == 0 && scene.NumVertices == 0 && scene.NumIndices == 0 && scene.FirstTranslucent == -1);
    // as OpenGL, which goes by the polygons sent: fog runs, and edge marking only without EdgeSkip
    CHECK(scene.HasPolygons && scene.WBuffer && scene.FogPass && !scene.EdgeMark && !scene.EdgePass);
    frames.Input.EdgeSkip = false;
    CHECK(frames.Draw().EdgePass && !scene.EdgeMark);

    // a hidden opaque polygon doesn't count for edge marking next to a translucent one
    frames.Input.EdgeSkip = true;
    frames.Add(1, 0, 0, 8, 8, kHalf);
    CHECK(frames.Draw().NumPolygons == 1 && !scene.EdgeMark && !scene.EdgePass);
}

TEST(VulkanTextureSets, hiddenWinsOverUiOverLight)
{
    Frames frames;
    for (int i = 0; i < 5; i++)
        frames.Add(i, 0, 0, 8, 8);
    Set(frames.Sets, &VkTextureSets::SetHidden, {frames.Hash(0)});
    Set(frames.Sets, &VkTextureSets::SetUi, {frames.Hash(0), frames.Hash(1), frames.Hash(2)});
    Set(frames.Sets, &VkTextureSets::SetLight, {frames.Hash(0), frames.Hash(1), frames.Hash(3)});
    const VkScene& scene = frames.Draw();
    CHECK_EQ(4, (int)scene.NumPolygons);
    CHECK(scene.Polygons[0].Ui && !scene.Polygons[0].Light);
    CHECK(scene.Polygons[1].Ui && !scene.Polygons[1].Light);
    CHECK(!scene.Polygons[2].Ui && scene.Polygons[2].Light);
    CHECK(!scene.Polygons[3].Ui && !scene.Polygons[3].Light);
    // the bits the fragment shader makes its depth tags from
    const auto bits = [&](int i) { return scene.Vertices[scene.Indices[scene.Polygons[i].FirstIndex]].Attr & (kVkVtxAttrUi | kVkVtxAttrLight); };
    CHECK(bits(0) == kVkVtxAttrUi && bits(1) == kVkVtxAttrUi && bits(2) == kVkVtxAttrLight && bits(3) == 0);
}

TEST(VulkanTextureSets, theBiggestPolygonIsTheFocus)
{
    Frames frames;
    const auto add = [&frames](int texture, int width, int height, s32 z) {
        frames.Add(texture, 10, 10, 10 + width, 10 + height).FinalZ[0] = z;
    };
    add(0, 4, 4, 100);
    add(1, 8, 8, 200);
    add(0, 8, 8, 300);
    add(2, 90, 90, 400);
    add(3, 80, 80, 500);
    add(4, 70, 70, 600);
    frames.Draw();
    CHECK(!frames.Sets.GetFocus().Found);

    // the first of the same size; a hidden or UI texture never is, a light one can be
    Set(frames.Sets, &VkTextureSets::SetFocus, {frames.Hash(0), frames.Hash(1), frames.Hash(3), frames.Hash(4)});
    Set(frames.Sets, &VkTextureSets::SetHidden, {frames.Hash(3)});
    Set(frames.Sets, &VkTextureSets::SetUi, {frames.Hash(4)});
    Set(frames.Sets, &VkTextureSets::SetLight, {frames.Hash(1)});
    frames.Draw();
    CHECK(frames.Sets.GetFocus().Found && frames.Scene->Polygons[1].Light);
    CHECK_EQ(200, (int)frames.Sets.GetFocus().Depth);

    // a frame that isn't drawn keeps it, and the next scene starts over
    frames.Sync();
    CHECK(frames.Sets.GetFocus().Found);
    frames.List.resize(1);
    frames.Draw();
    CHECK_EQ(100, (int)frames.Sets.GetFocus().Depth);
    frames.List.clear();
    frames.Draw();
    CHECK(!frames.Sets.GetFocus().Found);
}

TEST(VulkanTextureSets, listsEachTextureOnce)
{
    Frames frames;
    frames.Add(0, 10, 20, 30, 40, kOpaque | 0x2A000000);
    frames.Add(-1, 0, 0, 200, 100);
    frames.Add(1, 0, 0, 8, 8);
    frames.Add(0, 5, 30, 15, 60, kHalf).TexParam |= 3 << 16 | 1 << 30;  // repeats and a texcoord transform aren't the texture's
    frames.Add(2, 0, 0, 8, 8).Degenerate = true;
    CHECK(!frames.Sets.GetList());
    frames.Sets.SetListing(true);
    Set(frames.Sets, &VkTextureSets::SetHidden, {frames.Hash(1)});
    Set(frames.Sets, &VkTextureSets::SetLight, {frames.Hash(0)});
    Set(frames.Sets, &VkTextureSets::SetFocus, {frames.Hash(0)});
    frames.Draw();

    const TextureList& list = *frames.Sets.GetList();
    CHECK_EQ(1, (int)list.Frames);
    CHECK_EQ(2, (int)list.Entries.size());
    const TextureListEntry& entry = list.Entries[0];
    CHECK(entry.Hash == frames.Hash(0) && entry.TexParam == TexParam(0) && entry.TexPalette == TexPalette(0));
    CHECK(entry.Polygons == 2 && entry.Translucent == 1 && entry.Alpha == 31 && entry.PolygonId == 0x2A);
    CHECK(entry.Box[0] == 5 && entry.Box[1] == 20 && entry.Box[2] == 30 && entry.Box[3] == 60);
    CHECK(!entry.Hidden && entry.Light && !entry.Ui && entry.Focus);
    CHECK(list.Entries[1].Hash == frames.Hash(1) && list.Entries[1].Hidden && !list.Entries[1].Light);

    // asking again keeps it, and a frame without polygons lists none
    frames.Sets.SetListing(true);
    frames.List.clear();
    frames.Draw();
    CHECK(frames.Sets.GetList() == &list && list.Frames == 2 && list.Entries.empty());
    frames.Sets.SetListing(false);
    CHECK(!frames.Sets.GetList());
}

TEST(VulkanTextureSets, followsTheTexturesAndPalettes)
{
    Frames frames;
    const Polygon& polygon = frames.Add(1, 0, 0, 8, 8);
    const auto hides = [&frames] { return frames.Draw().NumPolygons == 0; };
    const u32 hash = frames.Hash(1);
    Set(frames.Sets, &VkTextureSets::SetHidden, {hash});
    CHECK(hides());

    // its last texel's byte and its last color
    for (const auto& [memory, address] : {std::pair(&frames.Texture, 0x400u + 31), std::pair(&frames.Palette, 0x400u + 31)})
    {
        frames.SetByte(*memory, address);
        CHECK(frames.Hash(1) != hash && !hides());
        frames.SetByte(*memory, address);
        CHECK(frames.Hash(1) == hash && hides());
        // also when the frame it changed in wasn't drawn
        frames.SetByte(*memory, address);
        frames.Sync();
        CHECK(!hides());
        frames.SetByte(*memory, address);
        frames.Sync();
        CHECK(hides());
        // the chunks next to it are other textures'
        frames.SetByte(*memory, 0x200);
        frames.SetByte(*memory, 0x600);
        CHECK(hides());
    }

    // what changed while there was no set counts too
    Set(frames.Sets, &VkTextureSets::SetHidden, {});
    CHECK(Draws(frames.Draw(), {&polygon}));
    frames.SetByte(frames.Texture, 0x400);
    frames.Sync();
    Set(frames.Sets, &VkTextureSets::SetHidden, {hash});
    CHECK(!hides());
}

TEST(VulkanTextureSets, aChangedSetWantsADraw)
{
    for (const SetFunction function : {&VkTextureSets::SetHidden, &VkTextureSets::SetLight, &VkTextureSets::SetUi, &VkTextureSets::SetFocus})
    {
        Frames frames;
        Set(frames.Sets, function, {});
        CHECK(!frames.Sets.HasChanged());
        Set(frames.Sets, function, {1, 2});
        // until a scene is drawn, not only synced
        frames.Sync();
        CHECK(frames.Sets.HasChanged());
        frames.Draw();
        Set(frames.Sets, function, {1, 2});
        CHECK(!frames.Sets.HasChanged());

        // back before a draw is the same set again, but the draw comes, as in GL
        Set(frames.Sets, function, {1});
        Set(frames.Sets, function, {1, 2});
        CHECK(frames.Sets.HasChanged());
        frames.Draw();
        CHECK(!frames.Sets.HasChanged());

        // and none at all also needs only one
        Set(frames.Sets, function, {});
        CHECK(frames.Sets.HasChanged());
        frames.Draw();
        CHECK(!frames.Sets.HasChanged() && !frames.Sets.IsActive());
    }
}

TEST(VulkanTextureSets, keepsAsManyHashesAsOpenGL)
{
    Frames frames;
    for (int i = 0; i < 2; i++)
        frames.Add(i, 0, 0, 8, 8);
    std::vector<u32> hashes(MaxHiddenTextures + 1, 1);
    hashes[MaxHiddenTextures - 1] = frames.Hash(0);
    hashes[MaxHiddenTextures] = frames.Hash(1);
    frames.Sets.SetHidden(hashes.data(), (u32)hashes.size());
    CHECK(Draws(frames.Draw(), {frames.List[1]}));
}

}
