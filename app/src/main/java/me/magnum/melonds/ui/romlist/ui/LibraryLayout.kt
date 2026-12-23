package me.magnum.melonds.ui.romlist.ui

import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.coerceAtLeast
import androidx.compose.ui.unit.coerceIn
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.romlist.LibraryTab

/** The height of a tab, a button and the search field, which no font scale reaches. */
internal val CONTROL_HEIGHT = 44.dp
internal val CONTROL_GAP = 6.dp

/** The width that the L and R boxes add to the tabs. */
private val STEPS_WIDTH = (CONTROL_HEIGHT + CONTROL_GAP) * 2
private val GROUP_GAP = 12.dp
private val WIDE_PADDING = 14.dp
private val NARROW_PADDING = 8.dp
private const val BUTTONS = 4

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

/** The widths of the controls' labels at the font scale in use: the widest tab without and with its count, a button, and the view button that names the view. */
internal data class ControlLabels(val tab: Dp, val countedTab: Dp, val button: Dp, val namedView: Dp) {
    fun tabs(padding: Dp, counts: Boolean): Dp = ((if (counts) countedTab else tab) + padding * 2) * LibraryTab.entries.size + CONTROL_GAP * (LibraryTab.entries.size - 1)

    fun oneRow(padding: Dp, namesView: Boolean): Dp {
        val view = if (namesView) namedView else button
        return tabs(padding, counts = true) + GROUP_GAP + (button + padding * 2) * (BUTTONS - 1) + view + padding * 2 + CONTROL_GAP * (BUTTONS - 1)
    }

    fun twoRows(counts: Boolean): Dp {
        val buttons = (button + NARROW_PADDING * 2) * BUTTONS + CONTROL_GAP * (BUTTONS - 1)
        return maxOf(tabs(NARROW_PADDING, counts), buttons)
    }
}

/** How the controls are laid out: the width left for the sideways word at their start, 0 without one, and that of the tabs, null where they fill their row. */
internal data class ControlPlan(val rows: Int, val word: Dp, val padding: Dp, val tabs: Dp?, val counts: Boolean, val namesView: Boolean, val steps: Boolean) {
    val height: Dp get() = CONTROL_HEIGHT * rows + CONTROL_GAP * (rows - 1)
}

/** Fits the controls into [width], from the start edge to the end margin, beside a word of [wantedWord] width; they come first, so the word gets narrower or goes, and then the counts go. */
internal fun planControls(width: Dp, wantedWord: Dp, margin: Dp, labels: ControlLabels, mayUseOneRow: Boolean, wantsSteps: Boolean): ControlPlan {
    val word = if (wantedWord >= MIN_WORD_WIDTH) wantedWord else 0.dp
    val beside = width - word.coerceAtLeast(margin)
    if (mayUseOneRow) {
        for (isRoomy in listOf(true, false)) {
            val padding = if (isRoomy) WIDE_PADDING else NARROW_PADDING
            val need = labels.oneRow(padding, namesView = isRoomy)
            if (need <= beside) {
                val steps = wantsSteps && need + STEPS_WIDTH <= beside
                val tabs = labels.tabs(padding, counts = true) + if (steps) STEPS_WIDTH else 0.dp
                return ControlPlan(1, word, padding, tabs, counts = true, namesView = isRoomy, steps = steps)
            }
        }
    }
    fun twoRows(word: Dp, counts: Boolean): ControlPlan {
        val room = width - word.coerceAtLeast(margin)
        return ControlPlan(2, word, NARROW_PADDING, tabs = null, counts, namesView = false, steps = wantsSteps && labels.twoRows(counts) + STEPS_WIDTH <= room)
    }
    val need = labels.twoRows(counts = true)
    val fittingWord = minOf(word, width - need)
    return when {
        fittingWord >= MIN_WORD_WIDTH -> twoRows(fittingWord, counts = true)
        else -> twoRows(0.dp, counts = need <= width - margin)
    }
}
