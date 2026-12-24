package me.magnum.melonds.utils

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import me.magnum.melonds.MelonDSAndroidInterface

/** Whether this device can run the Vulkan renderer: asked once per process, in the background, as it loads the driver. */
object VulkanSupport {

    /** The answer, or null until the check that [check] starts is done. */
    @Volatile
    var isSupported: Boolean? = null
        private set

    private val answer = CoroutineScope(Dispatchers.Default).async(start = CoroutineStart.LAZY) {
        MelonDSAndroidInterface.isVulkanSupported().also { isSupported = it }
    }

    /** Starts the check, so the answer is there when a screen needs it. */
    fun start() {
        answer.start()
    }

    suspend fun check(): Boolean = answer.await()
}
