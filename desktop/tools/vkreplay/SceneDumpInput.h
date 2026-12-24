// A scene dump's input as the core's own structs and a VkSceneInput, for tests without an emulator
#pragma once

#include <vector>

#include "GPU3D_Vulkan_Types.h"
#include "SceneDumpFormat.h"

struct SceneDumpInput
{
    std::vector<melonDS::Vertex> Vertices;
    std::vector<melonDS::Polygon> Polygons;
    std::vector<const melonDS::Polygon*> List;
    melonDS::u16 ToonTable[32] {}, EdgeTable[8] {};
    melonDS::u8 FogDensityTable[34] {};
    melonDS::VkSceneInput Input;
    melonDS::VkTextureDirty Dirty;
    const melonDS::u8* Texture = nullptr;
    const melonDS::u8* Palette = nullptr;

    SceneDumpInput() = default;
    SceneDumpInput(const SceneDumpInput&) = delete;
    SceneDumpInput& operator=(const SceneDumpInput&) = delete;

    // false when the dump lacks a part or an index in it is out of range; dump has to outlive this
    bool Load(const SceneDump::Reader& dump)
    {
        const auto* view = dump.GetOne<SceneDump::View>(SceneDump::Tag_View);
        const auto* regs = dump.GetOne<SceneDump::Registers>(SceneDump::Tag_Registers);
        const auto* switches = dump.GetOne<SceneDump::Switches>(SceneDump::Tag_Switches);
        size_t textureSize, paletteSize, textureDirty, paletteDirty;
        Texture = dump.Get<melonDS::u8>(SceneDump::Tag_Texture, textureSize);
        Palette = dump.Get<melonDS::u8>(SceneDump::Tag_Palette, paletteSize);
        const auto* textureBits = dump.Get<melonDS::u64>(SceneDump::Tag_TextureDirty, textureDirty);
        const auto* paletteBits = dump.Get<melonDS::u64>(SceneDump::Tag_PaletteDirty, paletteDirty);
        if (!view || !regs || !switches || textureSize != 512 * 1024 || paletteSize != 128 * 1024
            || textureDirty != std::size(Dirty.Texture.Data) || paletteDirty != std::size(Dirty.Palette.Data) || !LoadPolygons(dump))
            return false;

        for (size_t i = 0; i < textureDirty; i++) { Dirty.Texture.Data[i] = textureBits[i]; Dirty.TextureChanged |= textureBits[i] != 0; }
        for (size_t i = 0; i < paletteDirty; i++) { Dirty.Palette.Data[i] = paletteBits[i]; Dirty.PaletteChanged |= paletteBits[i] != 0; }
        std::copy(std::begin(regs->ToonTable), std::end(regs->ToonTable), ToonTable);
        std::copy(std::begin(regs->EdgeTable), std::end(regs->EdgeTable), EdgeTable);
        std::copy(std::begin(regs->FogDensityTable), std::end(regs->FogDensityTable), FogDensityTable);

        Input.Polygons = List.data();
        Input.NumPolygons = (melonDS::u32)List.size();
        Input.DispCnt = regs->DispCnt;
        Input.ClearAttr1 = regs->ClearAttr1;
        Input.ClearAttr2 = regs->ClearAttr2;
        Input.FogColor = regs->FogColor;
        Input.FogOffset = regs->FogOffset;
        Input.FogShift = regs->FogShift;
        Input.ToonTable = ToonTable;
        Input.EdgeTable = EdgeTable;
        Input.FogDensityTable = FogDensityTable;
        Input.RenderViewWidth = view->RenderViewWidth;
        Input.RenderViewMargin = view->RenderViewMargin;
        Input.RenderViewShiftX = view->RenderViewShiftX;
        Input.RenderViewShiftY = view->RenderViewShiftY;
        Input.TargetWidth = view->TargetWidth;
        Input.TargetMargin = view->TargetMargin;
        Input.TargetShiftX = view->TargetShiftX;
        Input.TargetShiftY = view->TargetShiftY;
        Input.Scale = view->Scale;
        Input.Seams = switches->Seams;
        Input.EdgeMark = switches->EdgeMark != 0;
        Input.EdgeSkip = switches->EdgeSkip != 0;
        return true;
    }

private:
    bool LoadPolygons(const SceneDump::Reader& dump)
    {
        size_t numPolygons, numVertices;
        const auto* polygons = dump.Get<SceneDump::Polygon>(SceneDump::Tag_Polygons, numPolygons);
        const auto* vertices = dump.Get<SceneDump::Vertex>(SceneDump::Tag_Vertices, numVertices);
        if (numPolygons > melonDS::PolygonRAMSize) return false;
        Vertices.assign(numVertices, {});
        Polygons.assign(numPolygons, {});
        List.clear();
        for (size_t i = 0; i < numVertices; i++)
        {
            const SceneDump::Vertex& from = vertices[i];
            melonDS::Vertex& to = Vertices[i];
            std::copy(std::begin(from.Position), std::end(from.Position), to.Position);
            std::copy(std::begin(from.Color), std::end(from.Color), to.Color);
            to.TexCoords[0] = (melonDS::s16)from.TexCoords[0];
            to.TexCoords[1] = (melonDS::s16)from.TexCoords[1];
            to.Clipped = from.Clipped != 0;
            std::copy(std::begin(from.FinalPosition), std::end(from.FinalPosition), to.FinalPosition);
            std::copy(std::begin(from.FinalColor), std::end(from.FinalColor), to.FinalColor);
            std::copy(std::begin(from.HiresPosition), std::end(from.HiresPosition), to.HiresPosition);
        }
        for (size_t i = 0; i < numPolygons; i++)
        {
            const SceneDump::Polygon& from = polygons[i];
            melonDS::Polygon& to = Polygons[i];
            if (from.NumVertices > 10) return false;
            to.NumVertices = from.NumVertices;
            for (melonDS::u32 j = 0; j < from.NumVertices; j++)
            {
                if (from.Vertices[j] >= numVertices) return false;
                to.Vertices[j] = &Vertices[from.Vertices[j]];
                to.FinalZ[j] = from.FinalZ[j];
                to.FinalW[j] = from.FinalW[j];
            }
            to.WBuffer = from.WBuffer != 0;
            to.PreciseDepth = from.PreciseDepth != 0;
            to.Attr = from.Attr;
            to.TexParam = from.TexParam;
            to.TexPalette = from.TexPalette;
            to.Degenerate = from.Degenerate != 0;
            to.FacingView = from.FacingView != 0;
            to.Translucent = from.Translucent != 0;
            to.IsShadowMask = from.IsShadowMask != 0;
            to.IsShadow = from.IsShadow != 0;
            to.Type = (int)from.Type;
            to.VTop = from.VTop;
            to.VBottom = from.VBottom;
            to.YTop = from.YTop;
            to.YBottom = from.YBottom;
            to.XTop = from.XTop;
            to.XBottom = from.XBottom;
            to.SortKey = from.SortKey;
            to.Camera = (melonDS::u8)from.Camera;
            List.push_back(&to);
        }
        return true;
    }
};
