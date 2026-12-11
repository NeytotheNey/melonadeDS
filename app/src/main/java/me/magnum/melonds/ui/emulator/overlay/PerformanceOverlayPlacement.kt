package me.magnum.melonds.ui.emulator.overlay

import me.magnum.melonds.domain.model.PerformanceOverlaySettings
import me.magnum.melonds.domain.model.Point
import me.magnum.melonds.domain.model.Rect

internal object PerformanceOverlayPlacement {

    /** The top-left of a [width] x [height] overlay in [corner] of [screen], [margin] in from its edges, kept inside [bounds] where it fits. */
    fun place(screen: Rect, corner: PerformanceOverlaySettings.Corner, width: Int, height: Int, margin: Int, bounds: Rect): Point {
        val x = if (corner.isLeft) screen.x + margin else screen.right - margin - width
        val y = if (corner.isTop) screen.y + margin else screen.bottom - margin - height
        return Point(keepInside(x, width, bounds.x, bounds.right), keepInside(y, height, bounds.y, bounds.bottom))
    }

    /** [start] moved so [start, start + size) lies in [min, max), or [min] when it's too big to fit. */
    private fun keepInside(start: Int, size: Int, min: Int, max: Int): Int {
        return maxOf(min, minOf(start, max - size))
    }
}
