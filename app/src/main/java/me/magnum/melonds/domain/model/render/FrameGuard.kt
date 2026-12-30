package me.magnum.melonds.domain.model.render

import me.magnum.melonds.domain.model.SCREEN_WIDTH

/** The sun shadows' guard band: drawn and filtered columns and rows around the shown top screen, in DS pixels. */
data class FrameGuard(val left: Int = 0, val right: Int = 0, val top: Int = 0, val bottom: Int = 0) {

    /** Kept within the frame so a bad guard can't turn the shown frame inside out: same on all sides, else per axis. */
    fun coercedTo(frameWidth: Int, frameMargin: Int): FrameGuard {
        val roomX = maxOf(0, frameWidth - SCREEN_WIDTH)
        val roomY = maxOf(0, 2 * frameMargin)
        if (left == right && left == top && left == bottom) {
            val guard = left.coerceIn(0, minOf(roomX / 2, roomY / 2))
            return FrameGuard(guard, guard, guard, guard)
        }
        val shownLeft = left.coerceIn(0, roomX)
        val shownTop = top.coerceIn(0, roomY)
        return FrameGuard(shownLeft, right.coerceIn(0, roomX - shownLeft), shownTop, bottom.coerceIn(0, roomY - shownTop))
    }

    // The shown top screen's width and margin rows in a frame [frameWidth] wide with [frameMargin] rows
    fun shownWidth(frameWidth: Int) = frameWidth - left - right
    fun shownMargin(frameMargin: Int) = frameMargin - (top + bottom) / 2

    // The frame's columns left of native column 0 (both halves) and the top screen half's rows above DS line 0
    fun nativeLeft(frameWidth: Int) = left + (shownWidth(frameWidth) - SCREEN_WIDTH) / 2f
    fun nativeTop(frameMargin: Int) = top + shownMargin(frameMargin).toFloat()

    /** This guard with the columns and rows that take the native screen to the middle, in a frame whose shown part has its middle [offsetX] right of and [offsetY] below it. */
    fun centering(offsetX: Int, offsetY: Int) = FrameGuard(
        left + maxOf(0, -2 * offsetX),
        right + maxOf(0, 2 * offsetX),
        top + maxOf(0, -2 * offsetY),
        bottom + maxOf(0, 2 * offsetY),
    )

    // The native screen's offset from the frame's middle in DS pixels, right and down, as the core's view shift has it.
    val shiftX get() = (left - right) / 2f
    val shiftY get() = (top - bottom) / 2f

    companion object {
        val NONE = FrameGuard()

        // The same on all four sides
        fun all(guard: Int) = FrameGuard(guard, guard, guard, guard)
    }
}
