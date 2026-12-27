// EXPAND's view of a GBA game: the shape of the box it is shown in, and the margins the core draws for a zoom; pure functions.
#pragma once

#include "layout/LayoutGeometry.h"

namespace Frontend
{

// The largest view the core draws (GbaWideView::MAX_WIDTH and MAX_HEIGHT), and the widest zoom where that leaves room.
constexpr int MAX_EXPAND_WIDTH = 768;
constexpr int MAX_EXPAND_HEIGHT = 640;
constexpr float MAX_EXPAND_ZOOM = 2.f;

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

    bool operator==(const GbaExpandView&) const = default;
};

}
