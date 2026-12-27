// EXPAND's view of a GBA game: the shape of the box it is shown in, and what the core draws for a zoom and a camera; plain logic.
#pragma once

#include <limits>
#include <optional>

#include "layout/LayoutGeometry.h"

namespace Frontend
{

// The largest view the core draws (GbaWideView::MAX_WIDTH and MAX_HEIGHT), and the widest zoom where that leaves room.
constexpr int MAX_EXPAND_WIDTH = 768;
constexpr int MAX_EXPAND_HEIGHT = 640;
constexpr float MAX_EXPAND_ZOOM = 2.f;
// The most drawn around the view while its camera moves: 4 frames, from asking for one to showing it, of 5 pixels at
// WideCamera::PAN_SPEED, and 2 for parts of pixels.
constexpr int MAX_EXPAND_BORDER = 22;

// What the core draws: Side more columns at each side of the game's screen's size and Rows more above and below, moved right and down by the offsets.
struct GbaExpandArea
{
    int Side = 0, Rows = 0;
    int OffsetX = 0, OffsetY = 0;

    bool operator==(const GbaExpandArea&) const = default;
};

// What is shown at zoom 1: the game's 240x160 with more columns, or more rows, an even number of either.
struct GbaExpandView
{
    int ShowWidth = GBA_CAMERA_SCREEN.Width;
    int ShowHeight = GBA_CAMERA_SCREEN.Height;

    // The view with the shape of a [boxWidth] x [boxHeight] box: wider than 3:2 grows sideways, taller grows up and down.
    static GbaExpandView ForBox(int boxWidth, int boxHeight);

    // the columns shown at the widest zoom, for WideCameraSettings::MaxWidth
    int GetMaxWidth() const;
    // the columns at each side, and the rows above and below, that the core draws for [zoom]
    int GetSideMargin(float zoom) const;
    int GetRowMargin(float zoom) const;
    // both of them, for a view in the middle
    GbaExpandArea GetArea(float zoom) const { return {GetSideMargin(zoom), GetRowMargin(zoom)}; }

    bool operator==(const GbaExpandView&) const = default;
};

// Works out what the core draws for the camera: the view where the camera is, with a border while it moves; not thread-safe.
class GbaExpandAreaPlanner
{
public:
    // presented frames without a move before the border goes, so a short stop doesn't resize the picture
    static constexpr int STILL_FRAMES = 30;

    // for a new session or another view: the next frame's area is asked for in any case
    void Reset() { *this = {}; }
    // The area to ask for with [view] at [renderZoom] and the camera at [pan] and [panY], none while the last one holds; once per presented frame.
    std::optional<GbaExpandArea> Update(const GbaExpandView& view, float renderZoom, float pan, float panY);

private:
    // the area last asked for, none to ask again
    std::optional<GbaExpandArea> Area;
    // NaN until the first frame, which isn't a move
    float LastPan = std::numeric_limits<float>::quiet_NaN();
    float LastPanY = std::numeric_limits<float>::quiet_NaN();
    int StillFrames = STILL_FRAMES;
};

}
