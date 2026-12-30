// The compute renderer's work buffers when the size of its view changes, which looking around does (built with -fno-access-control)

// before Test.h, whose TEST the JIT's emitter has a function of
#include "NDS.h"

#include <filesystem>
#include <memory>

#include "GPU3D_Compute.h"
#include "GpuTest.h"
#include "PlatformOGL.h"

using namespace melonDS;

namespace Tests
{

namespace
{

// a 342 wide view, and the one that looking around makes of it
constexpr WideMelon::ViewPlace kSmallView {342, 0, 0, 0};
constexpr WideMelon::ViewPlace kLookView {548, 48, 60, 0};

class WorkBuffers
{
public:
    explicit WorkBuffers(int scale) : Scale(scale) {}
    ~WorkBuffers()
    {
        ComputeWorkRooms::SetPath("");
        std::error_code error;
        std::filesystem::remove(RoomsPath, error);
    }

    bool Create()
    {
        if (!HasContext())
            return false;
        // as a new process with an empty file of rooms
        std::error_code error;
        std::filesystem::remove(RoomsPath, error);
        ComputeWorkRooms::SetPath("");
        ComputeWorkRooms::SetPath(RoomsPath.string());
        return Restart();
    }

    // A new renderer at the small view, with the rooms remembered so far.
    bool Restart()
    {
        Renderer = ComputeRenderer::New();
        if (!Renderer)
            return false;
        Renderer->UseRooms = true;
        Renderer->RoomGameCode = 1;
        return Resize(kSmallView);
    }

    bool Resize(const WideMelon::ViewPlace& view)
    {
        Renderer->ResizeTargets(Scale, false, view);
        for (int current = 0, count = 0; Renderer->NeedsShaderCompile();)
            Renderer->ShaderCompileStep(current, count);
        return Renderer->MissingPrograms == 0;
    }

    int StartTiles() const { return Renderer->TilesPerLine * Renderer->TileLines * 6; }

    // Whether the buffers have the storage these targets need.
    bool HaveStorage() const
    {
        const ComputeRenderer::ComputeWorkSizes sizes = Renderer->ComputeWorkBytes();
        return SizeOf(Renderer->FinalTileMemory) >= sizes.FinalTile && SizeOf(Renderer->BinResultMemory) >= sizes.BinResult
            && SizeOf(Renderer->WorkDescMemory) >= sizes.WorkDesc;
    }

    std::unique_ptr<ComputeRenderer> Renderer;

private:
    static s64 SizeOf(GLuint buffer)
    {
        GLint64 size = 0;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
        glGetBufferParameteri64v(GL_SHADER_STORAGE_BUFFER, GL_BUFFER_SIZE, &size);
        return size;
    }

    const int Scale;
    const std::filesystem::path RoomsPath = std::filesystem::temp_directory_path() / "melonade-compute-rooms.bin";
};

}

// The tile memory of a look stays for the smaller view after it, but only what that view made room for is remembered as its own.
TEST(ComputeWorkBuffers, ALooksRoomIsNotTheSmallViews)
{
    for (int scale : {2, 3, 4, 5, 6})
    {
        // without a grow in the look its room is no whole number of the small view's steps at some scales
        for (bool growsInLook : {false, true})
        {
            WorkBuffers buffers(scale);
            CHECK(buffers.Create());
            CHECK(buffers.Resize(kLookView));
            ComputeRenderer& renderer = *buffers.Renderer;
            if (growsInLook)
                renderer.GrowWorkBuffers((u32)renderer.MaxWorkTiles, 1);
            const int lookRoom = renderer.WorkTileRoom;
            CHECK(buffers.Resize(kSmallView));
            CHECK_EQ(lookRoom, renderer.WorkTileRoom);

            int tiles = 0, spans = 0;
            CHECK(!ComputeWorkRooms::Find(renderer.RoomKey(), tiles, spans));
            renderer.GrowWorkBuffers(1, (u32)renderer.XSpanRoom + 1);
            CHECK(ComputeWorkRooms::Find(renderer.RoomKey(), tiles, spans));
            CHECK_EQ(renderer.XSpanRoom, spans);

            // the next start of the game
            CHECK(buffers.Restart());
            CHECK_EQ(buffers.StartTiles(), buffers.Renderer->WorkTileRoom);
            CHECK_EQ(spans, buffers.Renderer->XSpanRoom);
        }
    }
}

// A grow at the small view is remembered as before, also after a look.
TEST(ComputeWorkBuffers, AGrowIsRemembered)
{
    WorkBuffers buffers(3);
    CHECK(buffers.Create());
    ComputeRenderer& renderer = *buffers.Renderer;
    renderer.GrowWorkBuffers((u32)buffers.StartTiles() + 1, 1);
    CHECK(renderer.WorkTileRoom > buffers.StartTiles());
    int tiles = 0, spans = 0;
    CHECK(ComputeWorkRooms::Find(renderer.RoomKey(), tiles, spans));
    CHECK_EQ(renderer.WorkTileRoom, tiles);
    CHECK_EQ(tiles, renderer.RememberedWorkTiles);
}

// Storage that the GPU had no memory for doesn't count as there: not in the smaller view after it, and not when it's tried again.
TEST(ComputeWorkBuffers, AFailedAllocationIsMadeAgain)
{
    for (bool isSameView : {false, true})
    {
        WorkBuffers buffers(2);
        CHECK(buffers.Create());
        CHECK(buffers.HaveStorage());
        const PFNGLBUFFERDATAPROC bufferData = pcgl_glBufferData;
        pcgl_glBufferData = [](GLenum, GLsizeiptr, const void*, GLenum) {};
        CHECK(buffers.Resize(kLookView));
        pcgl_glBufferData = bufferData;
        CHECK(!buffers.Renderer->ComputeWorkAlloc);
        CHECK(!buffers.HaveStorage());

        // the retry of a later render, or the end of the look
        if (isSameView)
            buffers.Renderer->AllocComputeWork();
        else
            CHECK(buffers.Resize(kSmallView));
        CHECK(buffers.Renderer->ComputeWorkAlloc);
        CHECK(buffers.HaveStorage());
    }
}

}
