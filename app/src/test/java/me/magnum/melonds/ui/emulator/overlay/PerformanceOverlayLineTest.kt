package me.magnum.melonds.ui.emulator.overlay

import org.junit.Assert.assertEquals
import org.junit.Test

class PerformanceOverlayLineTest {

    private fun memory(kb: Long) = PerformanceOverlayLine.appendMemory(StringBuilder(), kb).toString()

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
}
