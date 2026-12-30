#include "LookAround.h"

#include <algorithm>
#include "WideMelon.h"

namespace MelonDSAndroid
{

namespace
{

constexpr int MAX_WING = (WideMelon::MaxWidth - WideMelon::NativeWidth) / 2;
// A moved view is on screen a few frames later, so the camera has room to move on in until then: at least this on both sides of its window...
constexpr int ROOM = 32;
// ...of which this stays behind it when the view moves ahead...
constexpr int ROOM_BEHIND = 16;
// ...and the view moves on once less than this is left ahead
constexpr int ROOM_AHEAD = 16;

}

// The window's most columns past one side, or the window with room on both sides if that's more: the native screen is in every view
int LookView::sizeFor(int side, int limit, int maxSide)
{
    const int size = std::max(limit, 2 * (side + ROOM));
    return std::min(size + (size & 1), 2 * maxSide);
}

void LookView::Axis::update(bool isLooking, int side, int bandLow, int bandHigh, int limitLow, int limitHigh, int maxSide)
{
    if (!isLooking)
    {
        size = 0;
        lastNeedLow = lastNeedHigh = side;
        return;
    }

    const int mostLow = std::clamp(limitLow, side, maxSide);
    const int mostHigh = std::clamp(limitHigh, side, maxSide);
    const int needLow = std::clamp(side + bandLow, 0, mostLow);
    const int needHigh = std::clamp(side + bandHigh, 0, mostHigh);
    const int wantedSize = std::max(sizeFor(side, std::max(mostLow, mostHigh), maxSide), needLow + needHigh + ((needLow + needHigh) & 1));
    // Another zoom step has a size of its own; else limits that change, as a game's wings end, don't make it smaller
    const bool isNewSize = size == 0 || side != centeredSide || wantedSize > size;
    if (isNewSize)
        size = wantedSize;
    centeredSide = side;

    const bool isMovingLow = needLow > lastNeedLow;
    const bool isMovingHigh = needHigh > lastNeedHigh;
    lastNeedLow = needLow;
    lastNeedHigh = needHigh;
    const int high = size - low;
    const bool isInView = low >= needLow && high >= needHigh
        && !(isMovingLow && low < std::min(needLow + ROOM_AHEAD, mostLow)) && !(isMovingHigh && high < std::min(needHigh + ROOM_AHEAD, mostHigh));
    if (isInView && !isNewSize)
        return;

    // A camera on its way gets all the room there is ahead, less some behind it in case it turns back
    const int behindLow = std::clamp(side + bandLow + ROOM_BEHIND, 0, mostLow);
    const int behindHigh = std::clamp(side + bandHigh + ROOM_BEHIND, 0, mostHigh);
    const int middle = (size + needLow - needHigh) / 2;
    const int placed = isMovingLow ? size - behindHigh : isMovingHigh ? behindLow : middle;
    low = std::clamp(placed, std::max(needLow, size - maxSide), std::min(size - needHigh, maxSide));
}

SunGuardView LookView::update(int centeredWidth, int centeredMargin, const LookBand& band, const LookLimits& limits, bool isOneSize)
{
    const int wing = (centeredWidth - WideMelon::NativeWidth) / 2;
    const bool isLookingX = band.left != 0 || band.right != 0;
    const bool isLookingY = band.top != 0 || band.bottom != 0;
    // Along with the other axis only where the camera has a way to go
    x.update(isLookingX || (isOneSize && isLookingY && std::max(limits.left, limits.right) > wing), wing, band.left, band.right, limits.left, limits.right, MAX_WING);
    y.update(isLookingY || (isOneSize && isLookingX && limits.rows > centeredMargin), centeredMargin, band.top, band.bottom, limits.rows, limits.rows, WideMelon::MaxMargin);
    SunGuardView view { centeredWidth, centeredMargin, 0, 0, {} };
    if (x.size > 0)
    {
        view.width = WideMelon::NativeWidth + x.size;
        view.shiftX = x.low - x.size / 2;
    }
    if (y.size > 0)
    {
        view.margin = y.size / 2;
        view.shiftY = y.low - view.margin;
    }
    return view;
}

SunGuardView LookView::biggest(int centeredWidth, int centeredMargin)
{
    const LookLimits limits;
    const int wing = (centeredWidth - WideMelon::NativeWidth) / 2;
    return { WideMelon::NativeWidth + sizeFor(wing, limits.left, MAX_WING), sizeFor(centeredMargin, limits.rows, WideMelon::MaxMargin) / 2, 0, 0, {} };
}

}
