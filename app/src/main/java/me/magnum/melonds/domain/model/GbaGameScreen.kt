package me.magnum.melonds.domain.model

/** The screen a GBA game runs on when the device has a second screen; the other screen stays free for another app. */
enum class GbaGameScreen {
    /** Display 0. */
    MAIN,
    /** The device's other presentation display, such as the lower panel of a dual-screen handheld. */
    SECOND,
}
