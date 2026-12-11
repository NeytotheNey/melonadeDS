package me.magnum.melonds.impl.diagnostics

internal const val KGSL_DIR = "/sys/class/kgsl/kgsl-3d0"
internal const val MALI_DIR = "/sys/class/misc/mali0/device"
internal const val MAX_GPU_LEVELS = 32

/** GPU busy percentage from kgsl (Adreno) or Mali sysfs nodes, using [reader]'s buffer; call [probe] once first. */
internal class GpuBusyReader(private val reader: SysfsReader) {

    private val numbers = LongArray(MAX_GPU_LEVELS)

    var source: Source? = null
        private set

    /** Finds the first readable source; returns whether there is one. */
    fun probe(): Boolean {
        // kgsl's percentage or busy/total pair, else Mali's utilization
        source = when {
            reader.readFirstNumber("$KGSL_DIR/gpu_busy_percentage") != null -> Source.KGSL_PERCENTAGE
            read(Source.KGSL_GPUBUSY) != null -> Source.KGSL_GPUBUSY
            reader.readFirstNumber("$MALI_DIR/utilization") != null -> Source.MALI_UTILIZATION
            else -> null
        }
        return source != null
    }

    /** The GPU busy percentage now, or null if it can't be read. */
    fun read(): Double? {
        return source?.let { read(it) }
    }

    private fun read(source: Source): Double? {
        return when (source) {
            Source.KGSL_PERCENTAGE -> reader.readFirstNumber("$KGSL_DIR/gpu_busy_percentage")?.toDouble()
            Source.KGSL_GPUBUSY -> {
                // "busy total" over the driver's last window
                val length = reader.readFile("$KGSL_DIR/gpubusy")
                if (length <= 0 || SysfsReader.parseLongs(reader.buffer, length, numbers) < 2) return null
                val total = numbers[1]
                if (total > 0) numbers[0] * 100.0 / total else 0.0
            }
            Source.MALI_UTILIZATION -> reader.readFirstNumber("$MALI_DIR/utilization")?.toDouble()
        }
    }

    enum class Source(val description: String) {
        KGSL_PERCENTAGE("busy $KGSL_DIR/gpu_busy_percentage"),
        KGSL_GPUBUSY("busy $KGSL_DIR/gpubusy"),
        MALI_UTILIZATION("busy $MALI_DIR/utilization"),
    }
}
