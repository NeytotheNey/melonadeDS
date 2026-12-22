package me.magnum.melonds

import me.magnum.melonds.impl.uridelegates.UriFileHandler

object MelonDSAndroidInterface {
    external fun setup(uriFileHandler: UriFileHandler)
    external fun getEmulatorGlContext(): Long
    external fun cleanup()
}