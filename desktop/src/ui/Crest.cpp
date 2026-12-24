#include "Crest.h"

#include <algorithm>
#include <cmath>

namespace Ui
{

namespace
{

// [edges] are the cells' edges from [origin], in window units
void DrawCells(ImDrawList* draw, const std::vector<CrestCell>& cells, ImVec2 origin, const std::array<float, CREST_SIZE + 1>& edges, ImU32 color)
{
    for (const CrestCell& cell : cells)
    {
        float left = origin.x + edges[cell.Column], right = origin.x + edges[cell.Column + 1];
        float top = origin.y + edges[cell.Row], bottom = origin.y + edges[cell.Row + 1];
        // a very small crest has cells with no pixels
        if (left >= right || top >= bottom)
            continue;
        if (!cell.Cut)
        {
            draw->AddRectFilled(ImVec2(left, top), ImVec2(right, bottom), color);
            continue;
        }
        // clockwise, as ImGui's soft edges need it
        const ImVec2 corners[4] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
        int cut = (int)*cell.Cut;
        draw->AddTriangleFilled(corners[(cut + 1) % 4], corners[(cut + 2) % 4], corners[(cut + 3) % 4], color);
    }
}

}

void DrawCrest(ImDrawList* draw, const CrestPattern& crest, ImVec2 min, ImVec2 max, ImU32 color, float secondAlpha)
{
    // the framebuffer's pixels, of which a window unit has more than one on a scaled display
    float density = std::max(ImGui::GetIO().DisplayFramebufferScale.x, 0.01f);
    float width = (max.x - min.x) * density, height = (max.y - min.y) * density;
    int side = (int)std::min(width, height);
    if (side <= 0)
        return;
    ImVec2 origin((std::round(min.x * density) + (int)((width - side) / 2)) / density,
        (std::round(min.y * density) + (int)((height - side) / 2)) / density);
    std::array<int, CREST_SIZE + 1> pixels = CrestEdges(side);
    std::array<float, CREST_SIZE + 1> edges {};
    for (size_t i = 0; i < edges.size(); i++)
        edges[i] = pixels[i] / density;

    ImU32 alpha = (ImU32)std::lround((color >> IM_COL32_A_SHIFT) * std::clamp(secondAlpha, 0.f, 1.f));
    DrawCells(draw, crest.Strong, origin, edges, color);
    DrawCells(draw, crest.Faint, origin, edges, (color & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT));
}

}
