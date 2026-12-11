package me.magnum.melonds.impl.diagnostics

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PerformanceOverlaySourcesTest {

    @Test
    fun cpuZonesAreUsed() {
        assertTrue(PerformanceOverlaySources.isCpuTemperatureZone("cpu-0-0-usr"))
        assertTrue(PerformanceOverlaySources.isCpuTemperatureZone("cpuss-1"))
        assertTrue(PerformanceOverlaySources.isCpuTemperatureZone("BIG_CPU\n"))
    }

    // The Fold 8's cpu-hw-trip zones read a constant 105000, a trip threshold
    @Test
    fun tripZonesAndOtherZonesAreLeftOut() {
        assertFalse(PerformanceOverlaySources.isCpuTemperatureZone("cpu-hw-trip-0"))
        assertFalse(PerformanceOverlaySources.isCpuTemperatureZone("CPU-HW-TRIP-1"))
        assertFalse(PerformanceOverlaySources.isCpuTemperatureZone("gpuss-0"))
        assertFalse(PerformanceOverlaySources.isCpuTemperatureZone("battery"))
    }
}
