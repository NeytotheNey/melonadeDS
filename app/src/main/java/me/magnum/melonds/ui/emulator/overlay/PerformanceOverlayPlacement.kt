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

    /** The free part of the bar above [screen] on [corner]'s side of the [obstacles] in it, or null when it is smaller than [minWidth] x [minHeight]. */
    fun findBarRoom(screen: Rect, corner: PerformanceOverlaySettings.Corner, bounds: Rect, obstacles: List<Rect>, minWidth: Int, minHeight: Int): Rect? {
        val bar = Rect(bounds.x, bounds.y, bounds.width, screen.y - bounds.y)
        if (!corner.isTop || bar.height < minHeight) {
            return null
        }
        val barObstacles = obstacles.filter { it.overlaps(bar) }
        val room = if (corner.isLeft) {
            val right = barObstacles.minOfOrNull { it.x } ?: bar.right
            Rect(bar.x, bar.y, right - bar.x, bar.height)
        } else {
            val left = barObstacles.maxOfOrNull { it.right } ?: bar.x
            Rect(left, bar.y, bar.right - left, bar.height)
        }
        return room.takeIf { it.width >= minWidth }
    }

    /** The top-left of a [width] overlay in [corner]'s top corner of [room], [margin] in from its edges. */
    fun placeInRoom(room: Rect, corner: PerformanceOverlaySettings.Corner, width: Int, margin: Int): Point {
        val x = if (corner.isLeft) room.x + margin else room.right - margin - width
        return Point(x, room.y + margin)
    }

    /** [start] moved so [start, start + size) lies in [min, max), or [min] when it's too big to fit. */
    private fun keepInside(start: Int, size: Int, min: Int, max: Int): Int {
        return maxOf(min, minOf(start, max - size))
    }
}
