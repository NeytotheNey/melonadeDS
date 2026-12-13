package me.magnum.melonds.impl.diagnostics

import android.app.ActivityManager
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.util.Log
import androidx.core.content.getSystemService
import java.io.File

/** Probes and reads the performance overlay's system values; use each instance from one thread, and probe a value before reading it. */
internal class PerformanceOverlaySources(private val context: Context) {

    companion object {
        private const val TAG = "PerformanceOverlay"
        private const val THERMAL_DIR = "/sys/class/thermal"
        private const val MAX_PLAUSIBLE_TEMPERATURE_C = 150.0

        /** Whether a thermal zone of [type] measures a CPU; "trip" zones (e.g. cpu-hw-trip-0) read a fixed threshold, not a temperature. */
        fun isCpuTemperatureZone(type: String): Boolean {
            return type.contains("cpu", ignoreCase = true) && !type.contains("trip", ignoreCase = true)
        }

        /** Likewise for a GPU. */
        fun isGpuTemperatureZone(type: String): Boolean {
            return type.contains("gpu", ignoreCase = true) && !type.contains("trip", ignoreCase = true)
        }
    }

    enum class TemperatureSource {
        CPU_SENSOR,
        BATTERY,
    }

    /** What this device can show; FPS, 1% low and GPU memory always can. */
    data class Availability(
        val isCpuAvailable: Boolean,
        val isGpuAvailable: Boolean,
        val isRamAvailable: Boolean,
        val temperatureSource: TemperatureSource?,
    )

    private val reader = SysfsReader()
    private val gpuBusyReader = GpuBusyReader(reader)
    private val gpuClockReader = GpuClockReader(reader)
    private val activityManager = context.getSystemService<ActivityManager>()
    private val systemMemory = ActivityManager.MemoryInfo()
    private val batteryChangedFilter = IntentFilter(Intent.ACTION_BATTERY_CHANGED)
    private var temperatureSource: TemperatureSource? = null
    private var cpuThermalZonePaths: List<String> = emptyList()
    private var gpuThermalZonePaths: List<String> = emptyList()
    private var cpuClockPaths: List<String> = emptyList()

    fun probeAll(): Availability {
        return Availability(
            isCpuAvailable = probeCpu(),
            isGpuAvailable = probeGpu(),
            isRamAvailable = probeRam(),
            temperatureSource = probeTemperature(),
        )
    }

    fun probeCpu(): Boolean = reader.readProcessCpuTicks() >= 0

    fun probeGpu(): Boolean = gpuBusyReader.probe()

    fun probeRam(): Boolean = reader.readResidentSetKb() >= 0

    /** Finds each CPU cluster's clock, for [readCpuClockMhz]. */
    fun probeCpuClock() {
        cpuClockPaths = File(CPUFREQ_DIR).listFiles { file -> file.name.startsWith("policy") }.orEmpty()
            .map { "${it.absolutePath}/scaling_cur_freq" }
            .filter { (reader.readFirstNumber(it) ?: 0L) > 0 }
    }

    fun probeGpuClock() = gpuClockReader.probe()

    /** The hottest readable CPU thermal zone, else the battery's sensor; also finds the GPU's zones for [readGpuTemperatureC]. */
    fun probeTemperature(): TemperatureSource? {
        val zones = File(THERMAL_DIR).listFiles { file -> file.name.startsWith("thermal_zone") }.orEmpty()
        val cpuPaths = ArrayList<String>()
        val gpuPaths = ArrayList<String>()
        zones.forEach { zone ->
            val type = reader.readText("${zone.absolutePath}/type") ?: return@forEach
            val paths = when {
                isCpuTemperatureZone(type) -> cpuPaths
                isGpuTemperatureZone(type) -> gpuPaths
                else -> return@forEach
            }
            val tempPath = "${zone.absolutePath}/temp"
            if (readZoneTemperatureC(tempPath) != null) paths.add(tempPath)
        }
        cpuThermalZonePaths = cpuPaths
        gpuThermalZonePaths = gpuPaths
        temperatureSource = when {
            cpuThermalZonePaths.isNotEmpty() -> TemperatureSource.CPU_SENSOR
            readBatteryTemperatureC() != null -> TemperatureSource.BATTERY
            else -> null
        }
        Log.i(TAG, "Temperature: ${cpuThermalZonePaths.size} CPU and ${gpuThermalZonePaths.size} GPU readable thermal zones, single value from ${temperatureSource ?: "nothing"}")
        return temperatureSource
    }

    /** This process's CPU time in clock ticks, or -1. */
    fun readCpuTicks(): Long = reader.readProcessCpuTicks()

    /** The fastest CPU cluster's clock now in MHz, or null. */
    fun readCpuClockMhz(): Long? {
        var fastestKhz = 0L
        for (path in cpuClockPaths) {
            fastestKhz = maxOf(fastestKhz, reader.readFirstNumber(path) ?: 0L)
        }
        return (fastestKhz / 1000).takeIf { it > 0 }
    }

    fun readGpuBusyPct(): Double? = gpuBusyReader.read()

    fun readGpuClockMhz(): Long? = gpuClockReader.read()

    /** This process's resident memory in kB, or -1. */
    fun readResidentSetKb(): Long = reader.readResidentSetKb()

    /** The whole system's memory now, in an object the next call reuses, or null. */
    fun readSystemMemory(): ActivityManager.MemoryInfo? {
        return try {
            activityManager?.getMemoryInfo(systemMemory)
            systemMemory.takeIf { activityManager != null && it.totalMem > 0 }
        } catch (e: RuntimeException) {
            // The system service can fail while the system is busy; the item is left out for this sample
            null
        }
    }

    /** The temperature in °C from the probed source, or null. */
    fun readTemperatureC(): Double? {
        return when (temperatureSource) {
            TemperatureSource.CPU_SENSOR -> readCpuTemperatureC()
            TemperatureSource.BATTERY -> readBatteryTemperatureC()
            null -> null
        }
    }

    /** The hottest CPU thermal zone in °C, or null; [probeTemperature] finds the zones. */
    fun readCpuTemperatureC(): Double? = readHottestZoneC(cpuThermalZonePaths)

    /** Likewise for the GPU. */
    fun readGpuTemperatureC(): Double? = readHottestZoneC(gpuThermalZonePaths)

    private fun readHottestZoneC(paths: List<String>): Double? {
        var hottest: Double? = null
        for (path in paths) {
            val temperature = readZoneTemperatureC(path) ?: continue
            if (hottest == null || temperature > hottest) hottest = temperature
        }
        return hottest
    }

    /** A thermal zone in °C; most report millidegrees, a few tenths or whole degrees. */
    private fun readZoneTemperatureC(path: String): Double? {
        val value = reader.readFirstNumber(path) ?: return null
        val celsius = when {
            value >= 1000 -> value / 1000.0
            value > MAX_PLAUSIBLE_TEMPERATURE_C -> value / 10.0
            else -> value.toDouble()
        }
        return celsius.takeIf { it > 0 && it < MAX_PLAUSIBLE_TEMPERATURE_C }
    }

    fun readBatteryTemperatureC(): Double? {
        val intent = try {
            context.registerReceiver(null, batteryChangedFilter)
        } catch (e: RuntimeException) {
            Log.w(TAG, "Battery status not readable", e)
            null
        } ?: return null
        val tenths = intent.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, Int.MIN_VALUE)
        return if (tenths != Int.MIN_VALUE) tenths / 10.0 else null
    }
}
