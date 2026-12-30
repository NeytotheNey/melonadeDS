package me.magnum.melonds.ui.emulator.gbamascot

import org.junit.Assert.assertEquals
import org.junit.Test

class GbaCompanionPlacementTest {

    // The map's area on a 1280x960 screen
    private val areaWidth = 1168
    private val areaHeight = 656

    @Test
    fun theWholeMapFitsInTheMiddleWithItsAspectRatio() {
        assertEquals(GbaCompanionPlacement(0.73f, 0, 1), GbaCompanionPlacement.whole(1600, 896, areaWidth, areaHeight))
        // A high map leaves room at its sides
        assertEquals(GbaCompanionPlacement(1f, 384, 0), GbaCompanionPlacement.whole(400, 656, areaWidth, areaHeight))
    }

    @Test
    fun theZoomHasThePlayerInTheMiddle() {
        assertEquals(GbaCompanionPlacement(2f, 584 - 708 * 2, 328 - 498 * 2), zoomed(1600, 896, 708, 498))
    }

    @Test
    fun theZoomStopsAtTheMapsEdges() {
        assertEquals(GbaCompanionPlacement(2f, 0, 0), zoomed(1600, 896, 10, 10))
        assertEquals(GbaCompanionPlacement(2f, areaWidth - 3200, areaHeight - 1792), zoomed(1600, 896, 1590, 890))
    }

    @Test
    fun theZoomIsCloserThanTheWholeMapAndCentersWhatFits() {
        // The whole map is at 1.86
        assertEquals(3f, zoomed(496, 352, 248, 176).scale)
        // 656 / 160 = 4.1, so 7 view pixels for each of the game's
        assertEquals(GbaCompanionPlacement(7f, (areaWidth - 80 * 7) / 2, 0), zoomed(80, 160, 40, 0))
    }

    private fun zoomed(mapWidth: Int, mapHeight: Int, playerX: Int, playerY: Int) =
        GbaCompanionPlacement.zoomed(mapWidth, mapHeight, areaWidth, areaHeight, playerX, playerY)
}
