package me.magnum.melonds.ui.emulator.companion

import android.content.Context
import androidx.annotation.StringRes

/** A GBA game's companion: what the numbers of its native GbaCompanion mean and how they are shown. */
internal interface CompanionGame<State : Any> {
    /** How many numbers the native class gives. */
    val valueCount: Int

    /** What TalkBack calls the action that goes to the next screen. */
    @get:StringRes
    val switchLabel: Int

    /** The game's look; a new one for each view, as it can keep pictures of the running game. */
    fun createPainter(context: Context): CompanionPainter

    /** A new one each time the companion is shown, as it keeps pictures of the running game. */
    fun createReader(): CompanionReader<State>

    /** The screens of a new view, which starts with the first one and the close button at its end corner. */
    fun createScreens(): List<CompanionScreen<State>>

    /** The three boxes under the screens; [state] is null before the first one. */
    fun getBoxes(state: State?): List<CompanionBox>

    /** The index of the screen that this [state] opens by itself, or null; always the same screen, as ScreenSwitch can't go from one to another. */
    fun getAutomaticScreen(state: State): Int?
}

internal fun interface CompanionReader<State : Any> {
    /** What [values] say, off the main thread; null while a part of it can't be shown yet. */
    fun read(values: IntArray): State?
}

/** One [value] beside its [label], null while it isn't known; a tap opens the screen with the index [screen]. */
internal data class CompanionBox(val label: String, val value: String?, val valueColor: Int, val screen: Int? = null) {
    val shownValue get() = value ?: "-"
}

internal class CompanionTheme(
    val backdrop: Int,
    val frame: Int,
    val frameEdge: Int,
    /** Inside the frame, and the cells of a grid. */
    val panel: Int,
    /** Behind the boxes, a map and a grid, and the text on a card. */
    val dark: Int,
    val card: Int,
    val boxLabel: Int,
    /** Around the box of the open screen and the picked cell. */
    val highlight: Int,
    val cardLabel: Int,
    val marker: Int,
    val used: Int,
    val usedCell: Int,
    val usedLabel: Int,
)
