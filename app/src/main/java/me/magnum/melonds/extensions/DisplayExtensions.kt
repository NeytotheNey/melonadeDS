package me.magnum.melonds.extensions

import android.view.Display
import me.magnum.melonds.domain.model.EMULATOR_TARGET_FPS
import kotlin.math.abs
import kotlin.math.roundToInt

private const val TARGET_REFRESH_RATE = EMULATOR_TARGET_FPS.toFloat()
// Accept modes within 0.5% of 60Hz (e.g. 59.94Hz)
private const val TARGET_REFRESH_RATE_TOLERANCE = TARGET_REFRESH_RATE * 0.005f

/** The display's modes at the current resolution, i.e. the refresh rates it can switch to. */
fun Display.getModesAtCurrentResolution(): List<Display.Mode> {
    val currentMode = mode
    return supportedModes.filter {
        it.physicalWidth == currentMode.physicalWidth && it.physicalHeight == currentMode.physicalHeight
    }
}

/** The display's 60Hz mode at the current resolution, or null if there is none. */
fun Display.find60HzMode(): Display.Mode? {
    return getModesAtCurrentResolution()
        .filter { abs(it.refreshRate - TARGET_REFRESH_RATE) <= TARGET_REFRESH_RATE_TOLERANCE }
        .minByOrNull { abs(it.refreshRate - TARGET_REFRESH_RATE) }
}

/** A [Display.Mode] free of Android for unit tests. */
internal data class DisplayMode(val id: Int, val width: Int, val height: Int, val refreshRate: Float)

/** The mode that both windows of a GBA session ask for on two built-in panels, or null if there is none. */
internal fun Display.findGbaPanelMode(): DisplayMode? {
    return findGbaPanelMode(supportedModes.map { it.toDisplayMode() }, mode.toDisplayMode())
}

/** The fastest of [modes] at the resolution of [current] that shows a 60 fps picture for a whole number of refreshes: with a slower one, other windows could still raise the rate. */
internal fun findGbaPanelMode(modes: List<DisplayMode>, current: DisplayMode): DisplayMode? {
    return modes.filter {
        val multiple = (it.refreshRate / TARGET_REFRESH_RATE).roundToInt()
        it.width == current.width && it.height == current.height &&
            multiple >= 1 && abs(it.refreshRate - multiple * TARGET_REFRESH_RATE) <= multiple * TARGET_REFRESH_RATE_TOLERANCE
    }.maxByOrNull { it.refreshRate }
}

private fun Display.Mode.toDisplayMode() = DisplayMode(modeId, physicalWidth, physicalHeight, refreshRate)
