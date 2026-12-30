package me.magnum.melonds.ui.romlist.ui

import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpRect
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

/** The width of the four buttons as squares. */
internal val BUTTONS_WIDTH = CONTROL_HEIGHT * 4 + CONTROL_GAP * 3

/** The least gap between the tabs and what is beside them in the one row of a wide window. */
internal val ONE_ROW_GAP = 16.dp

// Three squares
private val MIN_TABS_WIDTH = CONTROL_HEIGHT * 3 + CONTROL_GAP * 2

// Beside the tabs, a search field takes the room of their counts before it gets narrower than the first, and there is no one row where it can't have the second
private val FIELD_WIDTH = 200.dp
private val MIN_FIELD_WIDTH = 120.dp

/** What the moving name's column has beside its letters. */
internal val NAME_GAP = 18.dp

// Narrower than this, its letters no longer read as a name
private val MIN_NAME_WIDTH = 56.dp

// The size of the name's letters in the 1280x720 and 412x915 designs, as shares of the picture's width and height
private const val WIDE_LETTERS_BY_WIDTH = 0.169f
private const val WIDE_LETTERS_BY_HEIGHT = 0.26f
private const val TALL_LETTERS_BY_WIDTH = 0.265f
private const val TALL_LETTERS_BY_HEIGHT = 0.234f

private val MIN_WIDE_WIDTH = 480.dp

// Over every phone held sideways, also at a small display size, and well under an unfolded or tablet screen
private val LOW_HEIGHT = 560.dp

private fun isWideWindow(width: Dp, height: Dp) = width > height && width >= MIN_WIDE_WIDTH

/** Whether a window is as low as that of a phone held sideways, by its whole size, as the room without the system's bars would change with the answer. */
internal fun isLowWindow(width: Dp, height: Dp): Boolean = isWideWindow(width, height) && height < LOW_HEIGHT

// A higher button would only have more room around PLAY, whose size the panel's width limits, and a lower one makes it smaller
private const val PLAY_BY_SIDE = 0.5f

// Less height leaves the details beside the games no room for their full spacing
private val FULL_DETAILS_HEIGHT = 544.dp

/** The sizes of the library's parts in a window: with the details beside the games when [isWide], else below them; [hasLowSide] is for a window too low for all of those. */
internal data class LibrarySizes(val isWide: Boolean, val hasLowSide: Boolean, val side: Dp, val strip: Dp, val info: Dp, val play: Dp, val margin: Dp) {
    /** Whether the details are beside the games, which a tall window and the grid have no room for. */
    val hasSide: Boolean get() = side > 0.dp
}

/** The shares of the 1280x720 and 412x915 designs, within what stays usable in smaller and larger windows. */
internal fun librarySizes(width: Dp, height: Dp): LibrarySizes = if (isWideWindow(width, height)) {
    val side = (width * 0.297f).coerceIn(232.dp, 380.dp)
    LibrarySizes(
        isWide = true,
        hasLowSide = height < FULL_DETAILS_HEIGHT,
        side = side,
        strip = if (height >= LOW_HEIGHT) 102.dp else 64.dp,
        info = 0.dp,
        play = minOf(height * 0.239f, side * PLAY_BY_SIDE).coerceIn(80.dp, 172.dp),
        margin = 20.dp,
    )
} else {
    LibrarySizes(
        isWide = false,
        hasLowSide = false,
        side = 0.dp,
        strip = if (height >= 700.dp) 74.dp else 56.dp,
        info = (height * 0.257f).coerceIn(128.dp, 235.dp),
        play = (height * 0.122f).coerceIn(76.dp, 112.dp),
        margin = 12.dp,
    )
}

/** The width of the moving name's column beside a picture of [width] and [height]. */
internal fun nameWidth(isWide: Boolean, width: Dp, height: Dp): Dp {
    val letters = if (isWide) minOf(width * WIDE_LETTERS_BY_WIDTH, height * WIDE_LETTERS_BY_HEIGHT) else minOf(width * TALL_LETTERS_BY_WIDTH, height * TALL_LETTERS_BY_HEIGHT)
    return letters + NAME_GAP
}

/** The widths at the font scale in use of the tabs' labels, the widest without and with its count, and of the button that closes the search. */
internal data class ControlLabels(val tab: Dp, val countedTab: Dp, val close: Dp) {
    /** The width of the tabs with [padding] at both sides of their labels and the L and R boxes if there are [steps], and of the buttons over them. */
    fun row(padding: Dp, counts: Boolean, steps: Boolean): Dp = (tabs(padding, counts) + stepsWidth(steps)).coerceAtLeast(BUTTONS_WIDTH)

    /** The same for tabs that have the buttons beside them, each at least a square. */
    fun tabsOfOneRow(padding: Dp, counts: Boolean, steps: Boolean): Dp = tabs(padding, counts).coerceAtLeast(MIN_TABS_WIDTH) + stepsWidth(steps)

    private fun tabs(padding: Dp, counts: Boolean): Dp {
        val count = LibraryTab.entries.size
        return ((if (counts) countedTab else tab) + padding * 2) * count + CONTROL_GAP * (count - 1)
    }

    private fun stepsWidth(steps: Boolean): Dp = if (steps) STEPS_WIDTH else 0.dp
}

/** How the controls are laid out: the width left for the moving name at their start, or under them when it [isOneRow], 0 without one, that of the [row] or rows, and that of the [tabs] in it, which are narrower in one row with the buttons. */
internal data class ControlPlan(val name: Dp, val row: Dp, val counts: Boolean, val steps: Boolean, val tabs: Dp = row, val isOneRow: Boolean = false)

/** Fits the controls into [width], from the start edge to the end margin, beside a name of [wantedName] width, or [margin] at the least; they come first, so the name gets narrower or goes, and then the counts go; without [fillsRoom] they are as wide as the tabs need. */
internal fun planControls(width: Dp, wantedName: Dp, margin: Dp, labels: ControlLabels, fillsRoom: Boolean, wantsSteps: Boolean): ControlPlan {
    val need = labels.row(NARROW_PADDING, counts = true, steps = false)
    val name = fittingName(wantedName, width - need)
    // A window can be tiny for a moment
    val room = (width - name.coerceAtLeast(margin)).coerceAtLeast(0.dp)
    val counts = need <= room
    val steps = wantsSteps && labels.row(NARROW_PADDING, counts, steps = true) <= room
    return ControlPlan(name, row = if (fillsRoom) room else labels.row(WIDE_PADDING, counts, steps).coerceAtMost(room), counts, steps)
}

/** Fits the tabs and the buttons, or the search field with its close button, into one row of a wide window, which lies over the name; null where they don't fit into [leastRoom], that of the view with the least, even without the counts, so that neither the search nor another view changes the number of rows. */
internal fun planOneRow(room: Dp, leastRoom: Dp, wantedName: Dp, labels: ControlLabels, isSearching: Boolean, wantsSteps: Boolean): ControlPlan? {
    val leastTabs = labels.tabsOfOneRow(NARROW_PADDING, counts = false, steps = false)
    val closeWidth = CONTROL_GAP + labels.close
    val leastSearch = MIN_FIELD_WIDTH + closeWidth
    if (leastTabs + ONE_ROW_GAP + maxOf(BUTTONS_WIDTH, leastSearch) > leastRoom) return null
    val tabsRoom = room - ONE_ROW_GAP - if (isSearching) FIELD_WIDTH + closeWidth else BUTTONS_WIDTH
    val counts = labels.tabsOfOneRow(NARROW_PADDING, counts = true, steps = false) <= tabsRoom
    val steps = wantsSteps && labels.tabsOfOneRow(NARROW_PADDING, counts, steps = true) <= tabsRoom
    val narrowTabs = labels.tabsOfOneRow(NARROW_PADDING, counts, steps)
    val tabs = labels.tabsOfOneRow(WIDE_PADDING, counts, steps).coerceAtMost(maxOf(tabsRoom, narrowTabs))
    return ControlPlan(fittingName(wantedName, wantedName), room, counts, steps, tabs, isOneRow = true)
}

private fun fittingName(wantedName: Dp, room: Dp): Dp = minOf(wantedName, room).let { if (it >= MIN_NAME_WIDTH) it else 0.dp }

/** The [bounds] of the cutouts if they go with [boundsInset], what they take from the window's start, or all of [inset] down to [height] if that is another, as after a move the bounds can still be those of the last display. */
internal fun trustedCutouts(bounds: List<DpRect>, boundsInset: Dp, inset: Dp, height: Dp): List<DpRect> {
    return if (boundsInset == inset) bounds else listOf(DpRect(0.dp, 0.dp, inset, height))
}

/** Where the one row starts when it ends at [end] and is [top] down: [margin] after the system's bars, or after all of [insetStart] where one of the [cutouts], measured from the window's start, is in its way. */
internal fun oneRowStart(barStart: Dp, insetStart: Dp, margin: Dp, end: Dp, top: Dp, cutouts: List<DpRect>): Dp {
    val start = barStart + margin
    val isBlocked = cutouts.any { it.left < end && it.right > start && it.top < top + CONTROL_HEIGHT && it.bottom > top }
    return if (isBlocked) insetStart + margin else start
}
