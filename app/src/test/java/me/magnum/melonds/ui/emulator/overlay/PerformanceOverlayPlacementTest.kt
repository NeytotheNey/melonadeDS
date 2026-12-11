package me.magnum.melonds.ui.emulator.overlay

import me.magnum.melonds.domain.model.PerformanceOverlaySettings.Corner
import me.magnum.melonds.domain.model.Point
import me.magnum.melonds.domain.model.Rect
import org.junit.Assert.assertEquals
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
}
