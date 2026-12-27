#include "camera/GbaExpand.h"

#include <algorithm>
#include <cmath>

#include "camera/WideCamera.h"

namespace Frontend
{

namespace
{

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

GbaExpandArea GbaExpandView::GetCameraArea(float playerZoom) const
{
    return GetArea(WideCamera::GetRenderZoom(playerZoom, GetMaxWidth() / (float)ShowWidth), EXPAND_BORDER);
}

std::optional<GbaExpandArea> GbaExpandAreaPlanner::Update(const GbaExpandView& view, float renderZoom, float pan, float panY)
{
    GbaExpandArea area = view.GetArea(renderZoom, EXPAND_BORDER);
    area.OffsetX = RoundToInt(pan);
    area.OffsetY = RoundToInt(panY);
    if (Area == area)
        return std::nullopt;
    Area = area;
    return area;
}

}
