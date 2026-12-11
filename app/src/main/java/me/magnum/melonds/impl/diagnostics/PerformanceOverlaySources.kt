package me.magnum.melonds.impl.diagnostics

import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.os.Debug
import android.os.Process
import android.util.Log
import java.io.File

/** Probes and reads the performance overlay's system values; use each instance from one thread, and probe a value before reading it. */
internal class PerformanceOverlaySources(private val context: Context) {

    companion object {
        private const val TAG = "PerformanceOverlay"
        private const val THERMAL_DIR = "/sys/class/thermal"
        private const val KGSL_PROC_DIR = "/sys/class/kgsl/kgsl/proc"
        // Above this per call, Debug.getMemoryInfo is too slow to run every second and the kgsl file is tried instead
        private const val MEMTRACK_MAX_COST_NS = 5_000_000L
        private const val MAX_PLAUSIBLE_TEMPERATURE_C = 150.0
    }

    enum class GpuMemorySource {
        MEMTRACK,
        KGSL,
    }

    enum class TemperatureSource {
        CPU_SENSOR,
        BATTERY,
    }

    /** What this device can show; FPS and 1% low always can. */
    data class Availability(
        val isCpuAvailable: Boolean,
        val isGpuAvailable: Boolean,
        val isRamAvailable: Boolean,
        val gpuMemorySource: GpuMemorySource?,
        val temperatureSource: TemperatureSource?,
    )

    private val reader = SysfsReader()
    private val gpuBusyReader = GpuBusyReader(reader)
    private val batteryChangedFilter = IntentFilter(Intent.ACTION_BATTERY_CHANGED)
    private val memoryInfo = Debug.MemoryInfo()
    private var gpuMemorySource: GpuMemorySource? = null
    private var kgslMemoryPaths: List<String> = emptyList()
    private var temperatureSource: TemperatureSource? = null
    private var cpuThermalZonePaths: List<String> = emptyList()

    fun probeAll(): Availability {
        return Availability(
            isCpuAvailable = probeCpu(),
            isGpuAvailable = probeGpu(),
            isRamAvailable = probeRam(),
            gpuMemorySource = probeGpuMemory(),
            temperatureSource = probeTemperature(),
        )
    }

    fun probeCpu(): Boolean = reader.readProcessCpuTicks() >= 0

    fun probeGpu(): Boolean = gpuBusyReader.probe()

    fun probeRam(): Boolean = reader.readResidentSetKb() >= 0

    /** Memtrack through Debug.getMemoryInfo if it answers and is cheap enough, else Adreno's per-process kgsl file. */
    fun probeGpuMemory(): GpuMemorySource? {
        // The first call warms up, so the second one is timed
        readMemtrackGraphicsKb()
        val startNs = System.nanoTime()
        val memtrackKb = readMemtrackGraphicsKb()
        val memtrackCostNs = System.nanoTime() - startNs

        val pid = Process.myPid()
        val kgslCandidates = listOf(
            listOf("$KGSL_PROC_DIR/$pid/kernel"),
            listOf("$KGSL_PROC_DIR/$pid/gpumem_mapped", "$KGSL_PROC_DIR/$pid/gpumem_unmapped"),
        )
        kgslMemoryPaths = emptyList()
        gpuMemorySource = if (memtrackKb > 0 && memtrackCostNs <= MEMTRACK_MAX_COST_NS) {
            GpuMemorySource.MEMTRACK
        } else {
            kgslMemoryPaths = kgslCandidates.firstOrNull { paths -> paths.all { reader.readFirstNumber(it) != null } }.orEmpty()
            if (kgslMemoryPaths.isNotEmpty()) GpuMemorySource.KGSL else null
        }
        Log.i(TAG, "GPU memory: memtrack ${if (memtrackKb > 0) "$memtrackKb kB" else "empty"} in ${memtrackCostNs / 1000} us, using ${gpuMemorySource ?: "nothing"}")
        return gpuMemorySource
    }

    /** The hottest readable CPU thermal zone, else the battery's sensor. */
    fun probeTemperature(): TemperatureSource? {
        val zones = File(THERMAL_DIR).listFiles { file -> file.name.startsWith("thermal_zone") }.orEmpty()
        cpuThermalZonePaths = zones.mapNotNull { zone ->
            val type = reader.readText("${zone.absolutePath}/type") ?: return@mapNotNull null
            val tempPath = "${zone.absolutePath}/temp"
            tempPath.takeIf { type.contains("cpu", ignoreCase = true) && readZoneTemperatureC(it) != null }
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

    /** GPU memory in kB from the probed source, or -1. */
    fun readGpuMemoryKb(): Long {
        return when (gpuMemorySource) {
            GpuMemorySource.MEMTRACK -> readMemtrackGraphicsKb()
            GpuMemorySource.KGSL -> {
                var bytes = 0L
                for (path in kgslMemoryPaths) {
                    bytes += reader.readFirstNumber(path) ?: return -1L
                }
                bytes / 1024
            }
            null -> -1L
        }
    }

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

    private fun readMemtrackGraphicsKb(): Long {
        return try {
            Debug.getMemoryInfo(memoryInfo)
            memoryInfo.getMemoryStat("summary.graphics")?.toLongOrNull() ?: -1L
        } catch (e: RuntimeException) {
            Log.w(TAG, "Debug.getMemoryInfo failed", e)
            -1L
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
