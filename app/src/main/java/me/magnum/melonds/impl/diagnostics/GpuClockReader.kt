package me.magnum.melonds.impl.diagnostics

import java.io.File

/** The GPU's clock from kgsl (Adreno), a GPU devfreq node or Mali sysfs nodes, using [reader]'s buffer; call [probe] once first. */
internal class GpuClockReader(private val reader: SysfsReader) {

    var path: String? = null
        private set

    /** Finds the first readable clock node, which [path] then names. */
    fun probe() {
        // kgsl's gpuclk, else a GPU devfreq node, else Mali's cur_freq
        val devfreqClock = File("/sys/class/devfreq").listFiles()
            ?.filter { dir -> dir.name.contains("gpu", ignoreCase = true) || dir.name.contains("mali", ignoreCase = true) || dir.name.contains("kgsl", ignoreCase = true) }
            ?.map { "${it.absolutePath}/cur_freq" }
            .orEmpty()
        path = (listOf("$KGSL_DIR/gpuclk", "$KGSL_DIR/devfreq/cur_freq") + devfreqClock + listOf("$MALI_DIR/cur_freq", "$MALI_DIR/clock"))
            .firstOrNull { readMhz(it) != null }
    }

    /** The GPU clock now in MHz, or null if it can't be read. */
    fun read(): Long? {
        return path?.let { readMhz(it) }
    }

    /** Reads a clock node, normalizing Hz (kgsl, devfreq) and the kHz or MHz of some Mali drivers to MHz. */
    private fun readMhz(path: String): Long? {
        val value = reader.readFirstNumber(path) ?: return null
        return when {
            value >= 10_000_000L -> value / 1_000_000
            value >= 10_000L -> value / 1000
            value > 0 -> value
            else -> null
        }
    }
}
