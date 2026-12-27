#include "camera/GbaExpand.h"

#include <algorithm>
#include <cmath>

namespace Frontend
{

namespace
{

// at rest off center: for the part of a pixel between the camera and the whole pixels the core draws at
constexpr int REST_BORDER = 1;

// [native] grown to about [wanted] by the same whole number on both sides, at least 1, up to [most]
int Grown(int native, float wanted, int most)
{
    return std::clamp(native + 2 * RoundToInt((wanted - native) / 2.f), native + 2, most);
}

// what each side needs beyond [native] to hold [shown] at [zoom]; less a little, so a zoom that lands on a pixel isn't rounded up by float error
int MarginFor(int native, int shown, float zoom, int most)
{
    int margin = (int)std::ceil((shown * zoom - native) / 2.f - 0.01f);
    return std::clamp(margin, 0, (most - native) / 2);
}

}

GbaExpandView GbaExpandView::ForBox(int boxWidth, int boxHeight)
{
    GbaExpandView view;
    if (boxWidth <= 0 || boxHeight <= 0)
        return view;
    const CameraScreen& screen = GBA_CAMERA_SCREEN;
    float aspect = boxWidth / (float)boxHeight, screenAspect = screen.Width / (float)screen.Height;
    // a window 3:2 to the pixel stays 240x160
    if (boxWidth - boxHeight * screenAspect >= screenAspect)
        view.ShowWidth = Grown(screen.Width, std::min(screen.Height * aspect, (float)MAX_EXPAND_WIDTH), MAX_EXPAND_WIDTH);
    else if (boxHeight - boxWidth / screenAspect >= 1.f)
        view.ShowHeight = Grown(screen.Height, std::min(screen.Width / aspect, (float)MAX_EXPAND_HEIGHT), MAX_EXPAND_HEIGHT);
    return view;
}

int GbaExpandView::GetMaxWidth() const
{
    float zoom = std::min({MAX_EXPAND_ZOOM, MAX_EXPAND_WIDTH / (float)ShowWidth, MAX_EXPAND_HEIGHT / (float)ShowHeight});
    return (int)(ShowWidth * zoom + 0.01f);
}

int GbaExpandView::GetSideMargin(float zoom) const
{
    return MarginFor(GBA_CAMERA_SCREEN.Width, ShowWidth, zoom, MAX_EXPAND_WIDTH);
}

int GbaExpandView::GetRowMargin(float zoom) const
{
    return MarginFor(GBA_CAMERA_SCREEN.Height, ShowHeight, zoom, MAX_EXPAND_HEIGHT);
}

std::optional<GbaExpandArea> GbaExpandAreaPlanner::Update(const GbaExpandView& view, float renderZoom, float pan, float panY)
{
    bool hasMoved = !std::isnan(LastPan) && (pan != LastPan || panY != LastPanY);
    LastPan = pan;
    LastPanY = panY;
    StillFrames = hasMoved ? 0 : std::min(StillFrames + 1, STILL_FRAMES);

    int border = 0;
    if (StillFrames < STILL_FRAMES)
        border = MAX_EXPAND_BORDER;
    else if (pan != 0.f || panY != 0.f)
        border = REST_BORDER;
    GbaExpandArea area = view.GetArea(renderZoom);
    area.Side += border;
    area.Rows += border;
    area.OffsetX = RoundToInt(pan);
    area.OffsetY = RoundToInt(panY);
    if (Area == area)
        return std::nullopt;
    Area = area;
    return area;
}

}
