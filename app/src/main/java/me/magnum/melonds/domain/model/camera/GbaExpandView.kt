package me.magnum.melonds.domain.model.camera

import me.magnum.melonds.domain.model.EXPAND_BORDER
import me.magnum.melonds.domain.model.GBA_ASPECT_RATIO
import me.magnum.melonds.domain.model.GBA_SCREEN_HEIGHT
import me.magnum.melonds.domain.model.GBA_SCREEN_WIDTH
import me.magnum.melonds.domain.model.MAX_EXPAND_HEIGHT
import me.magnum.melonds.domain.model.MAX_EXPAND_WIDTH
import kotlin.math.ceil
import kotlin.math.roundToInt

/** What EXPAND shows of a GBA game at zoom 1: its 240x160 with more columns, or more rows, an even number of either. */
data class GbaExpandView(val showWidth: Int = GBA_SCREEN_WIDTH, val showHeight: Int = GBA_SCREEN_HEIGHT) {

    /** The columns shown at the widest zoom, for WideCameraSettings.maxWidth. */
    val maxWidth: Int
        get() {
            val zoom = minOf(MAX_ZOOM, MAX_EXPAND_WIDTH / showWidth.toFloat(), MAX_EXPAND_HEIGHT / showHeight.toFloat())
            return (showWidth * zoom + 0.01f).toInt()
        }

    /** What the core draws past the screen for [zoom], with [border] more on every side. */
    fun getArea(zoom: Float, border: Int = 0) = GbaExpandArea(
        side = marginFor(GBA_SCREEN_WIDTH, showWidth, zoom, MAX_EXPAND_WIDTH) + border,
        rows = marginFor(GBA_SCREEN_HEIGHT, showHeight, zoom, MAX_EXPAND_HEIGHT) + border,
    )

    /** What the core draws while the player's camera is at [playerZoom] in the middle, as a pinch resizes only across the hotkey's steps. */
    fun getCameraArea(playerZoom: Float) = getArea(WideCamera.getRenderZoom(playerZoom, maxWidth / showWidth.toFloat()), EXPAND_BORDER)

    companion object {
        // The widest zoom where the core's largest view leaves room
        private const val MAX_ZOOM = 2f

        /** The view with the shape of a [boxWidth] x [boxHeight] box: wider than 3:2 grows sideways, taller grows up and down. */
        fun forBox(boxWidth: Int, boxHeight: Int): GbaExpandView {
            if (boxWidth <= 0 || boxHeight <= 0) {
                return GbaExpandView()
            }
            val aspect = boxWidth / boxHeight.toFloat()
            return when {
                // A box 3:2 to the surface pixel, as the built-in layouts' without EXPAND, stays 240x160
                boxWidth - boxHeight * GBA_ASPECT_RATIO >= GBA_ASPECT_RATIO -> GbaExpandView(showWidth = grown(GBA_SCREEN_WIDTH, GBA_SCREEN_HEIGHT * aspect, MAX_EXPAND_WIDTH))
                boxHeight - boxWidth / GBA_ASPECT_RATIO >= 1f -> GbaExpandView(showHeight = grown(GBA_SCREEN_HEIGHT, GBA_SCREEN_WIDTH / aspect, MAX_EXPAND_HEIGHT))
                else -> GbaExpandView()
            }
        }

        // [native] grown to about [wanted] by the same whole number on both sides, at least 1, up to [most]
        private fun grown(native: Int, wanted: Float, most: Int): Int {
            return native + 2 * ((wanted.coerceAtMost(most.toFloat()) - native) / 2f).roundToInt().coerceIn(1, (most - native) / 2)
        }

        // Less a little, so a zoom that lands on a pixel isn't rounded up by float error
        private fun marginFor(native: Int, shown: Int, zoom: Float, most: Int): Int {
            return ceil((shown * zoom - native) / 2f - 0.01f).toInt().coerceIn(0, (most - native) / 2)
        }
    }
}

/** What EXPAND draws of a GBA game: [side] more columns at each side of its screen's size and [rows] more above and below, moved right and down by the offsets. */
data class GbaExpandArea(val side: Int, val rows: Int, val offsetX: Int = 0, val offsetY: Int = 0)

/** Works out what the core draws of a GBA game for its camera: the view where the camera is, with a border it can move in until the next frame comes; not thread-safe. */
class GbaExpandAreaPlanner {
    // The area last asked for, null to ask again
    private var area: GbaExpandArea? = null
    // The view's size at sizeZoom, NaN to work it out again
    private var size = GbaExpandArea(0, 0)
    private var sizeZoom = Float.NaN

    /** For a new session or another view: the next frame's area is asked for in any case. */
    fun reset() {
        area = null
        sizeZoom = Float.NaN
    }

    /** The area to ask for with [view] at [renderZoom] and the camera at [pan] and [panY], null while the last one holds; once per presented frame. */
    fun update(view: GbaExpandView, renderZoom: Float, pan: Float, panY: Float): GbaExpandArea? {
        if (renderZoom != sizeZoom) {
            sizeZoom = renderZoom
            size = view.getArea(renderZoom, EXPAND_BORDER)
        }
        val offsetX = pan.roundToInt()
        val offsetY = panY.roundToInt()
        val last = area
        if (last != null && last.side == size.side && last.rows == size.rows && last.offsetX == offsetX && last.offsetY == offsetY) {
            return null
        }
        return size.copy(offsetX = offsetX, offsetY = offsetY).also { area = it }
    }
}
