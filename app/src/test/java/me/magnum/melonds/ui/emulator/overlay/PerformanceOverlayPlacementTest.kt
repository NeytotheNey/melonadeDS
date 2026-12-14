package me.magnum.melonds.ui.emulator.overlay

import me.magnum.melonds.domain.model.PerformanceOverlaySettings.Corner
import me.magnum.melonds.domain.model.Point
import me.magnum.melonds.domain.model.Rect
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class PerformanceOverlayPlacementTest {

    private val window = Rect(0, 0, 1000, 800)
    private val screen = Rect(100, 50, 400, 300)

    @Test
    fun cornersAreInsetFromTheScreenEdges() {
        assertEquals(Point(110, 60), PerformanceOverlayPlacement.place(screen, Corner.TOP_LEFT, 200, 30, 10, window))
        assertEquals(Point(290, 60), PerformanceOverlayPlacement.place(screen, Corner.TOP_RIGHT, 200, 30, 10, window))
        assertEquals(Point(110, 310), PerformanceOverlayPlacement.place(screen, Corner.BOTTOM_LEFT, 200, 30, 10, window))
        assertEquals(Point(290, 310), PerformanceOverlayPlacement.place(screen, Corner.BOTTOM_RIGHT, 200, 30, 10, window))
    }

    // A screen under the cutout or status bar pushes the overlay into the safe area
    @Test
    fun overlayStaysInsideTheSafeArea() {
        val safeArea = Rect(120, 80, 760, 640)
        assertEquals(Point(120, 80), PerformanceOverlayPlacement.place(screen, Corner.TOP_LEFT, 200, 30, 10, safeArea))
        val edgeScreen = Rect(600, 500, 400, 300)
        assertEquals(Point(680, 690), PerformanceOverlayPlacement.place(edgeScreen, Corner.BOTTOM_RIGHT, 200, 30, 10, safeArea))
    }

    @Test
    fun overlayWiderThanTheSafeAreaStartsAtItsLeft() {
        val narrow = Rect(20, 0, 100, 800)
        assertEquals(Point(20, 60), PerformanceOverlayPlacement.place(screen, Corner.TOP_RIGHT, 300, 30, 10, narrow))
    }

    // The Duo's lower panel with a GBA game: picture 1280x853 at the bottom, the utility row centered in the 107 px bar
    private val gbaScreen = Rect(0, 107, 1280, 853)
    private val gbaWindow = Rect(0, 0, 1280, 960)
    private val utilityRow = Rect(520, 0, 240, 80)

    @Test
    fun theBarRoomIsBesideTheButtonsOnTheCornersSide() {
        assertEquals(Rect(0, 0, 520, 107), PerformanceOverlayPlacement.findBarRoom(gbaScreen, Corner.TOP_LEFT, gbaWindow, listOf(utilityRow), 96, 32))
        assertEquals(Rect(760, 0, 520, 107), PerformanceOverlayPlacement.findBarRoom(gbaScreen, Corner.TOP_RIGHT, gbaWindow, listOf(utilityRow), 96, 32))
        assertEquals(Point(6, 6), PerformanceOverlayPlacement.placeInRoom(Rect(0, 0, 520, 107), Corner.TOP_LEFT, 300, 6))
        assertEquals(Point(974, 6), PerformanceOverlayPlacement.placeInRoom(Rect(760, 0, 520, 107), Corner.TOP_RIGHT, 300, 6))
    }

    @Test
    fun withoutRoomInTheBarTheOverlayStaysOnThePicture() {
        // A bottom corner, a bar too low, and L in the top-left corner (touch controls shown)
        assertNull(PerformanceOverlayPlacement.findBarRoom(gbaScreen, Corner.BOTTOM_LEFT, gbaWindow, listOf(utilityRow), 96, 32))
        assertNull(PerformanceOverlayPlacement.findBarRoom(Rect(0, 20, 1280, 853), Corner.TOP_LEFT, gbaWindow, emptyList(), 96, 32))
        assertNull(PerformanceOverlayPlacement.findBarRoom(gbaScreen, Corner.TOP_LEFT, gbaWindow, listOf(utilityRow, Rect(0, 0, 50, 50)), 96, 32))
    }
}
