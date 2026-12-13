package me.magnum.melonds.ui.emulator.overlay

import org.junit.Assert.assertEquals
import org.junit.Test

class PerformanceOverlayTextTest {

    private fun memory(kb: Long) = PerformanceOverlayText.memory(kb)

    @Test
    fun memoryBelowOneThousandMegabytesIsWholeMegabytes() {
        assertEquals("0M", memory(0))
        assertEquals("412M", memory(412L * 1024 + 1000))
        assertEquals("999M", memory(999L * 1024))
    }

    @Test
    fun memoryFromOneThousandMegabytesIsGigabytesWithOneDecimal() {
        assertEquals("1.0G", memory(1000L * 1024))
        assertEquals("1.5G", memory(1536L * 1024))
        assertEquals("12.3G", memory((12.3 * 1024 * 1024).toLong()))
    }

    @Test
    fun memoryOfTotalJoinsBothWithASlash() {
        assertEquals("7.2G/11.1G", PerformanceOverlayText.memoryOfTotal((7.2 * 1024 * 1024).toLong(), (11.1 * 1024 * 1024).toLong()))
        assertEquals("900M/1.9G", PerformanceOverlayText.memoryOfTotal(900L * 1024, (1.9 * 1024 * 1024).toLong()))
    }

    @Test
    fun clockIsMegahertzBelowOneThousandAndGigahertzFromIt() {
        assertEquals("680MHz", PerformanceOverlayText.clock(680))
        assertEquals("1.0GHz", PerformanceOverlayText.clock(1000))
        assertEquals("3.2GHz", PerformanceOverlayText.clock(3187))
    }

    @Test
    fun stackedLabelsEndInOneColumn() {
        assertEquals("1%   ", PerformanceOverlayText.stackedLabel("1%"))
        assertEquals("VRAM ", PerformanceOverlayText.stackedLabel("VRAM"))
    }
}
