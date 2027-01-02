// Which objects the core's frame interpolation (GPU3D_HalfCamera) takes for the same one in two scenes: two scenes' commands go in and the
// in-between scene's polygons come out. An object without a partner stays at the new scene's place, a paired one is halfway.
#include <cmath>
#include <initializer_list>
#include <memory>
#include <vector>

#include "GPU3D_HalfCamera.h"
#include "NDS.h"
#include "Test.h"

namespace Tests
{

namespace
{

using namespace melonDS;

// native pixels per unit with the camera below
constexpr double PixelsPerUnit = 12.8;

struct Command
{
    u8 Id;
    std::vector<u32> Words;
};

struct Scene
{
    std::vector<Command> Commands;

    void Add(u8 id, std::initializer_list<u32> words) { Commands.push_back({id, words}); }
    void AddFixed(u8 id, std::initializer_list<double> values)
    {
        Command command {id, {}};
        for (double value : values)
            command.Words.push_back((u32) (s32) std::lround(value * 4096));
        Commands.push_back(command);
    }

    // a still camera 10 units away
    Scene()
    {
        Add(0x60, {0xBFFF0000});
        Add(0x10, {0});
        AddFixed(0x16, {1, 0, 0, 0, 0, 4 / 3.0, 0, 0, 0, 0, -1, -1, 0, 0, -1, 0});
        Add(0x10, {2});
        AddFixed(0x17, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, -10});
        Add(0x13, {5});
    }

    void Texture(u32 texture, u32 palette)
    {
        Add(0x29, {0x1F00C0});
        Add(0x2A, {texture});
        Add(0x2B, {palette});
    }
    void Place(double x, double scaleX = 1, double scaleY = 1)
    {
        AddFixed(0x19, {scaleX, 0, 0, 0, scaleY, 0, 0, 0, 1, x / PixelsPerUnit, 0, 0});
    }
    void PlaceTurned(double degrees, double scale, double depth = 1)
    {
        const double c = scale * std::cos(degrees * M_PI / 180), s = scale * std::sin(degrees * M_PI / 180);
        AddFixed(0x19, {c, s, 0, -s, c, 0, 0, 0, depth, 0, 0, 0});
    }
    void Quads(int count)
    {
        Add(0x40, {1});
        for (int i = 0; i < count; i++)
            for (const auto& [x, y] : {std::pair {-0.5, -0.5}, {0.5, -0.5}, {0.5, 0.5}, {-0.5, 0.5}})
                Add(0x23, {((u32) (s32) (x * 4096) & 0xFFFF) | ((u32) (s32) (y * 4096) << 16), 0});
        Add(0x41, {});
    }
    void EndObject() { Add(0x14, {5}); }
};

constexpr u32 TextureA = 0x0C000100, TextureB = 0x14000900;
constexpr int ModelQuads = 9, SpriteQuads = 1;

Scene Object(double x, int quads, u32 texture = TextureA, u32 palette = 1)
{
    Scene scene;
    scene.Texture(texture, palette);
    scene.Place(x);
    scene.Quads(quads);
    scene.EndObject();
    return scene;
}

class NoRenderer : public Renderer3D
{
public:
    NoRenderer() : Renderer3D(true) {}
    void Reset(GPU&) override {}
    void RenderFrame(GPU&) override {}
    u32* GetLine(int) override { return nullptr; }
    bool CanDrawReplayedScene() const noexcept override { return true; }
};

struct Box
{
    double X;
    double Width;
};

// the boxes the in-between scene's polygons fill, from the middle of the screen; stacked ones once
std::vector<Box> Between(const Scene& from, const Scene& to)
{
    auto nds = std::make_unique<NDS>();
    GPU3D& gpu = nds->GPU.GPU3D;
    gpu.SetCurrentRenderer(std::make_unique<NoRenderer>());
    gpu.GeometryEnabled = gpu.RenderingEnabled = true;
    HalfCamera camera(gpu, 4, true);

    auto finish = [&](const Scene* next)
    {
        gpu.FlushRequest = 0;
        camera.OnVBlank();
        gpu.FlushRequest = 1;
        camera.OnVBlank();
        gpu.NumPolygons = 1;
        camera.OnSwap();
        if (!next)
            return;
        camera.OnSceneStart();
        for (const Command& command : next->Commands)
        {
            if (command.Words.empty())
                camera.Record(command.Id, 0);
            for (u32 word : command.Words)
                camera.Record(command.Id, word);
        }
    };
    // enough scenes for the lock
    for (int i = 0; i < 12; i++)
        finish(&from);
    finish(&to);
    finish(nullptr);

    std::vector<Box> boxes;
    for (u32 i = 0; i < gpu.RenderNumPolygons; i++)
    {
        const Polygon& polygon = *gpu.RenderPolygonRAM[i];
        double left = 1e9, right = -1e9;
        for (u32 k = 0; k < polygon.NumVertices; k++)
        {
            left = std::min(left, polygon.Vertices[k]->FinalPosition[0] - 128.0);
            right = std::max(right, polygon.Vertices[k]->FinalPosition[0] - 128.0);
        }
        const Box box {(left + right) / 2, right - left};
        if (boxes.empty() || boxes.back().X != box.X)
            boxes.push_back(box);
    }
    return boxes;
}

// how wide a square of size units is when it is the average of two turned to both sides of degrees by half of step
double TurnedWidth(double size, double degrees, double step = 0)
{
    const double angle = degrees * M_PI / 180;
    return size * PixelsPerUnit * (std::cos(angle) + std::sin(angle)) * std::cos(step * M_PI / 360);
}

bool IsWide(const std::vector<Box>& boxes, double width)
{
    return !boxes.empty() && std::abs(boxes.back().Width - width) <= 1;
}

bool IsAt(const std::vector<Box>& boxes, std::initializer_list<double> places)
{
    if (boxes.size() != places.size())
        return false;
    for (size_t i = 0; i < boxes.size(); i++)
    {
        if (std::abs(boxes[i].X - places.begin()[i]) > 1)
            return false;
    }
    return true;
}

}

TEST(HalfCameraPair, AWalkingObjectIsHalfway)
{
    CHECK(IsAt(Between(Object(0, SpriteQuads), Object(8, SpriteQuads)), {4}));
    CHECK(IsAt(Between(Object(0, ModelQuads), Object(8, ModelQuads)), {4}));
}

TEST(HalfCameraPair, AJointWithOtherMatrixCommandsIsHalfway)
{
    Scene joint;
    joint.Texture(TextureA, 1);
    joint.AddFixed(0x1C, {0.1, 0, 0});
    joint.AddFixed(0x1B, {1, 1, 1});
    joint.Quads(ModelQuads);
    joint.EndObject();
    CHECK(IsAt(Between(joint, Object(9.3, ModelQuads)), {5.3}));
}

TEST(HalfCameraPair, AJointThatJumpsIsNotHalfway)
{
    auto model = [](double x, bool hasScale)
    {
        Scene scene;
        scene.Texture(TextureA, 1);
        scene.AddFixed(0x1C, {0.5, 0, 0});
        scene.AddFixed(0x1C, {x / PixelsPerUnit, 0, 0});
        if (hasScale)
            scene.AddFixed(0x1B, {1, 1, 1});
        scene.Quads(ModelQuads);
        scene.EndObject();
        return scene;
    };
    CHECK(IsAt(Between(model(0, true), model(40, true)), {46.4}));
    CHECK(IsAt(Between(model(0, true), model(40, false)), {46.4}));
}

TEST(HalfCameraPair, ASpriteWithOtherMatrixCommandsIsAnotherOne)
{
    Scene particle;
    particle.Texture(TextureA, 1);
    particle.AddFixed(0x1C, {0.05, 0, 0});
    particle.AddFixed(0x1B, {0.4, 0.4, 0.4});
    particle.Quads(SpriteQuads);
    particle.EndObject();
    CHECK(IsAt(Between(particle, Object(8, SpriteQuads, TextureA + 0x800, 7)), {8}));
}

TEST(HalfCameraPair, PlacesAfterOtherMatrixCommandsAreNotCompared)
{
    Scene turned;
    turned.Texture(TextureA, 1);
    turned.AddFixed(0x1A, {0, 1, 0, -1, 0, 0, 0, 0, 1});
    turned.AddFixed(0x1C, {5, 0, 0});
    turned.Quads(ModelQuads);
    turned.EndObject();
    CHECK(IsAt(Between(turned, Object(5 * PixelsPerUnit, ModelQuads)), {5 * PixelsPerUnit}));
}

TEST(HalfCameraPair, AFastTurnIsHalfway)
{
    auto limb = [](double degrees, double depth)
    {
        Scene scene;
        scene.Texture(TextureA, 1);
        scene.PlaceTurned(degrees, 4, depth);
        scene.Quads(ModelQuads);
        scene.EndObject();
        return scene;
    };
    CHECK(IsWide(Between(limb(0, 1), limb(35, 1)), TurnedWidth(4, 17.5, 35)));
    CHECK(IsWide(Between(limb(0, 1), limb(60, 1)), TurnedWidth(4, 60)));
    // a flat model whose third axis is rounding
    CHECK(IsWide(Between(limb(0, 1 / 4096.0), limb(6, 0)), TurnedWidth(4, 3, 6)));
}

TEST(HalfCameraPair, AFastTurnOfASkinMatrixIsHalfway)
{
    auto character = [](double degrees)
    {
        Scene scene;
        scene.Texture(TextureA, 1);
        scene.Place(0);
        // the camera's load has to draw most of a scene
        scene.Quads(20 * ModelQuads);
        // NitroSystem's: under an identity projection, and stored for later
        scene.Add(0x10, {0});
        scene.Add(0x11, {});
        scene.Add(0x15, {});
        scene.Add(0x10, {1});
        const double c = 4 * std::cos(degrees * M_PI / 180), s = 4 * std::sin(degrees * M_PI / 180);
        scene.AddFixed(0x17, {c, s, 0, -s, c, 0, 0, 0, 4, 0.5, 0, -10});
        scene.Add(0x10, {0});
        scene.Add(0x12, {1});
        scene.Add(0x10, {2});
        scene.Add(0x13, {6});
        scene.Quads(ModelQuads);
        scene.EndObject();
        return scene;
    };
    CHECK(IsWide(Between(character(20), character(75)), TurnedWidth(4, 47.5, 55)));
    CHECK(IsWide(Between(character(0), character(60)), TurnedWidth(4, 60)));
}

TEST(HalfCameraPair, AFlippedNarrowAxisIsNotFlat)
{
    auto sprite = [](double scaleX)
    {
        Scene scene;
        scene.Texture(TextureA, 1);
        scene.Place(0, scaleX, 3);
        scene.Quads(SpriteQuads);
        scene.EndObject();
        return scene;
    };
    const std::vector<Box> boxes = Between(sprite(1), sprite(-1));
    CHECK(boxes.size() == 1);
    CHECK(std::abs(boxes[0].Width - PixelsPerUnit) <= 1);
}

TEST(HalfCameraPair, ABlinkKeepsTheModel)
{
    auto character = [](double x, u32 eyes, u32 eyesPalette)
    {
        Scene scene;
        scene.Place(x);
        scene.Texture(TextureA, 1);
        scene.Quads(ModelQuads);
        scene.Texture(eyes, eyesPalette);
        scene.Quads(SpriteQuads);
        scene.EndObject();
        return scene;
    };
    CHECK(IsAt(Between(character(0, TextureA + 0x100, 2), character(8, TextureB, 3)), {4}));
}

TEST(HalfCameraPair, AModelInOtherTexturesIsAnotherOne)
{
    CHECK(IsAt(Between(Object(0, ModelQuads), Object(6, ModelQuads, TextureB, 7)), {6}));
}

TEST(HalfCameraPair, AFallingModelIsHalfway)
{
    CHECK(IsAt(Between(Object(0, ModelQuads), Object(14, ModelQuads)), {7}));
    CHECK(IsAt(Between(Object(0, SpriteQuads), Object(14, SpriteQuads)), {14}));
}

TEST(HalfCameraPair, AFastRowOfModelsDoesNotTakeItsNeighbors)
{
    auto row = [](std::initializer_list<double> places)
    {
        Scene scene;
        for (double x : places)
        {
            scene.Texture(TextureA, 1);
            scene.Place(x);
            scene.Quads(ModelQuads);
            scene.EndObject();
        }
        return scene;
    };
    CHECK(IsAt(Between(row({-60, -30, 0, 30}), row({-44, -14, 16, 46})), {-44, -14, 16, 46}));
    // one stands where the other was, so only the other two seem to move
    CHECK(IsAt(Between(row({0, 8}), row({8, 16})), {8, 16}));
}

}
