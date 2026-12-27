// Presenter::Place, apart from what draws: plain logic, which the unit tests build too.
#include "Presenter.h"

#include <algorithm>
#include <cmath>

namespace Frontend
{

// EXPAND's view has the box's shape to an even number of columns or rows, and nearly 2 rows too many in a view 240 wide leave nearly 3 columns
constexpr float MAX_STRETCHED_PIXELS = 3.f;

ScreenRects Presenter::Place(const FrameView& frame, int windowW, int windowH, Layout layout, Fit fit, bool swap)
{
    if (swap && layout == Layout::TopOnly)
        layout = Layout::BottomOnly;
    else if (swap && layout == Layout::BottomOnly)
        layout = Layout::TopOnly;
    int margin = frame.ShownTopMargin();
    // The frame size in game pixels as shown; the camera window uses its show width and the rows shown with it.
    float topW = (float)frame.ShownTopWidth(), botW = 256.f, h = 192.f, topH = (frame.OneScreenHeight > 0 ? frame.OneScreenHeight : 192) + 2.f * margin;
    if (const WideWindow* window = UsableWideWindow(frame.Window ? &*frame.Window : nullptr, frame.ShownTopWidth()))
    {
        topW = (float)window->ShowWidth;
        topH = (float)window->ShowHeight;
    }
    float boxW, boxH;
    switch (layout)
    {
    case Layout::Horizontal: boxW = topW + botW; boxH = topH; break;
    case Layout::TopOnly: boxW = topW; boxH = topH; break;
    case Layout::BottomOnly: boxW = botW; boxH = h; break;
    default: boxW = std::max(topW, botW); boxH = topH + h; break;
    }
    // the box's scale across (sx) and down (sy), which only the stretch fit makes differ
    float sx = std::min(windowW / boxW, windowH / boxH), sy = sx;
    // what EXPAND's view is short of the box's shape is stretched away, not left as a thin bar
    bool isExpanded = frame.OneScreenHeight > 0 && (topW > GBA_CAMERA_SCREEN.Width || topH > GBA_CAMERA_SCREEN.Height);
    bool fillsBox = isExpanded && fit == Fit::Aspect && windowW - boxW * sx <= MAX_STRETCHED_PIXELS * sx && windowH - boxH * sy <= MAX_STRETCHED_PIXELS * sy;
    float x0, y0;
    if (fit == Fit::Stretch || fillsBox)
    {
        sx = windowW / boxW;
        sy = windowH / boxH;
        x0 = y0 = 0;
    }
    else if (fit == Fit::Integer && sx >= 1)
    {
        sx = sy = std::floor(sx);
        // on whole pixels, so every DS pixel is the same size
        x0 = std::floor((windowW - boxW * sx) / 2);
        y0 = std::floor((windowH - boxH * sy) / 2);
    }
    else
    {
        x0 = (windowW - boxW * sx) / 2;
        y0 = (windowH - boxH * sy) / 2;
    }

    Rect Top, Bottom;
    switch (layout)
    {
    case Layout::Horizontal:
        if (swap)
        {
            Bottom = {x0, y0 + (topH - h) * sy / 2, botW * sx, h * sy};
            Top = {x0 + botW * sx, y0, topW * sx, topH * sy};
        }
        else
        {
            Top = {x0, y0, topW * sx, topH * sy};
            Bottom = {x0 + topW * sx, y0 + (topH - h) * sy / 2, botW * sx, h * sy};
        }
        break;
    case Layout::TopOnly:
        Top = {x0, y0, topW * sx, topH * sy};
        break;
    case Layout::BottomOnly:
        Bottom = {x0, y0, botW * sx, h * sy};
        break;
    default:
        if (swap)
        {
            Bottom = {x0 + (boxW - botW) * sx / 2, y0, botW * sx, h * sy};
            Top = {x0 + (boxW - topW) * sx / 2, y0 + h * sy, topW * sx, topH * sy};
        }
        else
        {
            Top = {x0 + (boxW - topW) * sx / 2, y0, topW * sx, topH * sy};
            Bottom = {x0 + (boxW - botW) * sx / 2, y0 + topH * sy, botW * sx, h * sy};
        }
        break;
    }
    return {Top, Bottom};
}

}
