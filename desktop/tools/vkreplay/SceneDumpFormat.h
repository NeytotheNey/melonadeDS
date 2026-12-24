// One drawn 3D frame as a file: a renderer's input, what OpenGL made from it, and the images it drew.
// Self-contained: only the standard library. Little endian, plain structs, 4-byte members, no pointers.
//
// The file is a FileHeader, then chunks until one with tag End. A chunk is a ChunkHeader, then Count elements of ElemSize
// bytes, then zeros up to a multiple of 8. Readers skip tags they don't know.
//
// State enums have the values of the Vulkan enums of the same meaning (VkCompareOp, VkStencilOp, VkBlendFactor, VkBlendOp).

#ifndef SCENEDUMPFORMAT_H
#define SCENEDUMPFORMAT_H

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace SceneDump
{

constexpr char kMagic[8] = {'D', 'S', '3', 'D', 'S', 'C', 'N', '\0'};
constexpr uint32_t kVersion = 1;

constexpr uint32_t MakeTag(char a, char b, char c, char d)
{
    return (uint32_t)(uint8_t)a | (uint32_t)(uint8_t)b << 8 | (uint32_t)(uint8_t)c << 16 | (uint32_t)(uint8_t)d << 24;
}

struct FileHeader
{
    char Magic[8];
    uint32_t Version;
    uint32_t Reserved;
};

struct ChunkHeader
{
    uint32_t Tag;
    uint32_t Index;    // tells chunks of one tag apart: an image's ImageIndex(stage, kind), else 0
    uint32_t ElemSize;
    uint32_t Count;
};

enum Tag : uint32_t
{
    // about the dump
    Tag_Meta = MakeTag('M', 'E', 'T', 'A'),        // char[], UTF-8 "key=value" lines
    // a renderer's input
    Tag_View = MakeTag('V', 'I', 'E', 'W'),        // View
    Tag_Switches = MakeTag('S', 'W', 'C', 'H'),    // Switches
    Tag_Registers = MakeTag('R', 'E', 'G', 'S'),   // Registers
    Tag_Polygons = MakeTag('P', 'O', 'L', 'Y'),    // Polygon[], the frame's whole list in render order, degenerate ones too
    Tag_Vertices = MakeTag('V', 'E', 'R', 'T'),    // Vertex[], each once; polygons of a strip share them
    Tag_Texture = MakeTag('T', 'E', 'X', 'M'),     // uint8_t[512 KB], flat texture memory
    Tag_Palette = MakeTag('T', 'P', 'A', 'L'),     // uint8_t[128 KB], flat texture palette memory (the last 32 KB is never mapped)
    Tag_TextureDirty = MakeTag('T', 'D', 'R', 'T'), // uint64_t[], a bit per 512 bytes of Tag_Texture changed since the last drawn frame
    Tag_PaletteDirty = MakeTag('P', 'D', 'R', 'T'), // uint64_t[], the same for Tag_Palette
    // what OpenGL made from it
    Tag_DrawPolygons = MakeTag('G', 'P', 'O', 'L'), // DrawPolygon[], the polygons drawn, in order
    Tag_GLVertices = MakeTag('G', 'V', 'T', 'X'),  // 28 bytes a vertex
    Tag_GLEdgeInfo = MakeTag('G', 'E', 'I', 'N'),  // uint32_t a vertex; missing when the frame has no edge data
    Tag_GLEdges = MakeTag('G', 'E', 'D', 'G'),     // float[4] an edge; missing when the frame has no edge data
    Tag_GLIndices = MakeTag('G', 'I', 'D', 'X'),   // uint16_t[], the polygons' and then the skirts'
    Tag_GLConfig = MakeTag('G', 'C', 'F', 'G'),    // the uniform block, 1232 bytes, std140
    Tag_Draws = MakeTag('D', 'R', 'A', 'W'),       // Draw[], in order
    // what it drew
    Tag_Image = MakeTag('I', 'M', 'A', 'G'),       // a pixel an element, row 0 first; Index is ImageIndex(stage, kind)
    Tag_Capture = MakeTag('C', 'A', 'P', 'T'),     // uint32_t[256 * 192], the final color's native area, nearest, as display capture reads it
    Tag_End = MakeTag('E', 'N', 'D', ' '),
};

// ---- input

struct View
{
    int32_t Scale;
    int32_t ScreenW, ScreenH;       // the targets, in pixels
    int32_t TargetWidth;            // and in DS pixels
    int32_t TargetMargin;           // rows added above and below the 192
    int32_t TargetShiftX, TargetShiftY;
    int32_t TargetLeft, TargetTop;  // DS pixels left of native column 0 and above DS line 0
    // the view the polygons were built for
    int32_t RenderViewWidth, RenderViewMargin, RenderViewShiftX, RenderViewShiftY;
    // what OpenGL worked out from those
    uint32_t WideFrame, WideFrameY;
    int32_t WideXAdjust, WideYAdjust; // 1/16 DS pixels
    int32_t FrameMargin, FrameTop;
    int32_t PosFrac;
    uint32_t PosSub, PosGrow;
    uint32_t MaxPolygons, MaxVertices; // the core's list capacities
};

struct Switches
{
    // as asked for
    int32_t Seams, EdgeMark, EdgeFast, EdgeSkip, ClearFast, TransSkip, NoDiscard, TexCache, TexProbe, BufOrphan;
    uint32_t ShadowMaskLineClear, ShadowMaskDepthTest, EqualDepthMargin;
    uint32_t BetterPolygons;
    uint32_t DepthWanted;
    // the frame's edge marking mode after OpenGL's own checks: 0 when nothing opaque is drawn
    int32_t EdgeMarkUsed;
};

struct Registers
{
    uint32_t DispCnt;
    uint32_t AlphaRef;
    uint32_t ClearAttr1, ClearAttr2;
    uint32_t FogColor, FogOffset, FogShift;
    uint32_t ToonTable[32];
    uint32_t EdgeTable[8];
    uint32_t FogDensityTable[34];
    uint32_t NumPolygons;           // the length of Tag_Polygons
    uint32_t DispCapCnt;            // 2D engine A's DISPCAPCNT when the frame was drawn
    uint32_t XPos;                  // BG0HOFS, which the compositor applies
};

struct Vertex
{
    int32_t Position[4];
    int32_t Color[3];
    int32_t TexCoords[2];
    uint32_t Clipped;
    int32_t FinalPosition[2];
    int32_t FinalColor[3];
    int32_t HiresPosition[2];
};

struct Polygon
{
    uint32_t NumVertices;
    uint32_t Vertices[10];          // into Tag_Vertices
    int32_t FinalZ[10];
    int32_t FinalW[10];
    uint32_t WBuffer, PreciseDepth;
    uint32_t Attr, TexParam, TexPalette;
    uint32_t Degenerate, FacingView, Translucent, IsShadowMask, IsShadow;
    uint32_t Type;                  // 0 polygon, 1 line
    uint32_t VTop, VBottom;
    int32_t YTop, YBottom, XTop, XBottom;
    uint32_t SortKey;
    uint32_t Camera;
};

// ---- OpenGL's draw list

enum Topology : uint32_t { Topology_Triangles, Topology_Lines };

struct DrawPolygon
{
    uint32_t Polygon;               // into Tag_Polygons
    uint32_t FirstIndex, NumIndices;
    uint32_t FirstSkirtIndex, NumSkirtIndices;
    uint32_t Topology;
    uint32_t RenderKey;
    uint32_t TexWord;
};

enum Pass : uint32_t
{
    Pass_Clear,         // the clear plane
    Pass_Opaque,
    Pass_Skirt,
    Pass_Clear0,        // translucent against a clear plane with alpha 0
    Pass_Translucent,   // with the shadow masks and shadows
    Pass_Edge,
    Pass_Fog,
    Pass_Count,
};

enum DrawKind : uint32_t
{
    Draw_Indexed,       // First and Count are indices of Tag_GLIndices
    Draw_Quad,          // two triangles over the whole target
    Draw_ClearTargets,  // Clear* into every target, with no masks or tests
    Draw_ClearStencil,  // ClearStencil through the stencil write mask, inside the scissor
};

enum Program : uint32_t
{
    Program_None,       // the clears
    Program_Scene,
    Program_ClearPlain,
    Program_ClearBitmap,
    Program_Edge,
    Program_Fog,
};

enum RenderMode : uint32_t { RenderMode_Opaque, RenderMode_Translucent, RenderMode_ShadowMask };

enum Compare : uint32_t { Compare_Never, Compare_Less, Compare_Equal, Compare_LessEqual, Compare_Greater, Compare_NotEqual, Compare_GreaterEqual, Compare_Always };

enum StencilOp : uint32_t { Stencil_Keep, Stencil_Zero, Stencil_Replace, Stencil_IncrClamp, Stencil_DecrClamp, Stencil_Invert, Stencil_IncrWrap, Stencil_DecrWrap };

enum Blend : uint32_t
{
    Blend_Zero, Blend_One, Blend_SrcColor, Blend_OneMinusSrcColor, Blend_DstColor, Blend_OneMinusDstColor, Blend_SrcAlpha,
    Blend_OneMinusSrcAlpha, Blend_DstAlpha, Blend_OneMinusDstAlpha, Blend_ConstantColor, Blend_OneMinusConstantColor,
    Blend_ConstantAlpha, Blend_OneMinusConstantAlpha, Blend_SrcAlphaSaturate,
};

enum BlendOp : uint32_t { BlendOp_Add, BlendOp_Subtract, BlendOp_ReverseSubtract, BlendOp_Min, BlendOp_Max };

constexpr uint32_t kUnknown = 0xFFFFFFFF; // a GL value without a name here

struct TargetBlend
{
    uint32_t Enable;
    uint32_t SrcColor, DstColor, ColorOp;
    uint32_t SrcAlpha, DstAlpha, AlphaOp;
    uint32_t WriteMask;             // bits 0 to 3: R, G, B, A
};

// Read back from GL right before the draw, not what the renderer thinks it set.
struct Draw
{
    uint32_t Pass, Kind;
    uint32_t Program;
    uint32_t WBuffer, RenderMode;   // Program_Scene's variant
    uint32_t EdgeVariant;           // 0 no edge marking, 1 edges from Tag_GLEdges, 2 from flat varyings
    uint32_t NoDiscard, FullTwin;   // the variants v1 leaves out, 0 with the switches these dumps use
    uint32_t Topology;
    uint32_t First, Count;
    int32_t FirstPolygon;           // into Tag_DrawPolygons, -1 for a draw of no polygon
    uint32_t NumPolygons;
    float DepthBias;                // Program_Scene's uDepthBias
    uint32_t AnyPassed;             // 1 when a sample passed the depth and stencil tests, 0 when none did; clears: 1

    uint32_t DepthTest, DepthWrite, DepthCompare;
    uint32_t StencilTest, StencilCompare, StencilRef, StencilReadMask;
    uint32_t StencilFail, StencilDepthFail, StencilPass, StencilWriteMask;
    TargetBlend Blend[2];           // color, attributes
    float BlendConstant[4];
    uint32_t CullFace;
    int32_t Viewport[4];
    uint32_t ScissorTest;
    int32_t Scissor[4];             // x, y, width, height

    // the clears: what they write, targets first
    float ClearColor[4], ClearAttr[4];
    float ClearDepth;
    uint32_t ClearStencil;

    // Program_ClearPlain's uniforms: color, depth, polygon ID, fog flag
    uint32_t PlainColor[4], PlainDepth, PlainPolyID, PlainFog;
    // Program_ClearBitmap's: scale, offset, polygon ID
    int32_t BitmapScale, BitmapOffset[2];
    uint32_t BitmapPolyID;
    // Program_Edge's
    int32_t EdgeScale;
    float EdgeDepthUnbias;
    int32_t EdgeClearPolyID;
    float EdgeClearDepth;
    int32_t EdgeFast;
};

// ---- images

enum Stage : uint32_t
{
    Stage_Clear,        // after the clear plane
    Stage_Opaque,       // after the opaque polygons and their skirts
    Stage_Clear0,       // after Pass_Clear0; only with a translucent polygon and clear alpha 0
    Stage_Translucent,  // also in frames without a translucent polygon, then the same as Stage_Opaque
    Stage_Edge,         // after edge marking; only in frames that have both it and fog
    Stage_Final,        // after edge marking and fog; the only one besides Stage_Clear in a frame without polygons
    Stage_Count,
};

enum ImageKind : uint32_t
{
    Image_Color,        // uint32_t, bytes R, G, B, A; with red and blue swapped, as GL's target holds them
    Image_Attr,         // uint32_t, bytes R, G, B, A: opaque polygon ID / 63, edge flag, fog flag, unused
    Image_Depth,        // float, as a shader samples the 24-bit depth
    Image_Stencil,      // uint8_t
    Image_Count,
};

constexpr uint32_t ImageIndex(uint32_t stage, uint32_t kind) { return stage << 8 | kind; }

// Image_Depth's value in a 24-bit depth buffer
inline uint32_t Depth24(float depth) { return (uint32_t)std::llround((double)depth * 16777215.0); }

static_assert(sizeof(FileHeader) == 16 && sizeof(ChunkHeader) == 16);
static_assert(sizeof(View) == 24 * 4 && sizeof(Switches) == 16 * 4 && sizeof(Registers) == 84 * 4);
static_assert(sizeof(Vertex) == 17 * 4 && sizeof(Polygon) == 50 * 4 && sizeof(DrawPolygon) == 8 * 4 && sizeof(Draw) == 82 * 4);

// ---- files

// Writes chunks as they come. After a failed write the rest does nothing and Finish returns false.
class Writer
{
public:
    Writer() = default;
    Writer(const Writer&) = delete;
    Writer& operator=(const Writer&) = delete;
    ~Writer() { if (File) fclose(File); }

    bool Open(const std::string& path)
    {
        if (File) return false;
        File = fopen(path.c_str(), "wb");
        Ok = File != nullptr;
        FileHeader header {{}, kVersion, 0};
        memcpy(header.Magic, kMagic, sizeof(kMagic));
        Write(&header, sizeof(header));
        return Ok;
    }

    template <typename T>
    void Chunk(uint32_t tag, const T* data, size_t count, uint32_t index = 0)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        ChunkBytes(tag, data, sizeof(T), count, index);
    }

    void ChunkBytes(uint32_t tag, const void* data, size_t elemSize, size_t count, uint32_t index = 0)
    {
        if (elemSize > UINT32_MAX || count > UINT32_MAX) { Ok = false; return; }
        ChunkHeader header {tag, index, (uint32_t)elemSize, (uint32_t)count};
        Write(&header, sizeof(header));
        Write(data, elemSize * count);
        const char zeros[8] {};
        Write(zeros, (8 - (elemSize * count & 7)) & 7);
    }

    bool Finish()
    {
        ChunkBytes(Tag_End, nullptr, 0, 0);
        if (File && fclose(File) != 0) Ok = false;
        File = nullptr;
        return Ok;
    }

private:
    void Write(const void* data, size_t size)
    {
        if (Ok && size && fwrite(data, 1, size, File) != size) Ok = false;
    }

    FILE* File = nullptr;
    bool Ok = false;
};

// Holds a whole file. The pointers it hands out stay valid as long as it does.
class Reader
{
public:
    // false with Error set when the file can't be read or isn't a whole dump
    bool Load(const std::string& path)
    {
        Data.clear();
        Chunks.clear();
        Error.clear();
        if (!ReadFile(path)) { if (Error.empty()) Error = "can't read " + path; return false; }

        FileHeader header;
        if (FileSize < sizeof(header)) return Fail("too short");
        memcpy(&header, Base(), sizeof(header));
        if (memcmp(header.Magic, kMagic, sizeof(kMagic)) != 0) return Fail("not a scene dump");
        if (header.Version != kVersion) return Fail("version " + std::to_string(header.Version) + ", not " + std::to_string(kVersion));

        for (size_t pos = sizeof(header); FileSize - pos >= sizeof(ChunkHeader); )
        {
            Entry entry;
            memcpy(&entry.Header, Base() + pos, sizeof(ChunkHeader));
            pos += sizeof(ChunkHeader);
            if (entry.Header.Tag == Tag_End) return true;
            const uint64_t size = (uint64_t)entry.Header.ElemSize * entry.Header.Count;
            const uint64_t padded = size + ((8 - (size & 7)) & 7);
            if (size > FileSize || padded > FileSize - pos) return Fail("a chunk goes past the end");
            entry.Offset = pos;
            Chunks.push_back(entry);
            pos += (size_t)padded;
        }
        return Fail("no end chunk");
    }

    // the chunk's elements, or null (and count 0) when it's missing or its elements aren't a T's size
    template <typename T>
    const T* Get(uint32_t tag, size_t& count, uint32_t index = 0) const
    {
        static_assert(std::is_trivially_copyable_v<T> && alignof(T) <= 8);
        const Entry* entry = Find(tag, index);
        count = entry && entry->Header.ElemSize == sizeof(T) ? entry->Header.Count : 0;
        return count ? (const T*)(Base() + entry->Offset) : nullptr;
    }

    template <typename T>
    const T* GetOne(uint32_t tag) const
    {
        size_t count;
        const T* data = Get<T>(tag, count);
        return count == 1 ? data : nullptr;
    }

    // a whole image of the view's size, or null
    template <typename T>
    const T* GetImage(uint32_t stage, uint32_t kind) const
    {
        size_t count;
        const T* data = Get<T>(Tag_Image, count, ImageIndex(stage, kind));
        const View* view = GetOne<View>(Tag_View);
        return view && count == (size_t)view->ScreenW * (size_t)view->ScreenH ? data : nullptr;
    }

    bool Has(uint32_t tag, uint32_t index = 0) const { return Find(tag, index) != nullptr; }

    // a value of Tag_Meta, empty when it has none
    std::string Meta(const std::string& key) const
    {
        size_t count;
        const char* text = Get<char>(Tag_Meta, count);
        const std::string all = "\n" + (text ? std::string(text, count) : std::string());
        const size_t at = all.find("\n" + key + "=");
        if (at == std::string::npos) return {};
        const size_t start = at + key.size() + 2;
        return all.substr(start, all.find('\n', start) - start);
    }

    struct Entry { ChunkHeader Header; size_t Offset; };
    const uint8_t* Bytes(const Entry& entry) const { return Base() + entry.Offset; }
    size_t Size() const { return FileSize; }
    std::vector<Entry> Chunks;
    std::string Error;

private:
    const Entry* Find(uint32_t tag, uint32_t index) const
    {
        for (const Entry& entry : Chunks)
            if (entry.Header.Tag == tag && entry.Header.Index == index) return &entry;
        return nullptr;
    }

    bool Fail(const std::string& what) { Error = what; Chunks.clear(); return false; }

    const uint8_t* Base() const { return (const uint8_t*)Data.data(); }

    // in 8-byte words, so every chunk is aligned for its elements; read in parts, as a long's 32 bits don't hold every size
    bool ReadFile(const std::string& path)
    {
        FILE* file = fopen(path.c_str(), "rb");
        if (!file) return false;
        FileSize = 0;
        for (;;)
        {
            constexpr size_t kPart = 16 << 20;
            Data.resize((FileSize + kPart) / 8);
            const size_t got = fread((uint8_t*)Data.data() + FileSize, 1, kPart, file);
            FileSize += got;
            if (got < kPart) break;
        }
        const bool ok = !ferror(file);
        fclose(file);
        return ok;
    }

    std::vector<uint64_t> Data;
    size_t FileSize = 0;
};

}

#endif
