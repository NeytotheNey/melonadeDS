package me.magnum.melonds.common.opengl

import me.magnum.melonds.MelonEmulator

/** GPU memory one owner allocates through android.opengl, counted in the performance overlay's total; use it from one GL thread. */
class KotlinGpuMemory {

    private var bytes = 0L
    private var isForgotten = false

    /** Adds [deltaBytes], negative when freed. */
    fun add(deltaBytes: Long) {
        if (isForgotten) {
            return
        }
        bytes += deltaBytes
        MelonEmulator.addKotlinGpuMemoryBytes(deltaBytes)
    }

    /** Takes everything back out of the total for objects that can't be deleted (no context current); later adds are ignored. */
    fun forget() {
        if (isForgotten) {
            return
        }
        MelonEmulator.addKotlinGpuMemoryBytes(-bytes)
        bytes = 0
        isForgotten = true
    }
}
