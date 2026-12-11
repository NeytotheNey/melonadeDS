package me.magnum.melonds.impl.diagnostics

import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.util.Log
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
    private val batteryChangedFilter = IntentFilter(Intent.ACTION_BATTERY_CHANGED)
    private var temperatureSource: TemperatureSource? = null
    private var cpuThermalZonePaths: List<String> = emptyList()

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

    /** The hottest readable CPU thermal zone, else the battery's sensor. */
    fun probeTemperature(): TemperatureSource? {
        val zones = File(THERMAL_DIR).listFiles { file -> file.name.startsWith("thermal_zone") }.orEmpty()
        cpuThermalZonePaths = zones.mapNotNull { zone ->
            val type = reader.readText("${zone.absolutePath}/type") ?: return@mapNotNull null
            val tempPath = "${zone.absolutePath}/temp"
            tempPath.takeIf { isCpuTemperatureZone(type) && readZoneTemperatureC(it) != null }
        }
        temperatureSource = when {
            cpuThermalZonePaths.isNotEmpty() -> TemperatureSource.CPU_SENSOR
            readBatteryTemperatureC() != null -> TemperatureSource.BATTERY
            else -> null
        }
        Log.i(TAG, "Temperature: ${cpuThermalZonePaths.size} readable CPU thermal zones, using ${temperatureSource ?: "nothing"}")
        return temperatureSource
    }

    /** This process's CPU time in clock ticks, or -1. */
    fun readCpuTicks(): Long = reader.readProcessCpuTicks()

    fun readGpuBusyPct(): Double? = gpuBusyReader.read()

    /** This process's resident memory in kB, or -1. */
    fun readResidentSetKb(): Long = reader.readResidentSetKb()

    /** The temperature in °C from the probed source, or null. */
    fun readTemperatureC(): Double? {
        return when (temperatureSource) {
            TemperatureSource.CPU_SENSOR -> {
                var hottest: Double? = null
                for (path in cpuThermalZonePaths) {
                    val temperature = readZoneTemperatureC(path) ?: continue
                    if (hottest == null || temperature > hottest) hottest = temperature
                }
                hottest
            }
            TemperatureSource.BATTERY -> readBatteryTemperatureC()
            null -> null
        }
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

    private fun readBatteryTemperatureC(): Double? {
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
