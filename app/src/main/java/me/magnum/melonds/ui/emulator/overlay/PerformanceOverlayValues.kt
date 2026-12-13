package me.magnum.melonds.ui.emulator.overlay

/** One sample of the performance overlay's values; a null one is left out of the text. */
internal class PerformanceOverlayValues(
    val fps: Int? = null,
    val onePercentLowFps: Int? = null,
    val cpuPercent: Int? = null,
    val cpuClockMhz: Long? = null,
    val cpuTemperatureC: Int? = null,
    val gpuPercent: Int? = null,
    val gpuClockMhz: Long? = null,
    val gpuTemperatureC: Int? = null,
    val ramKb: Long? = null,
    val systemUsedKb: Long? = null,
    val systemTotalKb: Long? = null,
    val gpuMemoryKb: Long? = null,
    val batteryTemperatureC: Int? = null,
    // The Minimal look's one temperature; the Full look shows the ones per unit instead
    val temperatureC: Int? = null,
)
