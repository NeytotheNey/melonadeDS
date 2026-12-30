package me.magnum.melonds.ui.emulator.gbamascot

import kotlin.math.ceil
import kotlin.math.min
import kotlin.math.roundToInt

/** Where a companion's map is drawn in its area: [scale] view pixels per game pixel, from [left] and [top] of the area. */
internal data class GbaCompanionPlacement(val scale: Float, val left: Int, val top: Int) {
    companion object {
        private const val MIN_ZOOM = 2
        private const val ZOOM_OVER_WHOLE = 1.5f

        /** The whole map in the middle of the area. */
        fun whole(mapWidth: Int, mapHeight: Int, areaWidth: Int, areaHeight: Int): GbaCompanionPlacement {
            val scale = min(areaWidth.toFloat() / mapWidth, areaHeight.toFloat() / mapHeight)
            return GbaCompanionPlacement(scale, center(mapWidth * scale, areaWidth), center(mapHeight * scale, areaHeight))
        }

        /** Whole view pixels for each game pixel, around the player at [playerX], [playerY] but not past the map's edges. */
        fun zoomed(mapWidth: Int, mapHeight: Int, areaWidth: Int, areaHeight: Int, playerX: Int, playerY: Int): GbaCompanionPlacement {
            val wholeScale = whole(mapWidth, mapHeight, areaWidth, areaHeight).scale
            val scale = ceil(wholeScale * ZOOM_OVER_WHOLE).coerceAtLeast(MIN_ZOOM.toFloat())
            return GbaCompanionPlacement(scale, follow(mapWidth * scale, areaWidth, playerX * scale), follow(mapHeight * scale, areaHeight, playerY * scale))
        }

        private fun center(size: Float, areaSize: Int) = ((areaSize - size) / 2).roundToInt()

        private fun follow(size: Float, areaSize: Int, player: Float): Int {
            return if (size <= areaSize) center(size, areaSize) else (areaSize / 2f - player).coerceIn(areaSize - size, 0f).roundToInt()
        }
    }
}
