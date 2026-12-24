package me.magnum.melonds.ui.romlist.ui

import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.coerceAtLeast
import androidx.compose.ui.unit.coerceAtMost
import androidx.compose.ui.unit.coerceIn
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.romlist.LibraryTab

/** The height of a tab, a button and the search field, which no font scale reaches. */
internal val CONTROL_HEIGHT = 44.dp
internal val CONTROL_GAP = 6.dp

/** The height of the buttons with the tabs under them. */
internal val CONTROLS_HEIGHT = CONTROL_HEIGHT * 2 + CONTROL_GAP

/** The width that the L and R boxes add to the tabs. */
private val STEPS_WIDTH = (CONTROL_HEIGHT + CONTROL_GAP) * 2
private val WIDE_PADDING = 14.dp
private val NARROW_PADDING = 8.dp

// Four squares
private val MIN_ROW_WIDTH = CONTROL_HEIGHT * 4 + CONTROL_GAP * 3

// Narrower than this, the sideways word is no longer one
private val MIN_WORD_WIDTH = 48.dp
private val MIN_WIDE_WIDTH = 480.dp

/** The sizes of the library's parts in a window: with the details beside the games when [isWide], else below them. */
internal data class LibrarySizes(val isWide: Boolean, val side: Dp, val strip: Dp, val info: Dp, val play: Dp, val margin: Dp)

/** The shares of the 1280x720 and 412x915 designs, within what stays usable in smaller and larger windows. */
internal fun librarySizes(width: Dp, height: Dp): LibrarySizes = if (width > height && width >= MIN_WIDE_WIDTH) {
    LibrarySizes(
        isWide = true,
        side = (width * 0.297f).coerceIn(232.dp, 380.dp),
        strip = if (height >= 560.dp) 102.dp else 64.dp,
        info = 0.dp,
        play = (height * 0.239f).coerceIn(80.dp, 172.dp),
        margin = 20.dp,
    )
} else {
    LibrarySizes(
        isWide = false,
        side = 0.dp,
        strip = if (height >= 700.dp) 74.dp else 56.dp,
        info = (height * 0.257f).coerceIn(128.dp, 235.dp),
        play = (height * 0.122f).coerceIn(76.dp, 112.dp),
        margin = 12.dp,
    )
}

/** The widths of the tabs' labels at the font scale in use: the widest without and with its count. */
internal data class ControlLabels(val tab: Dp, val countedTab: Dp) {
    /** The width of the tabs with [padding] at both sides of their labels and the L and R boxes if there are [steps], and of the buttons over them. */
    fun row(padding: Dp, counts: Boolean, steps: Boolean): Dp {
        val count = LibraryTab.entries.size
        val tabs = ((if (counts) countedTab else tab) + padding * 2) * count + CONTROL_GAP * (count - 1)
        return (tabs + if (steps) STEPS_WIDTH else 0.dp).coerceAtLeast(MIN_ROW_WIDTH)
    }
}

/** How the controls are laid out: the width left for the sideways word at their start, 0 without one, and that of both rows. */
internal data class ControlPlan(val word: Dp, val row: Dp, val counts: Boolean, val steps: Boolean)

/** Fits the controls into [width], from the start edge to the end margin, beside a word of [wantedWord] width; they come first, so the word gets narrower or goes, and then the counts go; without [fillsRoom] they are as wide as the tabs need. */
internal fun planControls(width: Dp, wantedWord: Dp, margin: Dp, labels: ControlLabels, fillsRoom: Boolean, wantsSteps: Boolean): ControlPlan {
    val need = labels.row(NARROW_PADDING, counts = true, steps = false)
    val fittingWord = minOf(wantedWord, width - need)
    val word = if (fittingWord >= MIN_WORD_WIDTH) fittingWord else 0.dp
    // A window can be tiny for a moment
    val room = (width - word.coerceAtLeast(margin)).coerceAtLeast(0.dp)
    val counts = need <= room
    val steps = wantsSteps && labels.row(NARROW_PADDING, counts, steps = true) <= room
    return ControlPlan(word, row = if (fillsRoom) room else labels.row(WIDE_PADDING, counts, steps).coerceAtMost(room), counts, steps)
}
