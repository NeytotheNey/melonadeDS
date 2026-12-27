#include "camera/GbaExpand.h"

#include <algorithm>
#include <cmath>

namespace Frontend
{

namespace
{

// [native] grown to about [wanted] by the same whole number on both sides, up to [most]
int Grown(int native, float wanted, int most)
{
    return std::clamp(native + 2 * RoundToInt((wanted - native) / 2.f), native, most);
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
    float aspect = boxWidth / (float)boxHeight;
    if (aspect >= screen.Width / (float)screen.Height)
        view.ShowWidth = Grown(screen.Width, std::min(screen.Height * aspect, (float)MAX_EXPAND_WIDTH), MAX_EXPAND_WIDTH);
    else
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

}
