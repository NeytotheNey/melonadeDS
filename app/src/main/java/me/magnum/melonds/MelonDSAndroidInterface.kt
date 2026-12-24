package me.magnum.melonds

import me.magnum.melonds.impl.uridelegates.UriFileHandler

object MelonDSAndroidInterface {
    external fun setup(uriFileHandler: UriFileHandler)
    external fun getEmulatorGlContext(): Long
    /** Use VulkanSupport, which keeps the answer: this loads the driver, which can take 200 ms or more. */
    external fun isVulkanSupported(): Boolean
    external fun cleanup()
}