package me.magnum.melonds.domain.model.camera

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

    /** What the core draws past the screen for [zoom]. */
    fun getMargins(zoom: Float) = GbaExpandMargins(
        side = marginFor(GBA_SCREEN_WIDTH, showWidth, zoom, MAX_EXPAND_WIDTH),
        rows = marginFor(GBA_SCREEN_HEIGHT, showHeight, zoom, MAX_EXPAND_HEIGHT),
    )

    /** What the core draws while the player's camera is at [playerZoom], as a pinch resizes only across the hotkey's steps. */
    fun getCameraMargins(playerZoom: Float) = getMargins(WideCamera.getRenderZoom(playerZoom, maxWidth / showWidth.toFloat()))

    companion object {
        // The widest zoom where the core's largest view leaves room
        private const val MAX_ZOOM = 2f

        /** The view with the shape of a [boxWidth] x [boxHeight] box: wider than 3:2 grows sideways, taller grows up and down. */
        fun forBox(boxWidth: Int, boxHeight: Int): GbaExpandView {
            if (boxWidth <= 0 || boxHeight <= 0) {
                return GbaExpandView()
            }
            val aspect = boxWidth / boxHeight.toFloat()
            return if (aspect >= GBA_ASPECT_RATIO) {
                GbaExpandView(showWidth = grown(GBA_SCREEN_WIDTH, GBA_SCREEN_HEIGHT * aspect, MAX_EXPAND_WIDTH))
            } else {
                GbaExpandView(showHeight = grown(GBA_SCREEN_HEIGHT, GBA_SCREEN_WIDTH / aspect, MAX_EXPAND_HEIGHT))
            }
        }

        // [native] grown to about [wanted] by the same whole number on both sides, up to [most]
        private fun grown(native: Int, wanted: Float, most: Int): Int {
            return native + 2 * ((wanted.coerceAtMost(most.toFloat()) - native) / 2f).roundToInt().coerceIn(0, (most - native) / 2)
        }

        // Less a little, so a zoom that lands on a pixel isn't rounded up by float error
        private fun marginFor(native: Int, shown: Int, zoom: Float, most: Int): Int {
            return ceil((shown * zoom - native) / 2f - 0.01f).toInt().coerceIn(0, (most - native) / 2)
        }
    }
}

/** The columns at each side, and the rows above and below, that EXPAND draws past a GBA game's screen. */
data class GbaExpandMargins(val side: Int, val rows: Int)
