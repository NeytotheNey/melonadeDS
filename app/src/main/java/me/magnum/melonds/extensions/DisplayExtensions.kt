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

/** The [modes] of a panel and the [current] one. */
internal data class PanelModes(val modes: List<DisplayMode>, val current: DisplayMode)

internal fun Display.getPanelModes() = PanelModes(supportedModes.map { it.toDisplayMode() }, mode.toDisplayMode())

/** The mode of [own] for a GBA session's window, the game's or Rind's: at the fastest multiple of 60 Hz that both panels have, else at 60 Hz, null if [own] lacks that too. */
internal fun findGbaPanelMode(own: PanelModes, other: PanelModes?): DisplayMode? {
    val ownModes = own.groupByMultipleOf60Hz()
    val otherMultiples = other?.groupByMultipleOf60Hz()?.keys.orEmpty()
    val multiple = ownModes.keys.filter { it in otherMultiples }.maxOrNull() ?: 1
    return ownModes[multiple]?.maxByOrNull { it.refreshRate }
}

/** The modes at the current resolution that show a 60 fps picture for a whole number of refreshes, by that number. */
private fun PanelModes.groupByMultipleOf60Hz(): Map<Int, List<DisplayMode>> {
    return modes.filter { it.width == current.width && it.height == current.height }
        .groupBy { (it.refreshRate / TARGET_REFRESH_RATE).roundToInt() }
        .mapValues { (multiple, modes) -> modes.filter { abs(it.refreshRate - multiple * TARGET_REFRESH_RATE) <= multiple * TARGET_REFRESH_RATE_TOLERANCE } }
        .filter { (multiple, modes) -> multiple >= 1 && modes.isNotEmpty() }
}

private fun Display.Mode.toDisplayMode() = DisplayMode(modeId, physicalWidth, physicalHeight, refreshRate)
