// Port of PassRegions.kt: what each pass of a frame with Lua effects has to draw, worked out from the screen draw back to the first pass.
#pragma once

#include "render/PresentFrame.h"

namespace Frontend
{

// a part of a pass's target in texels, right and bottom left out
struct PassRegion
{
    int Left = 0, Top = 0, Right = 0, Bottom = 0;

    int Width() const { return Right - Left; }
    int Height() const { return Bottom - Top; }
    long long Texels() const { return (long long)Width() * Height(); }
    bool operator==(const PassRegion&) const = default;

    // the given part, kept within a [targetWidth] x [targetHeight] target
    static PassRegion Of(int left, int top, int right, int bottom, int targetWidth, int targetHeight);
    // this one with what a pass that reads [columns] and [rows] around its texels needs, no farther than [targetWidth] and the screen's [screenRows]
    PassRegion Grown(int columns, int rows, int targetWidth, int screenRows) const;
};

struct PassRegions
{
    // what the screen draw reads of the top screen: the last passes
    PassRegion Output;
    // what the depth of field's vertical pass reads: its horizontal one
    PassRegion BlurRows;
    // what the depth of field reads, or the output without one: the shading and the sun shadows, and the blur's radius
    PassRegion Color;
    // the filter's own passes: what the first effect reads, and what the screen draw reads of the bottom screen
    PassRegion FilterTop, FilterBottom;
    // the sun shadow's passes in DS pixels: the mask the apply pass reads, the blur's horizontal pass and the march
    PassRegion SunMask, SunBlurRows, SunMarch;
    // the top screen's part Update made the regions for, in the frame's columns and rows
    PassRegion DrawnPart;

    // All but the sun's for [width] x [height] targets; [isTopScreenWhole] is for effects with a wider reach than the depth of field's [blurRadius] in DS pixels.
    void Update(const FrameView& frame, int width, int height, bool isBottomScreenWide, bool isTopScreenWhole, float blurRadius, int filterPasses);
    // Whether the last Update's regions still have all that the same [frame] shows, as the camera's window moves on when it's presented again.
    bool Covers(const FrameView& frame) const;
    // the sun shadow's, after Update for the same targets
    void UpdateSun(const FrameView& frame, int width, int height, float softness);
};

}
