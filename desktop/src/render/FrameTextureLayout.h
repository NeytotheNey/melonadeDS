// Port of FrameTextureLayout.kt: the v coordinates of the screens' rows in a frame's texture.
#pragma once

#include <algorithm>

#include "camera/WideCamera.h"

namespace Frontend
{

// The top screen's half is 192 + 2 * margin rows; a one-screen frame's only screen, [oneScreenHeight] + 2 * margin rows, fills the texture.
struct FrameTextureLayout
{
    // the empty rows between the DS's screens (domain/model/NDS.kt)
    static constexpr int SCREEN_GAP = 2;

    explicit FrameTextureLayout(int topScreenMargin, int oneScreenHeight = 0)
        : TopScreenRows((oneScreenHeight > 0 ? oneScreenHeight : DS_SCREEN_HEIGHT) + 2 * std::max(topScreenMargin, 0)),
          FrameRows((float)(oneScreenHeight > 0 ? TopScreenRows : TopScreenRows + SCREEN_GAP + DS_SCREEN_HEIGHT)),
          BottomScreenStartRow(TopScreenRows + SCREEN_GAP)
    {
        if (oneScreenHeight > 0)
        {
            TopScreenBottomV = BottomScreenTopV = 1.f;
            return;
        }
        // The gap's 2 rows are one on each side of the split, which is the middle (0.5) without a margin
        float lineRelativeSize = 1.f / FrameRows;
        float split = (TopScreenRows + SCREEN_GAP / 2) / FrameRows;
        TopScreenBottomV = split - lineRelativeSize;
        BottomScreenTopV = split + lineRelativeSize;
    }

    // the v of [row] of the top screen's half (0 to TopScreenRows); its edges are exactly 0 and TopScreenBottomV
    float TopScreenV(float row) const
    {
        return row <= 0.f ? 0.f : row >= TopScreenRows ? TopScreenBottomV : row / FrameRows;
    }

    // the v of [row] of the bottom screen's half (0 to DS_SCREEN_HEIGHT); its edges are exactly BottomScreenTopV and 1
    float BottomScreenV(float row) const
    {
        return row <= 0.f ? BottomScreenTopV : row >= DS_SCREEN_HEIGHT ? 1.f : (BottomScreenStartRow + row) / FrameRows;
    }

    int TopScreenRows;
    float FrameRows;
    int BottomScreenStartRow;
    float TopScreenBottomV = 0, BottomScreenTopV = 0;
};

}
